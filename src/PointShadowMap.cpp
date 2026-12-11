#include "PointShadowMap.h"

#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>
#include <span>
#include <stdexcept>

namespace Gyros {

	PointShadowMap::PointShadowMap(const std::filesystem::path& shaderPath, DWORD resolution, float nearPlane)
		: m_depth(make_shared<Texture>(TextureType::TEXTURE_CUBEMAP, RenderTargetFormat::DEPTH_32F, resolution, resolution, 6)),
		m_shader(Shader::LoadShader(shaderPath)),
		m_faceMatrices{},
		m_position(0.0f),
		m_farPlane(1.0f),
		nearPlane(nearPlane) {
		if (resolution == 0) {
			throw std::invalid_argument("PointShadowMap resolution must be positive");
		}

		m_depth->SetParameter(GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		m_depth->SetParameter(GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		m_depth->SetParameter(GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		m_depth->SetParameter(GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		m_depth->SetParameter(GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
		m_depth->SetParameter(GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
		m_depth->SetParameter(GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);

		m_frameBuffer.SetAttachment(FBAttachment::DEPTH, m_depth, 0, Texture::ALL_LAYERS);
		if (!m_frameBuffer.IsComplete()) {
			throw std::runtime_error("Point shadow map framebuffer is incomplete");
		}
	}

	void PointShadowMap::Update(const glm::vec3& lightPosition, float range) {
		if (range <= nearPlane) {
			throw std::invalid_argument("PointShadowMap range must be greater than the near plane");
		}
		m_position = lightPosition;
		m_farPlane = range;

		static const std::array<glm::vec3, 6> directions = {
			glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(-1.0f, 0.0f, 0.0f),
			glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f),
			glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(0.0f, 0.0f, -1.0f)
		};
		static const std::array<glm::vec3, 6> ups = {
			glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f),
			glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(0.0f, 0.0f, -1.0f),
			glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f)
		};

		glm::mat4 projection = glm::perspective(glm::radians(90.0f), 1.0f, nearPlane, range);
		for (size_t face = 0; face < 6; ++face) {
			m_faceMatrices[face] = projection * glm::lookAt(lightPosition, lightPosition + directions[face], ups[face]);
		}
	}

	void PointShadowMap::Begin() {
		m_frameBuffer.Bind(true);
		glDepthMask(GL_TRUE);
		glClear(GL_DEPTH_BUFFER_BIT);

		m_shader.Use();
		m_shader.SetUniform("lightSpaceMatrices", std::span<const glm::mat4>(m_faceMatrices));
		m_shader.SetUniform("lightPosition", m_position);
		m_shader.SetUniform("farPlane", m_farPlane);
	}

	void PointShadowMap::SetModel(const glm::mat4& model) {
		m_shader.SetUniform("model", model);
	}

	void PointShadowMap::Bind(Shader& receiver, DWORD slot) {
		receiver.SetUniform("pointLightPosition", m_position);
		receiver.SetUniform("pointLightRange", m_farPlane);
		m_depth->Bind(slot);
	}
}
