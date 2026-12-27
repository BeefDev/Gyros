#pragma once

#include "common.h"
#include "Mesh.h"
#include "Texture.h"
#include "UUID.h"

#include <filesystem>
#include <unordered_map>

namespace Gyros {

	enum class AssetSource : DWORD {
		MESH_FILE, TEXTURE_FILE,
		ENVIRONMENT_SKYBOX, ENVIRONMENT_IRRADIANCE, ENVIRONMENT_PREFILTERED
	};

	struct LoadParams {
		AssetSource source;
		std::filesystem::path path;
		bool srgb = true;
		bool generateMipmaps = true;
	};

	struct EnvironmentTextures {
		UUID skybox;
		UUID irradiance;
		UUID prefiltered;
	};

	class AssetRegistry {
	private:
		std::unordered_map<UUID, VertexContainer> m_models;
		std::unordered_map<UUID, Texture> m_textures;
		std::unordered_map<UUID, LoadParams> m_loadParams;

		UUID Add(VertexContainer&& model, const LoadParams& params, UUID id = UUID());
		UUID Add(Texture&& texture, const LoadParams& params, UUID id = UUID());

	public:
		UUID LoadMesh(const std::filesystem::path& path, UUID id = UUID());
		UUID LoadTexture(const std::filesystem::path& path, bool srgb = true, bool generateMipmaps = true, UUID id = UUID());
		EnvironmentTextures LoadEnvironment(const std::filesystem::path& path, bool recompute = false, bool cache = true, EnvironmentTextures ids = {});

		bool HasModel(UUID id) const {
			return m_models.contains(id);
		}

		bool HasTexture(UUID id) const {
			return m_textures.contains(id);
		}

		VertexContainer& GetModel(UUID id) {
			return m_models.at(id);
		}

		Texture& GetTexture(UUID id) {
			return m_textures.at(id);
		}

		const std::unordered_map<UUID, LoadParams>& GetLoadParams() const {
			return m_loadParams;
		}
	};
}
