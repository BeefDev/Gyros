#include "Scene.h"
#include "Loaders.h"

#include <cstring>
#include <exception>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Gyros {

	static constexpr char SCENE_MAGIC[4] = { 'G', 'Y', 'S', 'C' };
	static constexpr DWORD SCENE_VERSION = 1;
	static constexpr DWORD MAX_PATH_BYTES = 32768;

	struct SavedAsset {
		UUID id;
		LoadParams params;
	};

	struct SavedComponent {
		UUID entity;
		std::vector<BYTE> payload;
	};

	struct SavedPool {
		DWORD componentType;
		DWORD payloadSize;
		std::vector<SavedComponent> components;
	};

	struct EnvironmentGroup {
		std::filesystem::path path;
		std::optional<UUID> skybox;
		std::optional<UUID> irradiance;
		std::optional<UUID> prefiltered;
	};

	template <typename T>
	static void Write(std::ofstream& out, const T& value) {
		out.write(reinterpret_cast<const char*>(&value), sizeof(T));
	}

	template <typename T>
	static T Read(std::ifstream& in) {
		T value{};
		in.read(reinterpret_cast<char*>(&value), sizeof(T));
		if (!in) {
			throw std::runtime_error("Scene file is truncated");
		}
		return value;
	}

	static std::filesystem::path ToStoredPath(const std::filesystem::path& path, const std::filesystem::path& resourceRoot) {
		if (path.empty()) {
			return path;
		}
		std::filesystem::path relative = path.lexically_normal().lexically_relative(resourceRoot.lexically_normal());
		if (relative.empty()) {
			throw std::runtime_error("Asset path " + path.string() + " cannot be stored relative to " + resourceRoot.string());
		}
		return relative;
	}

	static std::filesystem::path FromStoredPath(const std::filesystem::path& path, const std::filesystem::path& resourceRoot) {
		if (path.empty() || path.is_absolute()) {
			return path;
		}
		return (resourceRoot / path).lexically_normal();
	}

	void SaveScene(const std::filesystem::path& file, const ECS& ecs, const AssetRegistry& assets, UUID activeCamera, const std::filesystem::path& resourceRoot) {
		const auto& loadParams = assets.GetLoadParams();
		std::unordered_map<UUID, std::u8string> storedPaths;
		for (const auto& [id, params] : loadParams) {
			storedPaths.emplace(id, ToStoredPath(params.path, resourceRoot).generic_u8string());
		}

		if (file.has_parent_path()) {
			std::filesystem::create_directories(file.parent_path());
		}
		std::ofstream out(file, std::ios::binary);
		if (!out) {
			throw std::runtime_error("Failed to open " + file.string() + " for writing");
		}

		out.write(SCENE_MAGIC, sizeof(SCENE_MAGIC));
		Write(out, SCENE_VERSION);
		Write(out, activeCamera.GetValue());

		Write(out, static_cast<DWORD>(loadParams.size()));
		for (const auto& [id, params] : loadParams) {
			const std::u8string& path = storedPaths.at(id);
			Write(out, id.GetValue());
			Write(out, static_cast<DWORD>(params.source));
			Write(out, static_cast<DWORD>(path.size()));
			out.write(reinterpret_cast<const char*>(path.data()), static_cast<std::streamsize>(path.size()));
			Write(out, static_cast<BYTE>(params.srgb));
			Write(out, static_cast<BYTE>(params.generateMipmaps));
			Write(out, params.segments);
			Write(out, params.rings);
		}

		const auto& pools = ecs.GetPools();
		Write(out, static_cast<DWORD>(pools.size()));
		for (const auto& [componentType, pool] : pools) {
			Write(out, componentType);
			Write(out, static_cast<DWORD>(COMPONENT_PAYLOAD_SIZE));
			Write(out, static_cast<DWORD>(pool.components.size()));
			for (const auto& [entity, component] : pool.components) {
				Write(out, entity.GetValue());
				out.write(reinterpret_cast<const char*>(component.payload), COMPONENT_PAYLOAD_SIZE);
			}
		}

		if (!out) {
			throw std::runtime_error("Failed to write " + file.string());
		}
	}

	static void WarnAssetFailure(const std::filesystem::path& path, const char* reason) {
		std::cerr << "Warning: failed to load asset " << (path.empty() ? std::string("<procedural>") : path.string()) << ": " << reason << '\n';
	}

	UUID LoadScene(const std::filesystem::path& file, ECS& ecs, AssetRegistry& assets, const std::filesystem::path& resourceRoot) {
		std::ifstream in(file, std::ios::binary);
		if (!in) {
			throw std::runtime_error("Failed to open scene " + file.string());
		}

		char magic[4] = {};
		in.read(magic, sizeof(magic));
		if (!in || std::memcmp(magic, SCENE_MAGIC, sizeof(magic)) != 0) {
			throw std::runtime_error(file.string() + " is not a Gyros scene");
		}
		DWORD version = Read<DWORD>(in);
		if (version != SCENE_VERSION) {
			throw std::runtime_error(file.string() + " has scene version " + std::to_string(version) + ", expected " + std::to_string(SCENE_VERSION));
		}
		UUID activeCamera(Read<QWORD>(in));

		std::vector<SavedAsset> savedAssets(Read<DWORD>(in));
		for (SavedAsset& asset : savedAssets) {
			asset.id = UUID(Read<QWORD>(in));
			asset.params.source = static_cast<AssetSource>(Read<DWORD>(in));
			DWORD pathBytes = Read<DWORD>(in);
			if (pathBytes > MAX_PATH_BYTES) {
				throw std::runtime_error(file.string() + " contains an asset path of " + std::to_string(pathBytes) + " bytes; the file is corrupt");
			}
			std::u8string path(pathBytes, u8'\0');
			in.read(reinterpret_cast<char*>(path.data()), static_cast<std::streamsize>(pathBytes));
			if (!in) {
				throw std::runtime_error("Scene file is truncated");
			}
			asset.params.path = FromStoredPath(std::filesystem::path(path), resourceRoot);
			asset.params.srgb = Read<BYTE>(in) != 0;
			asset.params.generateMipmaps = Read<BYTE>(in) != 0;
			asset.params.segments = Read<DWORD>(in);
			asset.params.rings = Read<DWORD>(in);
		}

		std::vector<SavedPool> savedPools(Read<DWORD>(in));
		for (SavedPool& pool : savedPools) {
			pool.componentType = Read<DWORD>(in);
			pool.payloadSize = Read<DWORD>(in);
			pool.components.resize(Read<DWORD>(in));
			for (SavedComponent& component : pool.components) {
				component.entity = UUID(Read<QWORD>(in));
				component.payload.resize(pool.payloadSize);
				in.read(reinterpret_cast<char*>(component.payload.data()), static_cast<std::streamsize>(pool.payloadSize));
				if (!in) {
					throw std::runtime_error("Scene file is truncated");
				}
			}
		}

		std::map<std::u8string, EnvironmentGroup> environments;
		for (const SavedAsset& asset : savedAssets) {
			if (assets.GetLoadParams().contains(asset.id)) {
				continue;
			}
			const LoadParams& params = asset.params;
			try {
				switch (params.source) {
					case AssetSource::MESH_FILE:
						LoadMesh(assets, params.path, asset.id);
						break;
					case AssetSource::TEXTURE_FILE:
						LoadTexture(assets, params.path, params.srgb, params.generateMipmaps, asset.id);
						break;
					case AssetSource::SPHERE:
						CreateSphere(assets, params.segments, params.rings, asset.id);
						break;
					case AssetSource::ENVIRONMENT_SKYBOX:
					case AssetSource::ENVIRONMENT_IRRADIANCE:
					case AssetSource::ENVIRONMENT_PREFILTERED: {
						EnvironmentGroup& group = environments[params.path.u8string()];
						group.path = params.path;
						if (params.source == AssetSource::ENVIRONMENT_SKYBOX) {
							group.skybox = asset.id;
						} else if (params.source == AssetSource::ENVIRONMENT_IRRADIANCE) {
							group.irradiance = asset.id;
						} else {
							group.prefiltered = asset.id;
						}
						break;
					}
					default:
						WarnAssetFailure(params.path, "unknown asset source");
						break;
				}
			} catch (const std::exception& e) {
				WarnAssetFailure(params.path, e.what());
			}
		}

		for (const auto& [key, group] : environments) {
			EnvironmentTextures ids;
			if (group.skybox) {
				ids.skybox = *group.skybox;
			}
			if (group.irradiance) {
				ids.irradiance = *group.irradiance;
			}
			if (group.prefiltered) {
				ids.prefiltered = *group.prefiltered;
			}
			try {
				LoadEnvironment(assets, group.path, false, true, ids);
			} catch (const std::exception& e) {
				WarnAssetFailure(group.path, e.what());
			}
		}

		ECS loaded;
		for (const auto& [componentType, pool] : ecs.GetPools()) {
			loaded.RegisterComponentType(componentType, pool.info);
		}
		for (const SavedPool& pool : savedPools) {
			if (pool.payloadSize != COMPONENT_PAYLOAD_SIZE) {
				std::cerr << "Warning: skipping component type " << pool.componentType << ": payload size " << pool.payloadSize
					<< " does not match " << COMPONENT_PAYLOAD_SIZE << '\n';
				continue;
			}
			for (const SavedComponent& component : pool.components) {
				loaded.AddComponent(component.entity, pool.componentType, component.payload.data(), component.payload.size());
			}
		}
		ecs = std::move(loaded);
		return activeCamera;
	}
}
