#pragma once

#include <string>
#include <nvrhi/nvrhi.h>

#include <Bitmap.h>

namespace sf::Renderer::Nvrhi
{
	struct Environment
	{
		nvrhi::TextureHandle cubemap;    // the environment itself, drawn by the skybox
		nvrhi::TextureHandle irradiance; // diffuse IBL
		nvrhi::TextureHandle prefilter;  // specular IBL, roughness increases with the mip level
		nvrhi::TextureHandle brdfLut;    // kept when switching environments
	};

	/* Records the same compute passes as IblHelper into the frame command list */
	bool GenerateEnvironment(const Bitmap& equirectBitmap, DataType hdrDataType, Environment& environment);
}
