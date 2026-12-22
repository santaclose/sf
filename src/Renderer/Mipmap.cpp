#include "Mipmap.h"

#include <cassert>

std::vector<uint8_t> sf::Renderer::Mipmap::DownsampleU8(const std::vector<uint8_t>& source, const glm::uvec3& sourceSize, const glm::uvec3& targetSize, uint32_t channelCount)
{
	std::vector<uint8_t> out(targetSize.x * targetSize.y * targetSize.z * channelCount);
	for (uint32_t z = 0; z < targetSize.z; z++)
	for (uint32_t y = 0; y < targetSize.y; y++)
	for (uint32_t x = 0; x < targetSize.x; x++)
	{
		for (uint32_t c = 0; c < channelCount; c++)
		{
			uint32_t sum = 0, count = 0;
			for (uint32_t dz = 0; dz < (sourceSize.z > 1 ? 2u : 1u); dz++)
			for (uint32_t dy = 0; dy < (sourceSize.y > 1 ? 2u : 1u); dy++)
			for (uint32_t dx = 0; dx < (sourceSize.x > 1 ? 2u : 1u); dx++)
			{
				glm::uvec3 s = glm::min(glm::uvec3(x * 2 + dx, y * 2 + dy, z * 2 + dz), sourceSize - glm::uvec3(1));
				sum += source[((s.z * sourceSize.y + s.y) * sourceSize.x + s.x) * channelCount + c];
				count++;
			}
			out[((z * targetSize.y + y) * targetSize.x + x) * channelCount + c] = (uint8_t) ((sum + count / 2) / count);
		}
	}
	return out;
}

float sf::Renderer::Mipmap::AlphaCoverageU8(const std::vector<uint8_t>& level, uint32_t channelCount, float alphaReference)
{
	uint32_t texelCount = (uint32_t) level.size() / channelCount;
	uint32_t covered = 0;
	for (uint32_t i = 0; i < texelCount; i++)
		covered += (float) level[i * channelCount + channelCount - 1] / 255.0f > alphaReference;
	return (float) covered / (float) texelCount;
}

void sf::Renderer::Mipmap::ScaleAlphaToCoverageU8(std::vector<uint8_t>& level, uint32_t channelCount, float coverage, float alphaReference, bool premultipliedAlpha)
{
	assert(alphaReference > 0.0f && alphaReference < 1.0f);

	/* Coverage only depends on how many texels have each alpha value */
	uint32_t texelCount = (uint32_t) level.size() / channelCount;
	uint32_t histogram[256] = {};
	for (uint32_t i = 0; i < texelCount; i++)
		histogram[level[i * channelCount + channelCount - 1]]++;
	auto coverageAt = [&](float reference)
	{
		uint32_t covered = 0;
		for (uint32_t a = 0; a < 256; a++)
			covered += (float) a / 255.0f > reference ? histogram[a] : 0;
		return (float) covered / (float) texelCount;
	};

	/* Bisect for the reference that gives the wanted coverage, coverage goes down as the reference goes up */
	float minReference = 0.0f, maxReference = 1.0f, reference = 0.5f;
	for (uint32_t i = 0; i < 16; i++)
	{
		float current = coverageAt(reference);
		if (current > coverage)
			minReference = reference;
		else if (current < coverage)
			maxReference = reference;
		else
			break;
		reference = (minReference + maxReference) * 0.5f;
	}

	/* Scaling alpha by this moves texels above the found reference above alphaReference */
	float scale = alphaReference / glm::max(reference, 1.0f / 255.0f);
	for (uint32_t i = 0; i < texelCount; i++)
	{
		uint8_t* texel = &level[i * channelCount];
		uint8_t& alpha = texel[channelCount - 1];
		uint8_t oldAlpha = alpha;
		alpha = (uint8_t) glm::min((float) alpha * scale + 0.5f, 255.0f);
		if (!premultipliedAlpha || oldAlpha == 0)
			continue;
		/* Not scale, alpha is clamped and rounded */
		float colorScale = (float) alpha / (float) oldAlpha;
		for (uint32_t c = 0; c < channelCount - 1; c++)
			texel[c] = (uint8_t) glm::min((float) texel[c] * colorScale + 0.5f, 255.0f);
	}
}
