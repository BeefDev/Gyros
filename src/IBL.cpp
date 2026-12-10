#include "IBL.h"
#include "Cubemap.h"
#include "FrameBuffer.h"
#include "Gyros.h"
#include "Mesh.h"
#include "Shader.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

namespace Gyros {

	static const char* const SAMPLING_SOURCE = R"(
const float PI = 3.14159265358979;

float RadicalInverse_VdC(uint bits) {
	bits = (bits << 16u) | (bits >> 16u);
	bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
	bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
	bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
	bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
	return float(bits) * 2.3283064365386963e-10;
}

vec2 Hammersley(uint i, uint count) {
	return vec2(float(i) / float(count), RadicalInverse_VdC(i));
}

vec3 ImportanceSampleGGX(vec2 uniformSample, vec3 N, float alpha) {
	float phi = 2.0 * PI * uniformSample.x;
	float cosTheta = sqrt((1.0 - uniformSample.y) / (1.0 + (alpha * alpha - 1.0) * uniformSample.y));
	float sinTheta = sqrt(1.0 - cosTheta * cosTheta);
	vec3 H = vec3(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta);

	vec3 up = abs(N.z) < 0.999 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
	vec3 tangent = normalize(cross(up, N));
	vec3 bitangent = cross(N, tangent);
	return tangent * H.x + bitangent * H.y + N * H.z;
}

float DistributionGGX(float NDotH, float alpha) {
	float alpha2 = alpha * alpha;
	float denominator = NDotH * NDotH * (alpha2 - 1.0) + 1.0;
	return alpha2 / (PI * denominator * denominator);
}
)";

	static const char* const IRRADIANCE_BODY = R"(
in vec2 vPosition;

out vec4 FragmentColor;

uniform samplerCube environment;
uniform float sourceLod;
uniform float integrationStep;

void main() {
	vec3 normal = normalize(FaceDirection(vPosition));
	vec3 up = abs(normal.y) < 0.999 ? vec3(0.0, 1.0, 0.0) : vec3(0.0, 0.0, 1.0);
	vec3 right = normalize(cross(up, normal));
	up = normalize(cross(normal, right));

	vec3 irradiance = vec3(0.0);
	float sampleCount = 0.0;
	for (float phi = 0.0; phi < 2.0 * PI; phi += integrationStep) {
		for (float theta = 0.0; theta < 0.5 * PI; theta += integrationStep) {
			vec3 tangentSample = vec3(sin(theta) * cos(phi), sin(theta) * sin(phi), cos(theta));
			vec3 worldSample = right * tangentSample.x + up * tangentSample.y + normal * tangentSample.z;
			irradiance += textureLod(environment, worldSample, sourceLod).rgb * cos(theta) * sin(theta);
			sampleCount += 1.0;
		}
	}

	FragmentColor = vec4(PI * irradiance / sampleCount, 1.0);
}
)";

	static const char* const PREFILTER_BODY = R"(
in vec2 vPosition;

out vec4 FragmentColor;

uniform samplerCube environment;
uniform float roughness;
uniform int sampleCount;
uniform float environmentResolution;
uniform float baseLod;

void main() {
	vec3 N = normalize(FaceDirection(vPosition));
	if (roughness == 0.0) {
		FragmentColor = vec4(textureLod(environment, N, baseLod).rgb, 1.0);
		return;
	}

	vec3 V = N;
	float alpha = roughness * roughness;
	float saTexel = 4.0 * PI / (6.0 * environmentResolution * environmentResolution);

	vec3 prefiltered = vec3(0.0);
	float totalWeight = 0.0;
	for (int i = 0; i < sampleCount; i++) {
		vec2 uniformSample = Hammersley(uint(i), uint(sampleCount));
		vec3 H = ImportanceSampleGGX(uniformSample, N, alpha);
		vec3 L = normalize(2.0 * dot(V, H) * H - V);

		float NDotL = max(dot(N, L), 0.0);
		if (NDotL > 0.0) {
			float NDotH = max(dot(N, H), 0.0);
			float HDotV = max(dot(H, V), 0.0);
			float pdf = DistributionGGX(NDotH, alpha) * NDotH / (4.0 * HDotV) + 0.0001;
			float saSample = 1.0 / (float(sampleCount) * pdf + 0.0001);
			float mipLevel = max(0.5 * log2(saSample / saTexel), baseLod);

			prefiltered += textureLod(environment, L, mipLevel).rgb * NDotL;
			totalWeight += NDotL;
		}
	}

	FragmentColor = vec4(prefiltered / max(totalWeight, 0.0001), 1.0);
}
)";

	static const char* const BRDF_BODY = R"(
in vec2 vPosition;

out vec2 FragmentColor;

uniform int sampleCount;

float GeometrySchlickGGX(float NDotX, float k) {
	return NDotX / (NDotX * (1.0 - k) + k);
}

void main() {
	vec2 uv = vPosition * 0.5 + 0.5;
	float NDotV = max(uv.x, 0.0001);
	float roughness = uv.y;
	float alpha = roughness * roughness;
	float k = alpha / 2.0;

	vec3 V = vec3(sqrt(1.0 - NDotV * NDotV), 0.0, NDotV);
	vec3 N = vec3(0.0, 0.0, 1.0);

	float scale = 0.0;
	float bias = 0.0;
	for (int i = 0; i < sampleCount; i++) {
		vec2 uniformSample = Hammersley(uint(i), uint(sampleCount));
		vec3 H = ImportanceSampleGGX(uniformSample, N, alpha);
		vec3 L = normalize(2.0 * dot(V, H) * H - V);

		float NDotL = max(L.z, 0.0);
		float NDotH = max(H.z, 0.0);
		float VDotH = max(dot(V, H), 0.0);
		if (NDotL > 0.0) {
			float G = GeometrySchlickGGX(NDotV, k) * GeometrySchlickGGX(NDotL, k);
			float visibility = G * VDotH / (NDotH * NDotV);
			float fresnel = pow(1.0 - VDotH, 5.0);
			scale += (1.0 - fresnel) * visibility;
			bias += fresnel * visibility;
		}
	}

	FragmentColor = vec2(scale, bias) / float(sampleCount);
}
)";

	static std::string CubemapFragmentSource(const char* body) {
		return std::string("#version 430 core\n") + CUBEMAP_FACE_DIRECTION_SOURCE + SAMPLING_SOURCE + body;
	}

	static void RequireCubemap(const Texture& environment) {
		if (environment.GetType() != TextureType::TEXTURE_CUBEMAP) {
			throw std::invalid_argument("IBL environment must be a cubemap");
		}
	}

	static Texture TakeTexture(shared_ptr<Texture>& texture) {
		Texture result(std::move(*texture));
		texture.reset();
		return result;
	}

	Texture GenerateIrradianceMap(Texture& environment, DWORD size) {
		RequireCubemap(environment);
		if (size == 0) {
			throw std::invalid_argument("Irradiance map size must be non-zero");
		}

		constexpr float INTEGRATION_STEP = 0.025f;
		constexpr float SOURCE_RESOLUTION = 64.0f;
		float sourceLod = std::max(0.0f, std::log2(static_cast<float>(environment.GetWidth()) / SOURCE_RESOLUTION));

		auto irradiance = make_shared<Texture>(TextureType::TEXTURE_CUBEMAP, RenderTargetFormat::RGBA_16F, size, size, 6);
		Shader shader(CUBEMAP_FACE_VERTEX_SOURCE, CubemapFragmentSource(IRRADIANCE_BODY));
		VertexContainer triangle = VertexContainer::CreateFullscreenTriangle();

		shader.Use();
		shader.SetUniform("environment", 0);
		shader.SetUniform("sourceLod", sourceLod);
		shader.SetUniform("integrationStep", INTEGRATION_STEP);
		environment.Bind(0);
		RenderCubemapFaces(irradiance, 0, shader, triangle);
		BindScreen();

		return TakeTexture(irradiance);
	}

	Texture GeneratePrefilteredMap(Texture& environment, DWORD size, DWORD mipLevels, int samples) {
		RequireCubemap(environment);
		if (size == 0) {
			throw std::invalid_argument("Prefiltered map size must be non-zero");
		}
		if (samples <= 0) {
			throw std::invalid_argument("Prefiltered map sample count must be positive");
		}

		auto prefiltered = make_shared<Texture>(TextureType::TEXTURE_CUBEMAP, RenderTargetFormat::RGBA_16F, size, size, 6, mipLevels);
		Shader shader(CUBEMAP_FACE_VERTEX_SOURCE, CubemapFragmentSource(PREFILTER_BODY));
		VertexContainer triangle = VertexContainer::CreateFullscreenTriangle();

		float environmentResolution = static_cast<float>(environment.GetWidth());
		shader.Use();
		shader.SetUniform("environment", 0);
		shader.SetUniform("sampleCount", samples);
		shader.SetUniform("environmentResolution", environmentResolution);
		environment.Bind(0);

		for (DWORD mip = 0; mip < mipLevels; ++mip) {
			float roughness = mipLevels > 1 ? static_cast<float>(mip) / static_cast<float>(mipLevels - 1) : 0.0f;
			float baseLod = std::max(0.0f, std::log2(environmentResolution / static_cast<float>(prefiltered->GetWidth(mip))));
			shader.Use();
			shader.SetUniform("roughness", roughness);
			shader.SetUniform("baseLod", baseLod);
			RenderCubemapFaces(prefiltered, mip, shader, triangle);
		}
		BindScreen();

		return TakeTexture(prefiltered);
	}

	Texture GenerateBRDFLUT(DWORD size, int samples) {
		if (size == 0) {
			throw std::invalid_argument("BRDF LUT size must be non-zero");
		}
		if (samples <= 0) {
			throw std::invalid_argument("BRDF LUT sample count must be positive");
		}

		auto lut = make_shared<Texture>(TextureType::TEXTURE_2D, RenderTargetFormat::RG_16F, size, size);
		Shader shader(CUBEMAP_FACE_VERTEX_SOURCE, std::string("#version 430 core\n") + SAMPLING_SOURCE + BRDF_BODY);
		VertexContainer triangle = VertexContainer::CreateFullscreenTriangle();

		{
			FrameBuffer frameBuffer;
			frameBuffer.SetAttachment(FBAttachment::COLOR_0, lut);
			if (!frameBuffer.IsComplete()) {
				throw std::runtime_error("BRDF LUT framebuffer is incomplete");
			}
			frameBuffer.Bind(true);
			shader.Use();
			shader.SetUniform("sampleCount", samples);
			triangle.Bind();
			triangle.Draw();
			frameBuffer.ClearAttachment(FBAttachment::COLOR_0);
		}
		BindScreen();

		return TakeTexture(lut);
	}
}
