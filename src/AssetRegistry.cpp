#include "AssetRegistry.h"

#include <stdexcept>
#include <string>
#include <utility>

namespace Gyros {

	static void RequireFreeID(const std::unordered_map<UUID, LoadParams>& loadParams, UUID id) {
		if (id == UUID(0)) {
			throw std::invalid_argument("Assets cannot be registered under UUID 0");
		}
		if (loadParams.contains(id)) {
			throw std::invalid_argument("An asset is already registered with id " + std::to_string(id.GetValue()));
		}
	}

	UUID AssetRegistry::Add(VertexContainer&& model, const LoadParams& params, UUID id) {
		RequireFreeID(m_loadParams, id);
		m_models.emplace(id, std::move(model));
		m_loadParams.emplace(id, params);
		return id;
	}

	UUID AssetRegistry::Add(Texture&& texture, const LoadParams& params, UUID id) {
		RequireFreeID(m_loadParams, id);
		m_textures.emplace(id, std::move(texture));
		m_loadParams.emplace(id, params);
		return id;
	}

	bool AssetRegistry::HasModel(UUID id) const {
		return m_models.contains(id);
	}

	bool AssetRegistry::HasTexture(UUID id) const {
		return m_textures.contains(id);
	}

	VertexContainer& AssetRegistry::GetModel(UUID id) {
		auto model = m_models.find(id);
		if (model == m_models.end()) {
			throw std::out_of_range("No model registered with id " + std::to_string(id.GetValue()));
		}
		return model->second;
	}

	Texture& AssetRegistry::GetTexture(UUID id) {
		auto texture = m_textures.find(id);
		if (texture == m_textures.end()) {
			throw std::out_of_range("No texture registered with id " + std::to_string(id.GetValue()));
		}
		return texture->second;
	}

	const std::unordered_map<UUID, LoadParams>& AssetRegistry::GetLoadParams() const {
		return m_loadParams;
	}
}
