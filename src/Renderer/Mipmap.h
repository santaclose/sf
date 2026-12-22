#pragma once

#include <vector>
#include <cstdint>
#include <glm/glm.hpp>

namespace sf::Renderer::Mipmap
{
	/* Box filter for 8 bit data, matching what glGenerateMipmap does for these textures */
	std::vector<uint8_t> DownsampleU8(const std::vector<uint8_t>& source, const glm::uvec3& sourceSize, const glm::uvec3& targetSize, uint32_t channelCount);

	/* Fraction of texels whose alpha (last channel) is above alphaReference */
	float AlphaCoverageU8(const std::vector<uint8_t>& level, uint32_t channelCount, float alphaReference);

	/* Scales alpha so the level has the given coverage, see https://the-witness.net/news/2010/09/computing-alpha-mipmaps/
	With premultipliedAlpha the other channels are scaled like each texel's alpha, so dividing by it still gives the same color */
	void ScaleAlphaToCoverageU8(std::vector<uint8_t>& level, uint32_t channelCount, float coverage, float alphaReference, bool premultipliedAlpha);
}
