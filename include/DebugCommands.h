#pragma once

#include "AssetRegistry.h"
#include "ECS.h"
#include "UUID.h"

#include <functional>

namespace Gyros {

	void RegisterDebugCommands(ECS& ecs, AssetRegistry& assets, std::function<bool(UUID)> isProtected = {});
}
