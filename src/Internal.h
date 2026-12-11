#pragma once

#include "Event.h"
#include "RenderState.h"
#include "Texture.h"

#include <glm/glm.hpp>
#include <filesystem>
#include <optional>
#include <string_view>

namespace Gyros {

	bool HasContext();
	void ApplyBlendMode(BlendMode mode);
	void ResetBoundVAO();
	void ResetBoundProgram();
	Texture LoadTextureFile(const std::filesystem::path& path, bool srgb, bool generateMipmaps);

	namespace Console {
		bool HandleEvent(Event& event);
		void Render();
		void Stop();
		bool QuitRequested();
		std::optional<float> ParseFloat(std::string_view text);
		std::optional<glm::vec3> ParseVec3(std::string_view text);
	}
}
