#pragma once

#include <nvrhi/nvrhi.h>

#include <Bitmap.h>
#include <Renderer/Nvrhi/NvrhiShader.h>

namespace sf::Renderer::Nvrhi
{
	/* Uploads through the frame command list, 2D if depth <= 1 and 3D otherwise like GlTexture */
	nvrhi::TextureHandle CreateTextureFromBitmap(const Bitmap& bitmap, bool mipmap = true);

	/* 1x1 texture used where OpenGL would sample an unbound texture unit */
	nvrhi::TextureHandle CreateBlackTexture(TextureDimension dimension);
}
