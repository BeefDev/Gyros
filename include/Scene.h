#pragma once

#include "AssetRegistry.h"
#include "ECS.h"
#include "UUID.h"

#include <filesystem>

namespace Gyros {

	void SaveScene(const std::filesystem::path& file, const ECS& ecs, const AssetRegistry& assets, UUID activeCamera, const std::filesystem::path& resourceRoot);
	UUID LoadScene(const std::filesystem::path& file, ECS& ecs, AssetRegistry& assets, const std::filesystem::path& resourceRoot);
}
