#pragma once

#include "AssetRegistry.h"
#include "ECS.h"
#include "UUID.h"

#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>

namespace Gyros::Console {

	void Load(const std::filesystem::path& fontPath, const std::filesystem::path& shaderPath, float pixelHeight = 20.0f);
	void Print(std::string_view text);

	void RegisterCommand(const std::string& name, const std::string& description, std::function<bool()> handler);
	void RegisterCommand(const std::string& name, const std::string& description, std::function<bool(float)> handler);
	void RegisterCommand(const std::string& name, const std::string& description, const std::string& usage, std::function<bool(std::span<const std::string_view>)> handler);
	void RegisterDebugCommands(ECS& ecs, AssetRegistry& assets, std::function<bool(UUID)> isProtected = {});
}
