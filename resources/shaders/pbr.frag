#version 430 core

const int SHADOW_CASCADES = 4;
const float CASCADE_BLEND = 0.1;
const float NORMAL_OFFSET_MIN = 0.3;
const float NORMAL_OFFSET_SLOPE = 2.0;
const float POINT_NORMAL_OFFSET_MIN = 0.5;
const float POINT_NORMAL_OFFSET_SLOPE = 2.5;
const float SPOT_NORMAL_OFFSET_MIN = 0.3;
const float SPOT_NORMAL_OFFSET_SLOPE = 2.0;
const float PI = 3.14159265359;
const float MIN_DIRECT_ROUGHNESS = 0.089;
const float MAX_RADIANCE = 65000.0;

in vec3 worldPosition;
in vec3 worldNormal;
in float viewDepth;
in vec2 texCoord;

out vec4 FragmentColor;

uniform vec3 baseColor;
uniform float metallic;
uniform float roughness;
uniform float ao = 1.0;
uniform vec3 emission = vec3(0.0);
uniform vec3 cameraPosition;

uniform vec3 lightDirection;
uniform vec3 lightColor;

uniform vec3 pointLightPosition;
uniform vec3 pointLightColor;
uniform float pointLightRange;

uniform mat4 spotLightMatrix;
uniform vec3 spotLightPosition;
uniform vec3 spotLightDirection;
uniform vec3 spotLightColor;
uniform float spotLightRange;
uniform float spotLightCosInner;
uniform float spotLightCosOuter;
uniform float spotShadowTexelScale;

uniform mat4 lightSpaceMatrices[SHADOW_CASCADES];
uniform float cascadeSplits[SHADOW_CASCADES];
uniform float cascadeTexelSizes[SHADOW_CASCADES];
uniform bool debugCascades = false;

layout(binding = 0) uniform samplerCube irradianceMap;
layout(binding = 1) uniform samplerCube prefilteredMap;
layout(binding = 2) uniform sampler2D brdfLUT;
layout(binding = 3) uniform sampler2DArrayShadow shadowMap;
layout(binding = 4) uniform samplerCubeShadow pointShadowMap;
layout(binding = 5) uniform sampler2DShadow spotShadowMap;
layout(binding = 6) uniform sampler2D colorTexture;
layout(binding = 7) uniform sampler2D metallicTexture;
layout(binding = 8) uniform sampler2D roughnessTexture;
layout(binding = 9) uniform sampler2D emissionTexture;
uniform float prefilteredMaxLod;

vec3 FresnelSchlick(float cosTheta, vec3 F0) {
	return F0 + (1.0 - F0) * pow(1.0 - cosTheta, 5.0);
}

vec3 FresnelSchlickRoughness(float NDotV, vec3 F0, float roughness) {
	return F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(1.0 - NDotV, 5.0);
}

float DistributionGGX(float NDotH, float roughness) {
	float a = roughness * roughness;
	float a2 = a * a;
	float d = NDotH * NDotH * (a2 - 1.0) + 1.0;
	return a2 / (PI * d * d);
}

float GeometrySchlickGGX(float NDotX, float roughness) {
	float r = roughness + 1.0;
	float k = r * r / 8.0;
	return NDotX / (NDotX * (1.0 - k) + k);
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

	return ao*(diffuse + specular);
}

vec3 CalculateDirect(vec3 N, vec3 V, vec3 L, vec3 radiance, float metallic, float roughness, vec3 F0, vec3 baseColor) {
	float NDotL = max(dot(N, L), 0.0);
	if (NDotL <= 0.0) {
		return vec3(0.0);
	}
	float NDotV = max(dot(N, V), 1e-4);
	vec3 H = normalize(V + L);
	float NDotH = max(dot(N, H), 0.0);
	float HDotV = max(dot(H, V), 0.0);

	float directRoughness = max(roughness, MIN_DIRECT_ROUGHNESS);
	float D = DistributionGGX(NDotH, directRoughness);
	float G = GeometrySchlickGGX(NDotV, directRoughness) * GeometrySchlickGGX(NDotL, directRoughness);
	vec3 F = FresnelSchlick(HDotV, F0);

	vec3 specular = D * G * F / (4.0 * NDotV * NDotL + 1e-4);
	vec3 kD = (1.0 - F) * (1.0 - metallic);
	return (kD * baseColor / PI + specular) * radiance * NDotL;
}

float SampleCascade(int cascade, vec3 N, float NDotL) {
	float sinTheta = sqrt(1.0 - NDotL * NDotL);
	float offset = cascadeTexelSizes[cascade] * (NORMAL_OFFSET_MIN + NORMAL_OFFSET_SLOPE * sinTheta);
	vec4 lightPosition = lightSpaceMatrices[cascade] * vec4(worldPosition + N * offset, 1.0);
	vec3 projected = lightPosition.xyz / lightPosition.w * 0.5 + 0.5;
	if (projected.z >= 1.0) {
		return 1.0;
	}

	vec2 texel = 1.0 / vec2(textureSize(shadowMap, 0).xy);
	float lit = 0.0;
	for (int x = -1; x <= 1; ++x) {
		for (int y = -1; y <= 1; ++y) {
			lit += texture(shadowMap, vec4(projected.xy + vec2(x, y) * texel, float(cascade), projected.z));
		}
	}
	return lit / 9.0;
}

int SelectCascade() {
	for (int i = 0; i < SHADOW_CASCADES; ++i) {
		if (viewDepth < cascadeSplits[i]) {
			return i;
		}
	}
	return SHADOW_CASCADES;
}

float CalculateShadow(int cascade, vec3 N, float NDotL) {
	if (cascade >= SHADOW_CASCADES || NDotL <= 0.0) {
		return 1.0;
	}

	float shadow = SampleCascade(cascade, N, NDotL);
	float splitEnd = cascadeSplits[cascade];
	float splitStart = cascade == 0 ? 0.0 : cascadeSplits[cascade - 1];
	float blendStart = splitEnd - (splitEnd - splitStart) * CASCADE_BLEND;
	if (viewDepth > blendStart) {
		float next = cascade + 1 < SHADOW_CASCADES ? SampleCascade(cascade + 1, N, NDotL) : 1.0;
		shadow = mix(shadow, next, smoothstep(blendStart, splitEnd, viewDepth));
	}
	return shadow;
}

float RangeAttenuation(float lightDistance, float range) {
	float ratio = lightDistance / range;
	float window = clamp(1.0 - ratio * ratio * ratio * ratio, 0.0, 1.0);
	return window * window / (lightDistance * lightDistance + 1.0);
}

float CalculatePointShadow(vec3 N, float NDotL) {
	vec3 toFragment = worldPosition - pointLightPosition;
	float lightDistance = length(toFragment);
	if (lightDistance >= pointLightRange || NDotL <= 0.0) {
		return 1.0;
	}

	float texel = 2.0 * lightDistance / float(textureSize(pointShadowMap, 0).x);
	float sinTheta = sqrt(1.0 - NDotL * NDotL);
	vec3 offsetPosition = worldPosition + N * texel * (POINT_NORMAL_OFFSET_MIN + POINT_NORMAL_OFFSET_SLOPE * sinTheta);
	vec3 lookup = offsetPosition - pointLightPosition;
	float reference = length(lookup) / pointLightRange;

	vec3 direction = normalize(lookup);
	vec3 up = abs(direction.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
	vec3 tangent = normalize(cross(up, direction)) * texel;
	vec3 bitangent = cross(direction, tangent);

	float lit = 0.0;
	for (int x = -1; x <= 1; ++x) {
		for (int y = -1; y <= 1; ++y) {
			lit += texture(pointShadowMap, vec4(lookup + tangent * float(x) + bitangent * float(y), reference));
		}
	}
	return lit / 9.0;
}

float CalculateSpotShadow(vec3 N, float NDotL) {
	float axisDistance = dot(worldPosition - spotLightPosition, spotLightDirection);
	if (axisDistance <= 0.0 || axisDistance >= spotLightRange || NDotL <= 0.0) {
		return 1.0;
	}

	float texel = spotShadowTexelScale * axisDistance;
	float sinTheta = sqrt(1.0 - NDotL * NDotL);
	vec3 offsetPosition = worldPosition + N * texel * (SPOT_NORMAL_OFFSET_MIN + SPOT_NORMAL_OFFSET_SLOPE * sinTheta);
	vec4 lightPosition = spotLightMatrix * vec4(offsetPosition, 1.0);
	if (lightPosition.w <= 0.0) {
		return 1.0;
	}
	vec3 projected = lightPosition.xyz / lightPosition.w * 0.5 + 0.5;
	if (projected.z >= 1.0) {
		return 1.0;
	}

	vec2 texelUV = 1.0 / vec2(textureSize(spotShadowMap, 0));
	float lit = 0.0;
	for (int x = -1; x <= 1; ++x) {
		for (int y = -1; y <= 1; ++y) {
			lit += texture(spotShadowMap, vec3(projected.xy + vec2(x, y) * texelUV, projected.z));
		}
	}
	return lit / 9.0;
}

void main() {
	vec3 albedo = texture(colorTexture, texCoord).rgb * baseColor;
	float metalness = texture(metallicTexture, texCoord).r * metallic;
	float perceptualRoughness = texture(roughnessTexture, texCoord).r * roughness;
	vec3 emitted = texture(emissionTexture, texCoord).rgb * emission;

	vec3 N = normalize(worldNormal);
	vec3 V = normalize(cameraPosition - worldPosition);
	vec3 L = normalize(-lightDirection);
	vec3 F0 = mix(vec3(0.04), albedo, metalness);
	float NDotL = max(dot(N, L), 0.0);

	int cascade = SelectCascade();
	float shadow = CalculateShadow(cascade, N, NDotL);

	vec3 toPoint = pointLightPosition - worldPosition;
	float pointDistance = length(toPoint);
	vec3 pointL = toPoint / max(pointDistance, 1e-4);
	float pointNDotL = max(dot(N, pointL), 0.0);
	vec3 pointRadiance = pointLightColor * RangeAttenuation(pointDistance, pointLightRange);
	float pointShadow = CalculatePointShadow(N, pointNDotL);

	vec3 toSpot = spotLightPosition - worldPosition;
	float spotDistance = length(toSpot);
	vec3 spotL = toSpot / max(spotDistance, 1e-4);
	float spotNDotL = max(dot(N, spotL), 0.0);
	float spotCone = smoothstep(spotLightCosOuter, spotLightCosInner, dot(-spotL, spotLightDirection));
	vec3 spotRadiance = spotLightColor * RangeAttenuation(spotDistance, spotLightRange) * spotCone;
	float spotShadow = spotCone > 0.0 ? CalculateSpotShadow(N, spotNDotL) : 1.0;

	vec3 radiance = CalculateIBL(N, V, metalness, perceptualRoughness, F0, albedo);
	radiance += CalculateDirect(N, V, L, lightColor, metalness, perceptualRoughness, F0, albedo) * shadow;
	radiance += CalculateDirect(N, V, pointL, pointRadiance, metalness, perceptualRoughness, F0, albedo) * pointShadow;
	radiance += CalculateDirect(N, V, spotL, spotRadiance, metalness, perceptualRoughness, F0, albedo) * spotShadow;
	radiance += emitted;

	if (debugCascades) {
		const vec3 tints[SHADOW_CASCADES] = vec3[](vec3(1.0, 0.3, 0.3), vec3(0.3, 1.0, 0.3), vec3(0.3, 0.3, 1.0), vec3(1.0, 1.0, 0.3));
		radiance *= cascade < SHADOW_CASCADES ? tints[cascade] : vec3(1.0);
	}

	FragmentColor = vec4(min(radiance, vec3(MAX_RADIANCE)), 1.0);
}
