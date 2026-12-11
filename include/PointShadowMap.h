#pragma once

#include "common.h"
#include "FrameBuffer.h"
#include "Shader.h"
#include "Texture.h"

#include <glm/glm.hpp>
#include <array>
#include <filesystem>

namespace Gyros {

	class PointShadowMap {
	private:
		shared_ptr<Texture> m_depth;
		FrameBuffer m_frameBuffer;
		Shader m_shader;
		std::array<glm::mat4, 6> m_faceMatrices;
		glm::vec3 m_position;
		float m_farPlane;

	public:
		float nearPlane;

		PointShadowMap(const std::filesystem::path& shaderPath, DWORD resolution = 1024, float nearPlane = 0.05f);

		void Update(const glm::vec3& lightPosition, float range);

		void Begin();
		void SetModel(const glm::mat4& model);

		void Bind(Shader& receiver, DWORD slot);

		Texture& GetTexture() {
			return *m_depth;
		}

		DWORD GetResolution() const {
			return m_depth->GetWidth();
		}
	};
}
