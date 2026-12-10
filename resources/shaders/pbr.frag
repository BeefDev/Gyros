#version 430 core

in vec3 worldPosition;
in vec3 worldNormal;

out vec4 FragmentColor;

uniform vec3 baseColor;
uniform float metallic;
uniform float roughness;
uniform float ao = 1.0;
uniform vec3 emission = vec3(0.0);
uniform vec3 cameraPosition;

layout(binding = 0) uniform samplerCube irradianceMap;
layout(binding = 1) uniform samplerCube prefilteredMap;
layout(binding = 2) uniform sampler2D brdfLUT;
uniform float prefilteredMaxLod;

vec3 FresnelSchlickRoughness(float NDotV, vec3 F0, float roughness) {
	return F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(1.0 - NDotV, 5.0);
}

vec3 CalculateIBL(vec3 N, vec3 V, float metallic, float roughness, vec3 F0, vec3 baseColor) {
	float NDotV = max(dot(N, V), 0.0);

	vec3 kS = FresnelSchlickRoughness(NDotV, F0, roughness);
	vec3 kD = (1.0 - kS) * (1.0 - metallic);
	vec3 diffuse = kD * baseColor * texture(irradianceMap, N).rgb;

	vec2 brdf = texture(brdfLUT, vec2(NDotV, roughness)).rg;
	vec3 R = reflect(-V, N);
	vec3 prefilteredRadiance = textureLod(prefilteredMap, R, roughness * prefilteredMaxLod).rgb;
	vec3 specular = prefilteredRadiance * (kS * brdf.x + brdf.y);

	return diffuse + specular;
}

void main() {
	vec3 N = normalize(worldNormal);
	vec3 V = normalize(cameraPosition - worldPosition);
	vec3 F0 = mix(vec3(0.04), baseColor, metallic);

	vec3 radiance = CalculateIBL(N, V, metallic, roughness, F0, baseColor) * ao + emission;
	FragmentColor = vec4(radiance, 1.0);
}
