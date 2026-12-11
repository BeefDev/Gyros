#pragma once

#include <glm/glm.hpp>
#include <functional>
#include <string>

namespace Gyros::Console {

	void RegisterCommand(const std::string& name, const std::string& description, std::function<bool()> handler);
	void RegisterCommand(const std::string& name, const std::string& description, std::function<bool(float)> handler);
	void RegisterCommand(const std::string& name, const std::string& description, std::function<bool(const glm::vec3&)> handler);
	void UnregisterCommand(const std::string& name);
}
