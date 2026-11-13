#include "NvrhiIbl.h"

#include <iostream>
#include <fstream>
#include <cassert>
#include <glm/glm.hpp>

#include <Bitmap.h>
#include <Renderer/Nvrhi/NvrhiContext.h>
#include <Renderer/Nvrhi/NvrhiShader.h>
#include <Renderer/Nvrhi/NvrhiTexture.h>

#define ENVIRONMENT_MAP_SIZE 1024
#define IRRADIANCE_MAP_SIZE 32
#define BRDF_LUT_SIZE 256

namespace sf::Renderer::Nvrhi
{
	namespace
	{
		/* Box filters one mip level of a cubemap into the next, replaces glGenerateTextureMipmap */
		const char* downsampleShaderSource = R"(#version 460
#extension GL_EXT_samplerless_texture_functions : require
layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
layout(set = 0, binding = 0) uniform texture2DArray inputTexture;
layout(set = 0, binding = 2, IMAGE_FORMAT) restrict writeonly uniform image2DArray outputTexture;

void main()
{
	ivec3 id = ivec3(gl_GlobalInvocationID);
	ivec2 outputSize = imageSize(outputTexture).xy;
	if (id.x >= outputSize.x || id.y >= outputSize.y)
		return;
	ivec2 source = id.xy * 2;
	vec4 color = texelFetch(inputTexture, ivec3(source, id.z), 0) +
		texelFetch(inputTexture, ivec3(source + ivec2(1, 0), id.z), 0) +
		texelFetch(inputTexture, ivec3(source + ivec2(0, 1), id.z), 0) +
		texelFetch(inputTexture, ivec3(source + ivec2(1, 1), id.z), 0);
	imageStore(outputTexture, id, color * 0.25);
}
)";

		struct PushConstants
		{
			int32_t level;
			float roughness;
		};

		/* Every pass binds an input texture, a sampler, an output image and push constants, unused ones are ignored by the shader */
		struct ComputeContext
		{
			nvrhi::IDevice* device;
			nvrhi::ICommandList* commandList;
			nvrhi::BindingLayoutHandle layout;
			nvrhi::SamplerHandle sampler;
			std::string imageFormat;
		};

		struct TextureView
		{
			nvrhi::ITexture* texture;
			nvrhi::TextureSubresourceSet subresources;
			nvrhi::TextureDimension dimension;
		};

		nvrhi::ComputePipelineHandle CreateComputePipeline(const ComputeContext& context, std::string source, const char* debugName)
		{
			size_t versionEnd = source.find('\n');
			assert(source.compare(0, 8, "#version") == 0 && versionEnd != std::string::npos);
			/* glslang defines VULKAN when compiling for Vulkan, which selects the NVRHI bindings in the IBL shaders */
			source.insert(versionEnd + 1, "#define IMAGE_FORMAT " + context.imageFormat + "\n");
			nvrhi::ShaderHandle shader = CreateShader(nvrhi::ShaderType::Compute, source, debugName);
			if (!shader)
				return nullptr;
			return context.device->createComputePipeline(nvrhi::ComputePipelineDesc()
				.setComputeShader(shader)
				.addBindingLayout(context.layout));
		}

		nvrhi::ComputePipelineHandle CreateComputePipelineFromFile(const ComputeContext& context, const std::string& filePath)
		{
			std::ifstream ifs(filePath);
			if (ifs.fail())
			{
				std::cout << "[NvrhiIbl] Could not read shader file: " << filePath << std::endl;
				return nullptr;
			}
			std::string source((std::istreambuf_iterator<char>(ifs)), (std::istreambuf_iterator<char>()));
			return CreateComputePipeline(context, source, filePath.c_str());
		}

		void Dispatch(const ComputeContext& context, nvrhi::IComputePipeline* pipeline, const TextureView& input, const TextureView& output,
			const PushConstants& pushConstants, glm::uvec3 groupCount)
		{
			nvrhi::BindingSetHandle bindingSet = context.device->createBindingSet(nvrhi::BindingSetDesc()
				.addItem(nvrhi::BindingSetItem::Texture_SRV(0, input.texture, nvrhi::Format::UNKNOWN, input.subresources, input.dimension))
				.addItem(nvrhi::BindingSetItem::Sampler(1, context.sampler))
				.addItem(nvrhi::BindingSetItem::Texture_UAV(2, output.texture, nvrhi::Format::UNKNOWN, output.subresources, output.dimension))
				.addItem(nvrhi::BindingSetItem::PushConstants(0, sizeof(PushConstants))), context.layout);
			context.commandList->setComputeState(nvrhi::ComputeState().setPipeline(pipeline).addBindingSet(bindingSet));
			context.commandList->setPushConstants(&pushConstants, sizeof(PushConstants));
			context.commandList->dispatch(groupCount.x, groupCount.y, groupCount.z);
		}

		nvrhi::TextureHandle CreateStorageTexture(nvrhi::IDevice* device, uint32_t size, nvrhi::TextureDimension dimension,
			nvrhi::Format format, uint32_t mipLevels, const char* debugName)
		{
			return device->createTexture(nvrhi::TextureDesc()
				.setWidth(size)
				.setHeight(size)
				.setDimension(dimension)
				.setArraySize(dimension == nvrhi::TextureDimension::TextureCube ? 6 : 1)
				.setMipLevels(mipLevels)
				.setFormat(format)
				.setIsUAV(true)
				.setInitialState(nvrhi::ResourceStates::ShaderResource)
				.setKeepInitialState(true)
				.setDebugName(debugName));
		}

		uint32_t GetMipLevelCount(uint32_t size)
		{
			uint32_t levels = 1;
			while (size >> levels)
				levels++;
			return levels;
		}

		nvrhi::TextureSubresourceSet MipLevel(uint32_t mipLevel)
		{
			return nvrhi::TextureSubresourceSet(mipLevel, 1, 0, nvrhi::TextureSubresourceSet::AllArraySlices);
		}
	}
}

bool sf::Renderer::Nvrhi::GenerateEnvironment(const Bitmap& equirectBitmap, DataType hdrDataType, Environment& environment)
{
	assert(hdrDataType == DataType::f16 || hdrDataType == DataType::f32);
	bool halfFloat = hdrDataType == DataType::f16;
	if (equirectBitmap.buffer == nullptr)
		return false;
	nvrhi::TextureHandle equirectTexture = CreateTextureFromBitmap(equirectBitmap, false);

	ComputeContext context;
	context.device = GetDevice();
	context.commandList = GetCommandList();
	context.imageFormat = halfFloat ? "rgba16f" : "rgba32f";
	context.layout = context.device->createBindingLayout(nvrhi::BindingLayoutDesc()
		.setVisibility(nvrhi::ShaderType::Compute)
		.setRegisterSpaceAndDescriptorSet(0)
		.setBindingOffsets(nvrhi::VulkanBindingOffsets().setShaderResourceOffset(0).setSamplerOffset(0).setConstantBufferOffset(0).setUnorderedAccessViewOffset(0))
		.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0))
		.addItem(nvrhi::BindingLayoutItem::Sampler(1))
		.addItem(nvrhi::BindingLayoutItem::Texture_UAV(2))
		.addItem(nvrhi::BindingLayoutItem::PushConstants(0, sizeof(PushConstants))));
	context.sampler = context.device->createSampler(nvrhi::SamplerDesc()
		.setAllFilters(true)
		.setAllAddressModes(nvrhi::SamplerAddressMode::ClampToEdge));

	nvrhi::ComputePipelineHandle equirectToCubePipeline = CreateComputePipelineFromFile(context, "assets/shaders/ibl/equirect2cube.comp.glsl");
	nvrhi::ComputePipelineHandle downsamplePipeline = CreateComputePipeline(context, downsampleShaderSource, "Cubemap downsample");
	nvrhi::ComputePipelineHandle prefilterPipeline = CreateComputePipelineFromFile(context, "assets/shaders/ibl/spmap.comp.glsl");
	nvrhi::ComputePipelineHandle irradiancePipeline = CreateComputePipelineFromFile(context, "assets/shaders/ibl/irmap.comp.glsl");
	if (!equirectToCubePipeline || !downsamplePipeline || !prefilterPipeline || !irradiancePipeline)
		return false;

	nvrhi::Format cubemapFormat = halfFloat ? nvrhi::Format::RGBA16_FLOAT : nvrhi::Format::RGBA32_FLOAT;
	nvrhi::ICommandList* commandList = context.commandList;
	const PushConstants noPushConstants = { 0, 0.0f };
	const nvrhi::TextureDimension cube = nvrhi::TextureDimension::TextureCube;
	const nvrhi::TextureDimension array = nvrhi::TextureDimension::Texture2DArray;

	/* Environment cubemap with a full mip chain, sampled by the prefilter pass */
	uint32_t environmentMipLevels = GetMipLevelCount(ENVIRONMENT_MAP_SIZE);
	nvrhi::TextureHandle cubemap = CreateStorageTexture(context.device, ENVIRONMENT_MAP_SIZE, cube, cubemapFormat, environmentMipLevels, "Environment");
	Dispatch(context, equirectToCubePipeline,
		{ equirectTexture, nvrhi::AllSubresources, nvrhi::TextureDimension::Texture2D }, { cubemap, MipLevel(0), cube },
		noPushConstants, { ENVIRONMENT_MAP_SIZE / 32, ENVIRONMENT_MAP_SIZE / 32, 6 });
	for (uint32_t level = 1; level < environmentMipLevels; level++)
	{
		uint32_t size = glm::max(1u, (uint32_t) ENVIRONMENT_MAP_SIZE >> level);
		Dispatch(context, downsamplePipeline, { cubemap, MipLevel(level - 1), array }, { cubemap, MipLevel(level), array },
			noPushConstants, { (size + 7) / 8, (size + 7) / 8, 6 });
	}

	/* Specular, the first level is the environment itself and the rest are prefiltered with increasing roughness */
	nvrhi::TextureHandle prefilter = CreateStorageTexture(context.device, ENVIRONMENT_MAP_SIZE, cube, cubemapFormat, environmentMipLevels, "Prefiltered environment");
	for (uint32_t face = 0; face < 6; face++)
	{
		nvrhi::TextureSlice slice = nvrhi::TextureSlice().setArraySlice(face).setMipLevel(0);
		commandList->copyTexture(prefilter, slice, cubemap, slice);
	}
	float deltaRoughness = 1.0f / glm::max(float(environmentMipLevels - 1), 1.0f);
	for (uint32_t level = 1; level < environmentMipLevels; level++)
	{
		uint32_t groupCount = glm::max(1u, ((uint32_t) ENVIRONMENT_MAP_SIZE >> level) / 32);
		Dispatch(context, prefilterPipeline, { cubemap, nvrhi::AllSubresources, cube }, { prefilter, MipLevel(level), cube },
			{ 0, level * deltaRoughness }, { groupCount, groupCount, 6 });
	}

	/* Diffuse */
	nvrhi::TextureHandle irradiance = CreateStorageTexture(context.device, IRRADIANCE_MAP_SIZE, cube, cubemapFormat, 1, "Irradiance");
	Dispatch(context, irradiancePipeline, { cubemap, nvrhi::AllSubresources, cube }, { irradiance, MipLevel(0), cube },
		noPushConstants, { IRRADIANCE_MAP_SIZE / 32, IRRADIANCE_MAP_SIZE / 32, 6 });

	/* The BRDF lookup table does not depend on the environment */
	if (!environment.brdfLut)
	{
		ComputeContext lutContext = context;
		lutContext.imageFormat = halfFloat ? "rg16f" : "rg32f";
		nvrhi::ComputePipelineHandle lutPipeline = CreateComputePipelineFromFile(lutContext, "assets/shaders/ibl/spbrdf.comp.glsl");
		if (!lutPipeline)
			return false;
		nvrhi::TextureHandle brdfLut = CreateStorageTexture(context.device, BRDF_LUT_SIZE, nvrhi::TextureDimension::Texture2D,
			halfFloat ? nvrhi::Format::RG16_FLOAT : nvrhi::Format::RG32_FLOAT, 1, "BRDF LUT");
		/* The shader has no input, any 2D texture fills the slot */
		Dispatch(lutContext, lutPipeline, { equirectTexture, nvrhi::AllSubresources, nvrhi::TextureDimension::Texture2D },
			{ brdfLut, MipLevel(0), nvrhi::TextureDimension::Texture2D }, noPushConstants, { BRDF_LUT_SIZE / 32, BRDF_LUT_SIZE / 32, 1 });
		environment.brdfLut = brdfLut;
	}

	environment.cubemap = cubemap;
	environment.prefilter = prefilter;
	environment.irradiance = irradiance;
	return true;
}
