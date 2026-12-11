#pragma once

#include "common.h"
#include "FrameBuffer.h"
#include "Shader.h"
#include "Texture.h"

#include <glm/glm.hpp>
#include <array>
#include <filesystem>

namespace Gyros {

	class CascadedShadowMap {
	public:
		static constexpr DWORD CASCADE_COUNT = 4;
		static constexpr float CASCADE_BLEND = 0.1f;

	private:
		shared_ptr<Texture> m_depth;
		FrameBuffer m_frameBuffer;
		Shader m_shader;
		std::array<glm::mat4, CASCADE_COUNT> m_lightSpaceMatrices;
		std::array<float, CASCADE_COUNT> m_splitDepths;
		std::array<float, CASCADE_COUNT> m_texelSizes;

	public:
		float shadowDistance;
		float splitLambda;
		float slopeBias = 1.5f;
		float constantBias = 1.0f;

		CascadedShadowMap(const std::filesystem::path& shaderPath, DWORD resolution = 2048, float shadowDistance = 60.0f, float splitLambda = 0.75f);

		void Update(const glm::vec3& cameraPosition, const glm::mat3& cameraOrientation, const glm::mat4& cameraProjection, const glm::vec3& lightDirection);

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
