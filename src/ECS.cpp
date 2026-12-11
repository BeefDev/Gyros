#include "ECS.h"

#include <cstring>
#include <stdexcept>
#include <string>

namespace Gyros {

	bool ECS::HasComponent(UUID entity, DWORD componentType) const {
		auto pool = m_pools.find(componentType);
		return pool != m_pools.end() && pool->second.contains(entity);
	}

	BYTE* ECS::GetComponent(UUID entity, DWORD componentType) {
		auto pool = m_pools.find(componentType);
		if (pool == m_pools.end()) {
			return nullptr;
		}
		auto component = pool->second.find(entity);
		return component == pool->second.end() ? nullptr : component->second.payload;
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
		m_pools[componentType][entity] = component;
	}

	void ECS::RemoveComponent(UUID entity, DWORD componentType) {
		auto pool = m_pools.find(componentType);
		if (pool != m_pools.end()) {
			pool->second.erase(entity);
		}
	}

	void ECS::DestroyEntity(UUID entity) {
		for (auto& [componentType, pool] : m_pools) {
			pool.erase(entity);
		}
	}

	ComponentPool& ECS::GetComponents(DWORD componentType) {
		return m_pools[componentType];
	}

	const std::unordered_map<DWORD, ComponentPool>& ECS::GetPools() const {
		return m_pools;
	}
}
