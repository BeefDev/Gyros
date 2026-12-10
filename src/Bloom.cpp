#include "Bloom.h"
#include "Cubemap.h"

#include <glad/glad.h>
#include <algorithm>
#include <stdexcept>
#include <string>

namespace Gyros {

	static const char* const DOWNSAMPLE_SOURCE = R"(#version 430 core
in vec2 vPosition;

out vec4 FragmentColor;

uniform sampler2D source;
uniform vec2 sourceTexelSize;
uniform int karis;

vec3 Sample(vec2 uv) {
	return textureLod(source, uv, 0.0).rgb;
}

float KarisWeight(vec3 color) {
	return 1.0 / (1.0 + dot(color, vec3(0.2126, 0.7152, 0.0722)));
}

void main() {
	vec2 uv = vPosition * 0.5 + 0.5;
	float x = sourceTexelSize.x;
	float y = sourceTexelSize.y;

	vec3 a = Sample(uv + vec2(-2.0 * x, 2.0 * y));
	vec3 b = Sample(uv + vec2(0.0, 2.0 * y));
	vec3 c = Sample(uv + vec2(2.0 * x, 2.0 * y));
	vec3 d = Sample(uv + vec2(-2.0 * x, 0.0));
	vec3 e = Sample(uv);
	vec3 f = Sample(uv + vec2(2.0 * x, 0.0));
	vec3 g = Sample(uv + vec2(-2.0 * x, -2.0 * y));
	vec3 h = Sample(uv + vec2(0.0, -2.0 * y));
	vec3 i = Sample(uv + vec2(2.0 * x, -2.0 * y));
	vec3 j = Sample(uv + vec2(-x, y));
	vec3 k = Sample(uv + vec2(x, y));
	vec3 l = Sample(uv + vec2(-x, -y));
	vec3 m = Sample(uv + vec2(x, -y));

	vec3 groups[5] = vec3[5](
		(a + b + d + e) * 0.25,
		(b + c + e + f) * 0.25,
		(d + e + g + h) * 0.25,
		(e + f + h + i) * 0.25,
		(j + k + l + m) * 0.25
	);
	float groupWeights[5] = float[5](0.125, 0.125, 0.125, 0.125, 0.5);

	vec3 result = vec3(0.0);
	float totalWeight = 0.0;
	for (int n = 0; n < 5; n++) {
		float weight = groupWeights[n] * (karis != 0 ? KarisWeight(groups[n]) : 1.0);
		result += groups[n] * weight;
		totalWeight += weight;
	}

	FragmentColor = vec4(result / totalWeight, 1.0);
}
)";

	static const char* const UPSAMPLE_SOURCE = R"(#version 430 core
in vec2 vPosition;

out vec4 FragmentColor;

uniform sampler2D source;
uniform vec2 radius;

vec3 Sample(vec2 uv) {
	return textureLod(source, uv, 0.0).rgb;
}

void main() {
	vec2 uv = vPosition * 0.5 + 0.5;
	float x = radius.x;
	float y = radius.y;

	vec3 result = Sample(uv) * 4.0;
	result += (Sample(uv + vec2(0.0, y)) + Sample(uv + vec2(-x, 0.0)) + Sample(uv + vec2(x, 0.0)) + Sample(uv + vec2(0.0, -y))) * 2.0;
	result += Sample(uv + vec2(-x, y)) + Sample(uv + vec2(x, y)) + Sample(uv + vec2(-x, -y)) + Sample(uv + vec2(x, -y));

	FragmentColor = vec4(result / 16.0, 1.0);
}
)";

	Bloom::Bloom(DWORD width, DWORD height, DWORD levelCount)
		: m_downsample(CUBEMAP_FACE_VERTEX_SOURCE, DOWNSAMPLE_SOURCE),
		m_upsample(CUBEMAP_FACE_VERTEX_SOURCE, UPSAMPLE_SOURCE),
		m_triangle(VertexContainer::CreateFullscreenTriangle()),
		m_requestedLevels(levelCount) {
		if (levelCount == 0) {
			throw std::invalid_argument("Bloom needs at least one level");
		}
		Resize(width, height);
	}

	void Bloom::Resize(DWORD width, DWORD height) {
		if (width == 0 || height == 0) {
			throw std::invalid_argument("Bloom dimensions must be non-zero");
		}
		if (!m_levels.empty() && width == m_width && height == m_height) {
			return;
		}

		DWORD levelWidth = std::max<DWORD>(1, width / 2);
		DWORD levelHeight = std::max<DWORD>(1, height / 2);
		DWORD count = std::min(m_requestedLevels, Texture::MaxMipLevels(levelWidth, levelHeight));

		m_frameBuffer.ClearAttachment(FBAttachment::COLOR_0);
		m_levels.clear();
		for (DWORD level = 0; level < count; ++level) {
			m_levels.push_back(make_shared<Texture>(TextureType::TEXTURE_2D, RenderTargetFormat::RGBA_16F, levelWidth, levelHeight));
			levelWidth = std::max<DWORD>(1, levelWidth / 2);
			levelHeight = std::max<DWORD>(1, levelHeight / 2);
		}
		m_width = width;
		m_height = height;
	}

	Texture& Bloom::Apply(Texture& hdrScene) {
		if (hdrScene.GetType() != TextureType::TEXTURE_2D) {
			throw std::invalid_argument("Bloom input must be a 2D texture");
		}

		m_triangle.Bind();

		m_downsample.Use();
		m_downsample.SetUniform("source", 0);
		for (size_t target = 0; target < m_levels.size(); ++target) {
			Texture& source = target == 0 ? hdrScene : *m_levels[target - 1];
			m_frameBuffer.SetAttachment(FBAttachment::COLOR_0, m_levels[target]);
			m_frameBuffer.Bind(true);
			source.Bind(0);
			m_downsample.SetUniform("sourceTexelSize", glm::vec2(1.0f / source.GetWidth(), 1.0f / source.GetHeight()));
			m_downsample.SetUniform("karis", target == 0 ? 1 : 0);
			m_triangle.Draw();
		}

		float aspect = static_cast<float>(m_levels[0]->GetWidth()) / static_cast<float>(m_levels[0]->GetHeight());
		m_upsample.Use();
		m_upsample.SetUniform("source", 0);
		m_upsample.SetUniform("radius", glm::vec2(filterRadius, filterRadius * aspect));
		for (size_t target = m_levels.size() - 1; target-- > 0;) {
			m_frameBuffer.SetAttachment(FBAttachment::COLOR_0, m_levels[target]);
			m_frameBuffer.Bind(true, BlendMode::ADDITIVE);
			m_levels[target + 1]->Bind(0);
			m_triangle.Draw();
		}

		return *m_levels[0];
	}
}
