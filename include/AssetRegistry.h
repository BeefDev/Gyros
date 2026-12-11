#pragma once

#include "common.h"
#include "Mesh.h"
#include "Texture.h"
#include "UUID.h"

#include <filesystem>
#include <unordered_map>

namespace Gyros {

	enum class AssetSource : DWORD {
		MESH_FILE, TEXTURE_FILE, SPHERE,
		ENVIRONMENT_SKYBOX, ENVIRONMENT_IRRADIANCE, ENVIRONMENT_PREFILTERED
	};

	struct LoadParams {
		AssetSource source;
		std::filesystem::path path;
		bool srgb = true;
		bool generateMipmaps = true;
		DWORD segments = 64;
		DWORD rings = 32;
	};

	class AssetRegistry {
	private:
		std::unordered_map<UUID, VertexContainer> m_models;
		std::unordered_map<UUID, Texture> m_textures;
		std::unordered_map<UUID, LoadParams> m_loadParams;

	public:
		UUID Add(VertexContainer&& model, const LoadParams& params, UUID id = UUID());
		UUID Add(Texture&& texture, const LoadParams& params, UUID id = UUID());
		bool HasModel(UUID id) const;
		bool HasTexture(UUID id) const;
		VertexContainer& GetModel(UUID id);
		Texture& GetTexture(UUID id);
		const std::unordered_map<UUID, LoadParams>& GetLoadParams() const;
	};
}
