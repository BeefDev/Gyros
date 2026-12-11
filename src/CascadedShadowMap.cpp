#include "CascadedShadowMap.h"

#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <span>
#include <stdexcept>

namespace Gyros {

	static constexpr float CASCADE_BLEND = 0.1f;

	CascadedShadowMap::CascadedShadowMap(const std::filesystem::path& shaderPath, DWORD resolution, float shadowDistance, float splitLambda)
		: m_depth(make_shared<Texture>(TextureType::TEXTURE_2D_ARRAY, RenderTargetFormat::DEPTH_32F, resolution, resolution, CASCADE_COUNT)),
		m_shader(Shader::LoadShader(shaderPath)),
		m_lightSpaceMatrices{},
		m_splitDepths{},
		m_texelSizes{},
		shadowDistance(shadowDistance),
		splitLambda(splitLambda) {
		if (resolution == 0) {
			throw std::invalid_argument("CascadedShadowMap resolution must be positive");
		}

		const float border[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
		m_depth->SetParameter(GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		m_depth->SetParameter(GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		m_depth->SetParameter(GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
		m_depth->SetParameter(GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
		m_depth->SetParameter(GL_TEXTURE_BORDER_COLOR, border);
		m_depth->SetParameter(GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
		m_depth->SetParameter(GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);

		m_frameBuffer.SetAttachment(FBAttachment::DEPTH, m_depth, 0, Texture::ALL_LAYERS);
		if (!m_frameBuffer.IsComplete()) {
			throw std::runtime_error("Cascaded shadow map framebuffer is incomplete");
		}
	}

	void CascadedShadowMap::Update(const glm::vec3& cameraPosition, const glm::mat3& cameraOrientation, const glm::mat4& cameraProjection, const glm::vec3& lightDirection) {
		float cameraNear = cameraProjection[3][2] / (cameraProjection[2][2] - 1.0f);
		float cameraFar = cameraProjection[3][2] / (cameraProjection[2][2] + 1.0f);
		float nearPlane = cameraNear;
		float farPlane = std::max(std::min(shadowDistance, cameraFar), nearPlane * 2.0f);

		for (DWORD i = 0; i < CASCADE_COUNT; ++i) {
			float p = static_cast<float>(i + 1) / static_cast<float>(CASCADE_COUNT);
			float logarithmic = nearPlane * std::pow(farPlane / nearPlane, p);
			float uniform = nearPlane + (farPlane - nearPlane) * p;
			m_splitDepths[i] = uniform + (logarithmic - uniform) * splitLambda;
		}

		float tanY = 1.0f / cameraProjection[1][1];
		float tanX = 1.0f / cameraProjection[0][0];
		float k = tanX * tanX + tanY * tanY;
		glm::vec3 forward = -cameraOrientation[2];

		glm::vec3 light = glm::normalize(lightDirection);
		glm::vec3 up = std::abs(light.y) > 0.99f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
		glm::mat4 lightView = glm::lookAt(glm::vec3(0.0f), light, up);
		float resolution = static_cast<float>(m_depth->GetWidth());

		for (DWORD i = 0; i < CASCADE_COUNT; ++i) {
			float sliceFar = m_splitDepths[i];
			float sliceNear = nearPlane;
			if (i > 0) {
				float previousStart = i > 1 ? m_splitDepths[i - 2] : nearPlane;
				sliceNear = m_splitDepths[i - 1] - (m_splitDepths[i - 1] - previousStart) * CASCADE_BLEND;
			}

			float centerDistance = (sliceFar + sliceNear) * (1.0f + k) * 0.5f;
			float radius;
			if (centerDistance >= sliceFar) {
				centerDistance = sliceFar;
				radius = sliceFar * std::sqrt(k);
			} else {
				float toFar = sliceFar - centerDistance;
				radius = std::sqrt(toFar * toFar + sliceFar * sliceFar * k);
			}
			radius = std::ceil(radius * 16.0f) / 16.0f;

			glm::vec3 center = cameraPosition + forward * centerDistance;
			glm::vec3 lightCenter = glm::vec3(lightView * glm::vec4(center, 1.0f));

			float texelSize = 2.0f * radius / resolution;
			lightCenter.x = std::floor(lightCenter.x / texelSize) * texelSize;
			lightCenter.y = std::floor(lightCenter.y / texelSize) * texelSize;

			glm::mat4 projection = glm::ortho(lightCenter.x - radius, lightCenter.x + radius, lightCenter.y - radius, lightCenter.y + radius,
				-lightCenter.z - radius, -lightCenter.z + radius);

			m_lightSpaceMatrices[i] = projection * lightView;
			m_texelSizes[i] = texelSize;
		}
	}

	void CascadedShadowMap::Begin() {
		m_frameBuffer.Bind(true);
		glDepthMask(GL_TRUE);
		glClear(GL_DEPTH_BUFFER_BIT);
		glEnable(GL_DEPTH_CLAMP);
		glEnable(GL_POLYGON_OFFSET_FILL);
		glPolygonOffset(slopeBias, constantBias);

		m_shader.Use();
		m_shader.SetUniform("lightSpaceMatrices", std::span<const glm::mat4>(m_lightSpaceMatrices));
	}

	void CascadedShadowMap::SetModel(const glm::mat4& model) {
		m_shader.SetUniform("model", model);
	}

	void CascadedShadowMap::End() {
		glDisable(GL_POLYGON_OFFSET_FILL);
		glDisable(GL_DEPTH_CLAMP);
	}

	void CascadedShadowMap::Bind(Shader& receiver, DWORD slot) {
		receiver.SetUniform("lightSpaceMatrices", std::span<const glm::mat4>(m_lightSpaceMatrices));
		receiver.SetUniform("cascadeSplits", std::span<const float>(m_splitDepths));
		receiver.SetUniform("cascadeTexelSizes", std::span<const float>(m_texelSizes));
		m_depth->Bind(slot);
	}
}
