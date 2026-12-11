#pragma once

#include <glm/glm.hpp>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>

namespace Gyros::Console {

	void Load(const std::filesystem::path& fontPath, const std::filesystem::path& shaderPath, float pixelHeight = 20.0f);
	bool IsOpen();
	void Print(std::string_view text);

	void RegisterCommand(const std::string& name, const std::string& description, std::function<bool()> handler);
	void RegisterCommand(const std::string& name, const std::string& description, std::function<bool(float)> handler);
	void RegisterCommand(const std::string& name, const std::string& description, std::function<bool(const glm::vec3&)> handler);
	void RegisterCommand(const std::string& name, const std::string& description, const std::string& usage, std::function<bool(std::span<const std::string_view>)> handler);
	void UnregisterCommand(const std::string& name);
}
