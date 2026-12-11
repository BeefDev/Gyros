#include "ECS.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>

namespace Gyros {

	NameComponent MakeNameComponent(std::string_view name) {
		NameComponent component{};
		std::size_t length = std::min(name.size(), MAX_ENTITY_NAME_LENGTH);
		std::memcpy(component.name, name.data(), length);
		return component;
	}

	ECS::ECS() {
		RegisterComponentType(TRANSFORM_COMPONENT, { "transform", {
			GYROS_FIELD(TransformComponent, pos, VEC3),
			GYROS_FIELD(TransformComponent, orientation, ROTATION),
			GYROS_FIELD(TransformComponent, scale, VEC3),
		} });
		RegisterComponentType(POINT_LIGHT_COMPONENT, { "pointlight", {
			GYROS_FIELD(PointLightComponent, radiance, VEC3),
			GYROS_FIELD(PointLightComponent, maxDist, FLOAT),
		} });
		RegisterComponentType(SPOT_LIGHT_COMPONENT, { "spotlight", {
			GYROS_FIELD(SpotLightComponent, radiance, VEC3),
			GYROS_FIELD(SpotLightComponent, innerTheta, ANGLE),
			GYROS_FIELD(SpotLightComponent, theta, ANGLE),
			GYROS_FIELD(SpotLightComponent, maxDist, FLOAT),
		} });
		RegisterComponentType(MODEL_COMPONENT, { "model", {
			GYROS_FIELD(ModelComponent, modelID, MODEL),
			GYROS_FIELD(ModelComponent, castsShadow, BOOL),
		} });
		RegisterComponentType(MATERIAL_COMPONENT, { "material", {
			GYROS_FIELD(MaterialComponent, colorTexture, TEXTURE),
			GYROS_FIELD(MaterialComponent, metallicTexture, TEXTURE),
			GYROS_FIELD(MaterialComponent, roughnessTexture, TEXTURE),
			GYROS_FIELD(MaterialComponent, emissionTexture, TEXTURE),
			GYROS_FIELD(MaterialComponent, color, VEC3),
			GYROS_FIELD(MaterialComponent, metallic, FLOAT),
			GYROS_FIELD(MaterialComponent, roughness, FLOAT),
			GYROS_FIELD(MaterialComponent, emission, VEC3),
		} });
		RegisterComponentType(ENVIRONMENT_COMPONENT, { "environment", {
			GYROS_FIELD(EnvironmentComponent, skybox, CUBEMAP),
			GYROS_FIELD(EnvironmentComponent, irradiance, CUBEMAP),
			GYROS_FIELD(EnvironmentComponent, prefiltered, CUBEMAP),
			GYROS_FIELD(EnvironmentComponent, sunDirection, DIRECTION),
			GYROS_FIELD(EnvironmentComponent, sunColor, VEC3),
		} });
		RegisterComponentType(LENS_COMPONENT, { "lens", {
			GYROS_FIELD(LensComponent, projection, MAT4),
		} });
		RegisterComponentType(NAME_COMPONENT, { "name", {
			GYROS_FIELD(NameComponent, name, NAME),
		} });
	}

	void ECS::RegisterComponentType(DWORD componentType, ComponentInfo info) {
		m_pools[componentType].info = std::move(info);
	}

	bool ECS::HasComponent(UUID entity, DWORD componentType) const {
		auto pool = m_pools.find(componentType);
		return pool != m_pools.end() && pool->second.components.contains(entity);
	}

	BYTE* ECS::GetComponent(UUID entity, DWORD componentType) {
		auto pool = m_pools.find(componentType);
		if (pool == m_pools.end()) {
			return nullptr;
		}
		auto component = pool->second.components.find(entity);
		return component == pool->second.components.end() ? nullptr : component->second.payload;
	}

	void ECS::AddComponent(UUID entity, DWORD componentType, const BYTE (&payload)[COMPONENT_PAYLOAD_SIZE]) {
		AddComponent(entity, componentType, payload, COMPONENT_PAYLOAD_SIZE);
	}

	void ECS::AddComponent(UUID entity, DWORD componentType, const void* data, std::size_t size) {
		if (size > COMPONENT_PAYLOAD_SIZE) {
			throw std::invalid_argument("Component payload is " + std::to_string(size) + " bytes; the maximum is " + std::to_string(COMPONENT_PAYLOAD_SIZE));
		}
		if (data == nullptr && size > 0) {
			throw std::invalid_argument("Component payload data is null");
		}

		Component component{};
		if (size > 0) {
			std::memcpy(component.payload, data, size);
		}
		m_pools[componentType].components[entity] = component;
	}

	void ECS::RemoveComponent(UUID entity, DWORD componentType) {
		auto pool = m_pools.find(componentType);
		if (pool != m_pools.end()) {
			pool->second.components.erase(entity);
		}
	}

	void ECS::DestroyEntity(UUID entity) {
		for (auto& [componentType, pool] : m_pools) {
			pool.components.erase(entity);
		}
	}

	ComponentPool& ECS::GetComponents(DWORD componentType) {
		return m_pools[componentType];
	}

	const std::unordered_map<DWORD, ComponentPool>& ECS::GetPools() const {
		return m_pools;
	}
}
