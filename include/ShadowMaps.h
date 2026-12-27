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
	private:
		static constexpr DWORD CASCADE_COUNT = 4;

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
	};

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
	};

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
	};
}
