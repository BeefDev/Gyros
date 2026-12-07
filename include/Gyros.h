#pragma once

#include "Camera.h"
#include "Event.h"

#include <glm/glm.hpp>
#include <string>

namespace Gyros {

	// Creates the window and OpenGL context, then starts reading console input.
	void Init(unsigned int width, unsigned int height, const std::string& title);
	void Exit();

	EventDispatcher& GetEventDispatcher();
	FreeCamera& GetCamera();

	bool ShouldClose();
	void StartFrame();
	void EndFrame();

	enum WindowEventType : DWORD {
		WINDOW_RESIZE_EVENT = 1,
		KEY_USE_EVENT,
		MOUSE_BUTTON_USE_EVENT,
		MOUSE_MOVE_EVENT,
		MOUSE_SCROLL_EVENT,
	};

	struct WindowResizePaylod {
		int width, height;
	};

	struct KeyUsePaylod {
		int keyCode, action;
	};

	struct MouseButtonUsePaylod {
		int button, action;
	};

	struct MouseMovePaylod {
		float x, y;
	};

	struct MouseScrollPaylod {
		float scrollX, scrollY;
	};
}
