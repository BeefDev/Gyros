#version 430 core

in vec2 textureCoordinates;

out vec4 FragmentColor;

layout(binding = 0) uniform sampler2D hdrImage;
layout(binding = 1) uniform sampler2D bloomImage;
uniform float bloomStrength = 0.04;
uniform float exposure = 0.5;
uniform float gamma = 2.2;

const float AGX_DISPLAY_GAMMA = 2.2;

const mat3 AGX_INSET = mat3(
	0.842479062253094, 0.0423282422610123, 0.0423756549057051,
	0.0784335999999992, 0.878468636469772, 0.0784336,
	0.0792237451477643, 0.0791661274605434, 0.879142973793104);

const mat3 AGX_OUTSET = mat3(
	1.19687900512017, -0.0528968517574562, -0.0529716355144438,
	-0.0980208811401368, 1.15190312990417, -0.0980434501171241,
	-0.0990297440797205, -0.0989611768448433, 1.15107367264116);

const float AGX_MIN_EV = -12.47393;
const float AGX_MAX_EV = 4.026069;

vec3 AgXContrast(vec3 x) {
	vec3 x2 = x * x;
	vec3 x4 = x2 * x2;
	return 15.5 * x4 * x2
		- 40.14 * x4 * x
		+ 31.96 * x4
		- 6.868 * x2 * x
		+ 0.4298 * x2
		+ 0.1191 * x
		- 0.00232;
}

vec3 AgX(vec3 color) {
	color = AGX_INSET * color;
	color = clamp(log2(max(color, vec3(1e-10))), AGX_MIN_EV, AGX_MAX_EV);
	color = (color - AGX_MIN_EV) / (AGX_MAX_EV - AGX_MIN_EV);
	color = AgXContrast(color);
	color = AGX_OUTSET * color;
	return clamp(color, 0.0, 1.0);
}

void main() {
	vec3 scene = texture(hdrImage, textureCoordinates).rgb;
	vec3 bloom = textureLod(bloomImage, textureCoordinates, 0.0).rgb;
	vec3 hdr = mix(scene, bloom, bloomStrength) * exposure;
	FragmentColor = vec4(pow(AgX(hdr), vec3(AGX_DISPLAY_GAMMA / gamma)), 1.0);
}
