#pragma once

#include "common.h"
#include "FrameBuffer.h"
#include "Shader.h"
#include "Texture.h"

#include <glm/glm.hpp>
#include <filesystem>

namespace Gyros {

	class SpotShadowMap {
	private:
		shared_ptr<Texture> m_depth;
		FrameBuffer m_frameBuffer;
		Shader m_shader;
		glm::mat4 m_lightSpaceMatrix;
		glm::vec3 m_position;
		glm::vec3 m_direction;
		float m_range;
		float m_cosInner;
		float m_cosOuter;
		float m_texelScale;

	public:
		float nearPlane;
		float slopeBias = 1.5f;
		float constantBias = 1.0f;

		SpotShadowMap(const std::filesystem::path& shaderPath, DWORD resolution = 1024, float nearPlane = 0.1f);

		void Update(const glm::vec3& position, const glm::vec3& direction, float innerAngle, float outerAngle, float range);

		void Begin();
		void SetModel(const glm::mat4& model);
		void End();

		void Bind(Shader& receiver, DWORD slot);

		Texture& GetTexture() {
			return *m_depth;
		}

		DWORD GetResolution() const {
			return m_depth->GetWidth();
		}
	};
}
