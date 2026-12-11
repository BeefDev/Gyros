#include "SpotShadowMap.h"

#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <stdexcept>

namespace Gyros {

	SpotShadowMap::SpotShadowMap(const std::filesystem::path& shaderPath, DWORD resolution, float nearPlane)
		: m_depth(make_shared<Texture>(TextureType::TEXTURE_2D, RenderTargetFormat::DEPTH_32F, resolution, resolution)),
		m_shader(Shader::LoadShader(shaderPath)),
		m_lightSpaceMatrix(1.0f),
		m_position(0.0f),
		m_direction(0.0f, 0.0f, -1.0f),
		m_range(1.0f),
		m_cosInner(1.0f),
		m_cosOuter(1.0f),
		m_texelScale(0.0f),
		nearPlane(nearPlane) {
		if (resolution == 0) {
			throw std::invalid_argument("SpotShadowMap resolution must be positive");
		}

		const float border[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
		m_depth->SetParameter(GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		m_depth->SetParameter(GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		m_depth->SetParameter(GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
		m_depth->SetParameter(GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
		m_depth->SetParameter(GL_TEXTURE_BORDER_COLOR, border);
		m_depth->SetParameter(GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
		m_depth->SetParameter(GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);

		m_frameBuffer.SetAttachment(FBAttachment::DEPTH, m_depth);
		if (!m_frameBuffer.IsComplete()) {
			throw std::runtime_error("Spot shadow map framebuffer is incomplete");
		}
	}

	void SpotShadowMap::Update(const glm::vec3& position, const glm::vec3& direction, float innerAngle, float outerAngle, float range) {
		if (range <= nearPlane) {
			throw std::invalid_argument("SpotShadowMap range must be greater than the near plane");
		}
		if (outerAngle <= 0.0f || outerAngle >= glm::radians(89.0f) || innerAngle < 0.0f || innerAngle >= outerAngle) {
			throw std::invalid_argument("SpotShadowMap angles must satisfy 0 <= inner < outer < 89 degrees");
		}
		if (glm::dot(direction, direction) <= 0.0f) {
			throw std::invalid_argument("SpotShadowMap direction must be non-zero");
		}

		m_position = position;
		m_direction = glm::normalize(direction);
		m_range = range;
		m_cosInner = std::cos(innerAngle);
		m_cosOuter = std::cos(outerAngle);
		m_texelScale = 2.0f * std::tan(outerAngle) / static_cast<float>(m_depth->GetWidth());

		glm::vec3 up = std::abs(m_direction.y) > 0.99f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
		glm::mat4 view = glm::lookAt(m_position, m_position + m_direction, up);
		glm::mat4 projection = glm::perspective(2.0f * outerAngle, 1.0f, nearPlane, range);
		m_lightSpaceMatrix = projection * view;
	}

	void SpotShadowMap::Begin() {
		m_frameBuffer.Bind(true);
		glDepthMask(GL_TRUE);
		glClear(GL_DEPTH_BUFFER_BIT);
		glEnable(GL_POLYGON_OFFSET_FILL);
		glPolygonOffset(slopeBias, constantBias);

		m_shader.Use();
		m_shader.SetUniform("lightSpaceMatrix", m_lightSpaceMatrix);
	}

	void SpotShadowMap::SetModel(const glm::mat4& model) {
		m_shader.SetUniform("model", model);
	}

	void SpotShadowMap::End() {
		glDisable(GL_POLYGON_OFFSET_FILL);
	}

	void SpotShadowMap::Bind(Shader& receiver, DWORD slot) {
		receiver.SetUniform("spotLightMatrix", m_lightSpaceMatrix);
		receiver.SetUniform("spotLightPosition", m_position);
		receiver.SetUniform("spotLightDirection", m_direction);
		receiver.SetUniform("spotLightRange", m_range);
		receiver.SetUniform("spotLightCosInner", m_cosInner);
		receiver.SetUniform("spotLightCosOuter", m_cosOuter);
		receiver.SetUniform("spotShadowTexelScale", m_texelScale);
		m_depth->Bind(slot);
	}
}
