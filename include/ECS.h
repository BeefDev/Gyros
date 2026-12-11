#pragma once

#include "common.h"
#include "UUID.h"

#include <glm/glm.hpp>
#include <cstddef>
#include <type_traits>
#include <unordered_map>

namespace Gyros {

	static constexpr std::size_t COMPONENT_PAYLOAD_SIZE = 64;

	struct Component {
		alignas(16) BYTE payload[COMPONENT_PAYLOAD_SIZE];
	};

	enum ComponentType : DWORD {
		TRANSFORM_COMPONENT = 1,
		POINT_LIGHT_COMPONENT,
		SPOT_LIGHT_COMPONENT,
		MODEL_COMPONENT,
		MATERIAL_COMPONENT,
		ENVIRONMENT_COMPONENT,
		LENS_COMPONENT,
	};

	struct TransformComponent {
		glm::vec3 pos;
		glm::mat3 orientation;
		glm::vec3 scale;
	};

	struct PointLightComponent {
		glm::vec3 radiance;
		float maxDist;
	};

	struct SpotLightComponent {
		glm::vec3 radiance;
		float innerTheta;
		float theta;
		float maxDist;
	};

	struct ModelComponent {
		UUID modelID;
		bool castsShadow = true;
	};

	struct MaterialComponent {
		UUID colorTexture = UUID(0);
		UUID metallicTexture = UUID(0);
		UUID roughnessTexture = UUID(0);
		UUID emissionTexture = UUID(0);
		glm::vec3 color = glm::vec3(1.0f);
		float metallic = 0.0f;
		float roughness = 0.5f;
		glm::vec3 emission = glm::vec3(0.0f);
	};

	struct EnvironmentComponent {
		UUID skybox = UUID(0);
		UUID irradiance = UUID(0);
		UUID prefiltered = UUID(0);
		glm::vec3 sunDirection = glm::normalize(glm::vec3(-0.4f, -1.0f, -0.6f));
		glm::vec3 sunColor = glm::vec3(3.0f, 2.85f, 2.6f);
	};

	struct LensComponent {
		glm::mat4 projection;
	};

	static_assert(sizeof(TransformComponent) <= COMPONENT_PAYLOAD_SIZE && std::is_trivially_copyable_v<TransformComponent>);
	static_assert(sizeof(PointLightComponent) <= COMPONENT_PAYLOAD_SIZE && std::is_trivially_copyable_v<PointLightComponent>);
	static_assert(sizeof(SpotLightComponent) <= COMPONENT_PAYLOAD_SIZE && std::is_trivially_copyable_v<SpotLightComponent>);
	static_assert(sizeof(ModelComponent) <= COMPONENT_PAYLOAD_SIZE && std::is_trivially_copyable_v<ModelComponent>);
	static_assert(sizeof(MaterialComponent) <= COMPONENT_PAYLOAD_SIZE && std::is_trivially_copyable_v<MaterialComponent>);
	static_assert(sizeof(EnvironmentComponent) <= COMPONENT_PAYLOAD_SIZE && std::is_trivially_copyable_v<EnvironmentComponent>);
	static_assert(sizeof(LensComponent) <= COMPONENT_PAYLOAD_SIZE && std::is_trivially_copyable_v<LensComponent>);

	using ComponentPool = std::unordered_map<UUID, Component>;

	class ECS {
	private:
		std::unordered_map<DWORD, ComponentPool> m_pools;

	public:
		bool HasComponent(UUID entity, DWORD componentType) const;
		BYTE* GetComponent(UUID entity, DWORD componentType);
		void AddComponent(UUID entity, DWORD componentType, const BYTE (&payload)[COMPONENT_PAYLOAD_SIZE]);
		void AddComponent(UUID entity, DWORD componentType, const void* data, std::size_t size);
		void RemoveComponent(UUID entity, DWORD componentType);
		void DestroyEntity(UUID entity);
		ComponentPool& GetComponents(DWORD componentType);
		const std::unordered_map<DWORD, ComponentPool>& GetPools() const;
	};
}
