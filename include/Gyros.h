#pragma once

#include "common.h"
#include "Event.h"
#include "UUID.h"

#include <glm/glm.hpp>
#include <filesystem>
#include <string>

namespace Gyros {

	class AssetRegistry;
	class ECS;

	enum class BlendMode {
		NONE, ADDITIVE, ALPHA
	};

	void Init(unsigned int width, unsigned int height, const std::string& title);
	void Exit();

	glm::ivec2 GetFramebufferSize();

	EventDispatcher& GetEventDispatcher();
	void SetCursorCaptured(bool captured);
	float GetFrameTime();

	bool ShouldClose();
	void StartFrame();
	void EndFrame();

	void BindScreen(bool depthTest = true, bool stencilTest = false, bool srgb = false, BlendMode blend = BlendMode::NONE);

	void SaveScene(const std::filesystem::path& file, const ECS& ecs, const AssetRegistry& assets, UUID activeCamera);
	UUID LoadScene(const std::filesystem::path& file, ECS& ecs, AssetRegistry& assets);

	enum WindowEventType : DWORD {
		WINDOW_RESIZE_EVENT = 1,
		KEY_USE_EVENT,
		MOUSE_BUTTON_USE_EVENT,
		MOUSE_MOVE_EVENT,
		MOUSE_SCROLL_EVENT,
		CHAR_EVENT,
	};

	struct WindowResizePayload {
		int width, height;
	};

	struct KeyUsePayload {
		int keyCode, action, mods;
	};

	struct CharPayload {
		unsigned int codepoint;
	};

	struct MouseButtonUsePayload {
		int button, action;
	};

	struct MouseMovePayload {
		float x, y;
	};

	struct MouseScrollPayload {
		float scrollX, scrollY;
	};
}
