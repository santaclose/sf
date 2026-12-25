#pragma once

#include <Material.h>
#include <BufferLayout.h>
#include <Renderer/Backend.h>

/* Shared by the backends, Renderer.cpp only knows about ShaderPart */
namespace sf
{
	/* Everything that makes the programs of a material different from each other */
	struct ShaderVariant
	{
		/* Can be empty if using mesh shading */
		Buffer::Layout vertexBufferLayout;
		/* If it isn't empty the PARTICLES buffer is declared after the material's buffers */
		Buffer::Layout particleBufferLayout;
		Renderer::ShaderPart part = Renderer::ShaderPart::Full;

		inline uint64_t GetKey() const
		{
			static_assert((uint32_t) Buffer::Component::MAX <= 16u, "Each layout has 16 bits of the key");
			return (uint64_t) vertexBufferLayout.GetBitmask() | ((uint64_t) particleBufferLayout.GetBitmask() << 16) | ((uint64_t) part << 32);
		}
	};

	/* The material a draw takes its pipeline settings from. Impostors run the mesh's shaders with its uniforms,
	but they're always drawn as the same kind of quad */
	inline const Material& GetPipelineMaterial(const Material& material, Renderer::ShaderPart part)
	{
		static const Material impostorMaterial = []()
		{
			Material quadMaterial;
			quadMaterial.usesAlphaToCoverage = true;
			return quadMaterial;
		}();
		return part == Renderer::ShaderPart::Impostor ? impostorMaterial : material;
	}
}
