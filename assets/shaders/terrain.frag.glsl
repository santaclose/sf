in TE_OUT {
	vec3 worldPos;
	vec2 uv;
} fs_in;

uniform sampler2D aoTexture;

/* Set by Terrain::SetLayers, splatmap channel i is layer i's weight */
uniform bool useLayers = false;
uniform sampler2D splatmapTexture;
uniform sampler2D layerAlbedo0;
uniform sampler2D layerAlbedo1;
uniform sampler2D layerAlbedo2;
uniform sampler2D layerAlbedo3;
/* Meters each layer's texture covers before repeating */
uniform vec4 layerTileSizes = vec4(4.0);

void main()
{
	vec3 albedo = vec3(1.0);
	if (useLayers)
	{
		vec4 weights = texture(splatmapTexture, fs_in.uv);
		weights /= max(weights.r + weights.g + weights.b + weights.a, 0.0001);
		vec2 position = fs_in.worldPos.xz;
		albedo = texture(layerAlbedo0, position / layerTileSizes.x).rgb * weights.r +
			texture(layerAlbedo1, position / layerTileSizes.y).rgb * weights.g +
			texture(layerAlbedo2, position / layerTileSizes.z).rgb * weights.b +
			texture(layerAlbedo3, position / layerTileSizes.w).rgb * weights.a;
	}
	OUT_COLOR = vec4(albedo * texture(aoTexture, fs_in.uv).r, 1.0);
}
