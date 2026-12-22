#include "NvrhiTexture.h"

#include <iostream>
#include <vector>
#include <cstring>
#include <cassert>

#include <Renderer/Nvrhi/NvrhiContext.h>
#include <Renderer/Mipmap.h>

namespace sf::Renderer::Nvrhi
{
	namespace
	{
		bool GetFormat(DataType dataType, uint32_t channelCount, nvrhi::Format& format)
		{
			static const nvrhi::Format u8Formats[] = { nvrhi::Format::R8_UNORM, nvrhi::Format::RG8_UNORM, nvrhi::Format::UNKNOWN, nvrhi::Format::RGBA8_UNORM };
			static const nvrhi::Format u16Formats[] = { nvrhi::Format::R16_UNORM, nvrhi::Format::RG16_UNORM, nvrhi::Format::UNKNOWN, nvrhi::Format::RGBA16_UNORM };
			static const nvrhi::Format f16Formats[] = { nvrhi::Format::R16_FLOAT, nvrhi::Format::RG16_FLOAT, nvrhi::Format::UNKNOWN, nvrhi::Format::RGBA16_FLOAT };
			static const nvrhi::Format f32Formats[] = { nvrhi::Format::R32_FLOAT, nvrhi::Format::RG32_FLOAT, nvrhi::Format::UNKNOWN, nvrhi::Format::RGBA32_FLOAT };
			if (channelCount < 1 || channelCount > 4)
				return false;
			switch (dataType)
			{
			case DataType::u8: format = u8Formats[channelCount - 1]; break;
			case DataType::u16: format = u16Formats[channelCount - 1]; break;
			case DataType::f16: format = f16Formats[channelCount - 1]; break;
			case DataType::f32: format = f32Formats[channelCount - 1]; break;
			default: return false;
			}
			return format != nvrhi::Format::UNKNOWN;
		}

		/* Three channel formats are rarely sampleable in Vulkan, add an opaque alpha channel */
		std::vector<uint8_t> AddAlphaChannel(const Bitmap& bitmap, uint32_t texelCount)
		{
			uint32_t channelSize = GetDataTypeSize(bitmap.dataType);
			uint8_t one[4] = {};
			switch (bitmap.dataType)
			{
			case DataType::u8: one[0] = 0xff; break;
			case DataType::u16: one[0] = one[1] = 0xff; break;
			case DataType::f16: { uint16_t half = 0x3c00; memcpy(one, &half, 2); break; }
			case DataType::f32: { float f = 1.0f; memcpy(one, &f, 4); break; }
			default: break;
			}
			std::vector<uint8_t> out(texelCount * 4 * channelSize);
			for (uint32_t i = 0; i < texelCount; i++)
			{
				memcpy(&out[i * 4 * channelSize], bitmap.buffer + i * 3 * channelSize, 3 * channelSize);
				memcpy(&out[(i * 4 + 3) * channelSize], one, channelSize);
			}
			return out;
		}
	}
}

nvrhi::TextureHandle sf::Renderer::Nvrhi::CreateTextureFromBitmap(const Bitmap& bitmap, bool mipmap)
{
	assert(bitmap.buffer != nullptr);
	uint32_t channelCount = bitmap.channelCount == 3 ? 4 : bitmap.channelCount;
	nvrhi::Format format;
	if (!GetFormat(bitmap.dataType, channelCount, format))
	{
		std::cout << "[NvrhiTexture] Bitmap format not supported" << std::endl;
		return nullptr;
	}

	bool is3D = bitmap.depth > 1;
	glm::uvec3 size(bitmap.width, bitmap.height, is3D ? bitmap.depth : 1);
	uint32_t texelCount = size.x * size.y * size.z;
	uint32_t texelSize = GetDataTypeSize(bitmap.dataType) * channelCount;

	std::vector<uint8_t> level;
	if (bitmap.channelCount == 3)
		level = AddAlphaChannel(bitmap, texelCount);
	else
		level.assign(bitmap.buffer, bitmap.buffer + texelCount * texelSize);

	/* Only 8 bit data gets mipmaps for now */
	uint32_t mipLevels = 1;
	if (mipmap && bitmap.dataType == DataType::u8)
	{
		uint32_t largest = glm::max(size.x, glm::max(size.y, size.z));
		while ((largest >> mipLevels) > 0)
			mipLevels++;
	}

	nvrhi::TextureDesc desc;
	desc.setWidth(size.x)
		.setHeight(size.y)
		.setDepth(size.z)
		.setDimension(is3D ? nvrhi::TextureDimension::Texture3D : nvrhi::TextureDimension::Texture2D)
		.setFormat(format)
		.setMipLevels(mipLevels)
		.setInitialState(nvrhi::ResourceStates::ShaderResource)
		.setKeepInitialState(true)
		.setDebugName("Bitmap");
	nvrhi::TextureHandle texture = GetDevice()->createTexture(desc);

	nvrhi::ICommandList* commandList = GetCommandList();
	/* Each mip is built from the previous one before its alpha gets scaled */
	bool preserveAlphaCoverage = mipLevels > 1 && channelCount == 4 && bitmap.alphaCoverageThreshold > 0.0f;
	float alphaCoverage = preserveAlphaCoverage ? Mipmap::AlphaCoverageU8(level, channelCount, bitmap.alphaCoverageThreshold) : 0.0f;

	glm::uvec3 levelSize = size;
	for (uint32_t mip = 0; mip < mipLevels; mip++)
	{
		if (preserveAlphaCoverage && mip > 0)
		{
			std::vector<uint8_t> scaledLevel = level;
			Mipmap::ScaleAlphaToCoverageU8(scaledLevel, channelCount, alphaCoverage, bitmap.alphaCoverageThreshold, bitmap.hasPremultipliedAlpha);
			commandList->writeTexture(texture, 0, mip, scaledLevel.data(), levelSize.x * texelSize, levelSize.x * levelSize.y * texelSize);
		}
		else
			commandList->writeTexture(texture, 0, mip, level.data(), levelSize.x * texelSize, levelSize.x * levelSize.y * texelSize);
		if (mip + 1 < mipLevels)
		{
			glm::uvec3 nextSize = glm::max(levelSize / 2u, glm::uvec3(1));
			level = Mipmap::DownsampleU8(level, levelSize, nextSize, channelCount);
			levelSize = nextSize;
		}
	}
	return texture;
}

nvrhi::TextureHandle sf::Renderer::Nvrhi::CreateBlackTexture(TextureDimension dimension)
{
	nvrhi::TextureDesc desc;
	desc.setWidth(1)
		.setHeight(1)
		.setFormat(nvrhi::Format::RGBA8_UNORM)
		.setInitialState(nvrhi::ResourceStates::ShaderResource)
		.setKeepInitialState(true)
		.setDebugName("Black");
	uint32_t layerCount = 1;
	switch (dimension)
	{
	case TextureDimension::Texture2D: desc.setDimension(nvrhi::TextureDimension::Texture2D); break;
	case TextureDimension::Texture3D: desc.setDimension(nvrhi::TextureDimension::Texture3D); break;
	case TextureDimension::TextureCube: desc.setDimension(nvrhi::TextureDimension::TextureCube).setArraySize(6); layerCount = 6; break;
	case TextureDimension::Texture2DArray: desc.setDimension(nvrhi::TextureDimension::Texture2DArray); break;
	}
	nvrhi::TextureHandle texture = GetDevice()->createTexture(desc);
	const uint8_t black[4] = { 0, 0, 0, 255 };
	for (uint32_t layer = 0; layer < layerCount; layer++)
		GetCommandList()->writeTexture(texture, layer, 0, black, 4, 4);
	return texture;
}
