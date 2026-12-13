#include <assets/shaders/quaternion.h>

layout(location = 3) in vec3 fWorldPos;
layout(location = 4) in vec2 fTexCoords;
layout(location = 5) in float fVertexAo;

uniform bool useColorSampler = false;
uniform sampler2D colorSampler;
uniform vec3 color = vec3(1.0, 1.0, 1.0);

uniform bool useAoSampler = true;
uniform sampler3D aoSampler;
uniform vec3 aoSamplerOrigin;
uniform vec3 aoSamplerSize;
uniform vec3 aoSamplerModelPosition;
uniform vec4 aoSamplerModelRotation;

/* The terrain's baked AO under the fragment, pixel (i, j) of it is at terrainAoOrigin + (i, 0, -j) * terrainAoPixelSize */
uniform bool useTerrainAo = false;
uniform sampler2D terrainAoSampler;
uniform vec3 terrainAoOrigin;
uniform float terrainAoPixelSize;
uniform float terrainAoResolution;

void main()
{
	float raw = fVertexAo;
	if (useAoSampler)
	{
		vec4 rotUndo = QuatConjugate(aoSamplerModelRotation);
		vec3 vecModelSpace = QuatRotateVector(rotUndo, fWorldPos - aoSamplerModelPosition);
		vec3 sampleVector = (vecModelSpace - aoSamplerOrigin) / aoSamplerSize;
		raw *= texture(aoSampler, sampleVector).r;
	}
	else if (useTerrainAo)
	{
		vec2 pixel = vec2(fWorldPos.x - terrainAoOrigin.x, terrainAoOrigin.z - fWorldPos.z) / terrainAoPixelSize;
		raw *= texture(terrainAoSampler, (pixel + 0.5) / terrainAoResolution).r;
	}

	vec3 finalColor = useColorSampler ? texture(colorSampler, fTexCoords).rgb : color;
	// vec3 finalColor = texture(colorSampler, fTexCoords).rgb;
	float corrected = pow(raw, 1.0 / 2.2);
	// OUT_COLOR = vec4(vec3(pow(raw, 1.0 / 2.2)), 1.0);
	OUT_COLOR = vec4(finalColor * corrected, 1.0);
}