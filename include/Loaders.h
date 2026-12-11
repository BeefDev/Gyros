#pragma once

#include "AssetRegistry.h"
#include "common.h"
#include "UUID.h"

#include <filesystem>

namespace Gyros {

	struct EnvironmentTextures {
		UUID skybox;
		UUID irradiance;
		UUID prefiltered;
	};

	UUID LoadMesh(AssetRegistry& assets, const std::filesystem::path& path, UUID id = UUID());
	UUID LoadTexture(AssetRegistry& assets, const std::filesystem::path& path, bool srgb = true, bool generateMipmaps = true, UUID id = UUID());
	UUID CreateSphere(AssetRegistry& assets, DWORD segments = 64, DWORD rings = 32, UUID id = UUID());
	EnvironmentTextures LoadEnvironment(AssetRegistry& assets, const std::filesystem::path& path, bool recompute = false, bool cache = true, EnvironmentTextures ids = {});
}
