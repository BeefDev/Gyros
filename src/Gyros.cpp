#include "Gyros.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <exception>
#include <iostream>
#include <stdexcept>

namespace Gyros {

	namespace Console {
		void Start();
		void Stop();
		void Poll();
		bool QuitRequested();
	}

	void ResetBoundVAO();
	void ResetBoundProgram();

	static GLFWwindow* s_handle = nullptr;
	static EventDispatcher s_dispatcher;
	static int s_screenWidth = 0;
	static int s_screenHeight = 0;

	template <typename Payload>
	static void Dispatch(DWORD type, const Payload& payload) {
		static_assert(sizeof(Payload) <= sizeof(Event::payload), "Payload does not fit in Event::payload");

		Event event{};
		event.type = type;
		std::memcpy(event.payload, &payload, sizeof(Payload));
		try {
			s_dispatcher.HandleEvent(event);
		} catch (const std::exception& e) {
			std::fprintf(stderr, "Event handler threw (event type %u): %s\n", static_cast<unsigned int>(type), e.what());
		} catch (...) {
			std::fprintf(stderr, "Event handler threw an unknown exception (event type %u)\n", static_cast<unsigned int>(type));
		}
	}

	static void ErrorCallback(int code, const char* description) {
		std::fprintf(stderr, "GLFW error %d: %s\n", code, description);
	}

	static void FramebufferSizeCallback(GLFWwindow*, int width, int height) {
		s_screenWidth = width;
		s_screenHeight = height;
		Dispatch(WINDOW_RESIZE_EVENT, WindowResizePayload{ width, height });
	}

	static void KeyCallback(GLFWwindow*, int key, int, int action, int) {
		Dispatch(KEY_USE_EVENT, KeyUsePayload{ key, action });
	}

	static void MouseButtonCallback(GLFWwindow*, int button, int action, int) {
		Dispatch(MOUSE_BUTTON_USE_EVENT, MouseButtonUsePayload{ button, action });
	}

	static void CursorPosCallback(GLFWwindow*, double x, double y) {
		Dispatch(MOUSE_MOVE_EVENT, MouseMovePayload{ static_cast<float>(x), static_cast<float>(y) });
	}

	static void ScrollCallback(GLFWwindow*, double xOffset, double yOffset) {
		Dispatch(MOUSE_SCROLL_EVENT, MouseScrollPayload{ static_cast<float>(xOffset), static_cast<float>(yOffset) });
	}

	static void CreateMainWindow(unsigned int width, unsigned int height, const std::string& title) {
		if (s_handle)
			throw std::logic_error("Gyros::Init called while a window already exists");
		if (width == 0 || height == 0)
			throw std::invalid_argument("Gyros::Init: width and height must be non-zero");

		glfwSetErrorCallback(ErrorCallback);
		if (!glfwInit())
			throw std::runtime_error("Failed to initialize GLFW");

		glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
		glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
		glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifndef NDEBUG
		glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
#endif

		s_handle = glfwCreateWindow(static_cast<int>(width), static_cast<int>(height), title.c_str(), nullptr, nullptr);
		if (!s_handle) {
			glfwTerminate();
			throw std::runtime_error("Failed to create GLFW window (OpenGL 4.3 core not supported?)");
		}

		glfwMakeContextCurrent(s_handle);

		if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress))) {
			glfwDestroyWindow(s_handle);
			s_handle = nullptr;
			glfwTerminate();
			throw std::runtime_error("Failed to load OpenGL functions");
		}

		glfwSwapInterval(1);
		glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
		glfwGetFramebufferSize(s_handle, &s_screenWidth, &s_screenHeight);

		glfwSetFramebufferSizeCallback(s_handle, FramebufferSizeCallback);
		glfwSetKeyCallback(s_handle, KeyCallback);
		glfwSetMouseButtonCallback(s_handle, MouseButtonCallback);
		glfwSetCursorPosCallback(s_handle, CursorPosCallback);
		glfwSetScrollCallback(s_handle, ScrollCallback);
	}

	static void DestroyMainWindow() {
		if (!s_handle)
			return;

		glfwMakeContextCurrent(nullptr);
		glfwDestroyWindow(s_handle);
		s_handle = nullptr;
		s_screenWidth = 0;
		s_screenHeight = 0;
		glfwTerminate();
	}

	static FreeCamera s_camera;

	constexpr float CAMERA_MOVE_SPEED = 5.0f;
	constexpr float CAMERA_LOOK_SENSITIVITY = 0.002f;
	constexpr float CAMERA_MAX_PITCH = glm::radians(89.0f);

	static float s_cameraYaw = 0.0f;
	static float s_cameraPitch = 0.0f;
	static bool s_lookButtons[2] = {};
	static bool s_cameraFirstMouseMove = true;
	static glm::vec2 s_lastCursor(0.0f);

	enum MoveKey { MOVE_FORWARD, MOVE_LEFT, MOVE_BACK, MOVE_RIGHT, MOVE_UP, MOVE_DOWN, MOVE_KEY_COUNT };
	static bool s_moveKeys[MOVE_KEY_COUNT] = {};

	static bool IsCameraLooking() {
		return s_lookButtons[0] || s_lookButtons[1];
	}
	static double s_lastFrameTime = 0.0;
	constexpr double MAX_FRAME_TIME = 0.1;

	template <typename Payload>
	static Payload ReadPayload(const Event& event) {
		Payload payload;
		std::memcpy(&payload, event.payload, sizeof(Payload));
		return payload;
	}

	static void UpdateCameraOrientation() {
		glm::mat4 rotation = glm::rotate(glm::mat4(1.0f), s_cameraYaw, glm::vec3(0.0f, 1.0f, 0.0f));
		rotation = glm::rotate(rotation, s_cameraPitch, glm::vec3(1.0f, 0.0f, 0.0f));
		s_camera.orientation = glm::mat3(rotation);
	}

	static void ResetCameraControls() {
		s_cameraYaw = 0.0f;
		s_cameraPitch = 0.0f;
		s_lookButtons[0] = s_lookButtons[1] = false;
		s_cameraFirstMouseMove = true;
		s_lastCursor = glm::vec2(0.0f);
		for (bool& key : s_moveKeys)
			key = false;
	}

	static bool CameraEventHandler(Event& event) {
		switch (event.type) {
		case WINDOW_RESIZE_EVENT: {
			auto resize = ReadPayload<WindowResizePayload>(event);
			if (resize.height > 0)
				s_camera.aspectRatio = static_cast<float>(resize.width) / static_cast<float>(resize.height);
			return false;
		}
		case MOUSE_BUTTON_USE_EVENT: {
			auto button = ReadPayload<MouseButtonUsePayload>(event);
			int index;
			switch (button.button) {
			case GLFW_MOUSE_BUTTON_LEFT:  index = 0; break;
			case GLFW_MOUSE_BUTTON_RIGHT: index = 1; break;
			default: return false;
			}

			bool wasLooking = IsCameraLooking();
			s_lookButtons[index] = button.action == GLFW_PRESS;
			bool looking = IsCameraLooking();

			if (looking != wasLooking) {
				s_cameraFirstMouseMove = true;
				glfwSetInputMode(s_handle, GLFW_CURSOR, looking ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
			}
			return true;
		}
		case MOUSE_MOVE_EVENT: {
			auto move = ReadPayload<MouseMovePayload>(event);
			glm::vec2 cursor(move.x, move.y);
			if (!IsCameraLooking())
				return false;

			if (!s_cameraFirstMouseMove) {
				glm::vec2 delta = cursor - s_lastCursor;
				s_cameraYaw -= delta.x * CAMERA_LOOK_SENSITIVITY;
				s_cameraPitch = glm::clamp(s_cameraPitch - delta.y * CAMERA_LOOK_SENSITIVITY, -CAMERA_MAX_PITCH, CAMERA_MAX_PITCH);
				UpdateCameraOrientation();
			}
			s_cameraFirstMouseMove = false;
			s_lastCursor = cursor;
			return true;
		}
		case KEY_USE_EVENT: {
			auto key = ReadPayload<KeyUsePayload>(event);
			int index;
			switch (key.keyCode) {
			case GLFW_KEY_W:          index = MOVE_FORWARD; break;
			case GLFW_KEY_A:          index = MOVE_LEFT; break;
			case GLFW_KEY_S:          index = MOVE_BACK; break;
			case GLFW_KEY_D:          index = MOVE_RIGHT; break;
			case GLFW_KEY_SPACE:      index = MOVE_UP; break;
			case GLFW_KEY_LEFT_SHIFT: index = MOVE_DOWN; break;
			default: return false;
			}
			if (key.action != GLFW_REPEAT)
				s_moveKeys[index] = key.action == GLFW_PRESS;
			return true;
		}
		default:
			return false;
		}
	}

	static void MoveCamera(float deltaTime) {
		glm::vec3 direction(0.0f);
		if (s_moveKeys[MOVE_FORWARD]) direction -= s_camera.orientation[2];
		if (s_moveKeys[MOVE_LEFT])    direction -= s_camera.orientation[0];
		if (s_moveKeys[MOVE_BACK])    direction += s_camera.orientation[2];
		if (s_moveKeys[MOVE_RIGHT])   direction += s_camera.orientation[0];
		if (s_moveKeys[MOVE_UP])      direction += glm::vec3(0.0f, 1.0f, 0.0f);
		if (s_moveKeys[MOVE_DOWN])    direction -= glm::vec3(0.0f, 1.0f, 0.0f);

		if (glm::dot(direction, direction) > 0.0f)
			s_camera.position += glm::normalize(direction) * CAMERA_MOVE_SPEED * deltaTime;
	}

	void Init(unsigned int width, unsigned int height, const std::string& title) {
		CreateMainWindow(width, height, title);

		try {
			s_camera = FreeCamera();
			s_camera.aspectRatio = static_cast<float>(width) / static_cast<float>(height);
			ResetCameraControls();
			s_dispatcher.PushHandlerBack(CameraEventHandler);
			s_lastFrameTime = glfwGetTime();

			BindScreen();

			std::cout << "Gyros started (OpenGL " << reinterpret_cast<const char*>(glGetString(GL_VERSION)) << ")\n";
			Console::Start();
		} catch (...) {
			Exit();
			throw;
		}
	}

	void Exit() {
		Console::Stop();
		s_dispatcher = EventDispatcher();
		ResetBoundVAO();
		ResetBoundProgram();
		DestroyMainWindow();
	}

	bool HasContext() {
		return s_handle != nullptr;
	}

	glm::ivec2 GetFramebufferSize() {
		return glm::ivec2(s_screenWidth, s_screenHeight);
	}
	EventDispatcher& GetEventDispatcher() {
		return s_dispatcher;
	}

	FreeCamera& GetCamera() {
		return s_camera;
	}

	bool ShouldClose() {
		return !s_handle || glfwWindowShouldClose(s_handle) || Console::QuitRequested();
	}

	void ApplyBlendMode(BlendMode mode) {
		switch (mode) {
			case BlendMode::NONE:
				glDisable(GL_BLEND);
				return;
			case BlendMode::ADDITIVE:
				glEnable(GL_BLEND);
				glBlendEquation(GL_FUNC_ADD);
				glBlendFunc(GL_ONE, GL_ONE);
				return;
			case BlendMode::ALPHA:
				glEnable(GL_BLEND);
				glBlendEquation(GL_FUNC_ADD);
				glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
				return;
		}
		throw std::invalid_argument("Unknown BlendMode");
	}

	void BindScreen(bool depthTest, bool stencilTest, bool srgb, BlendMode blend) {
		if (!s_handle)
			throw std::logic_error("Gyros::BindScreen called without a window; call Gyros::Init first");

		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		glViewport(0, 0, s_screenWidth, s_screenHeight);

		if (depthTest)
			glEnable(GL_DEPTH_TEST);
		else
			glDisable(GL_DEPTH_TEST);

		if (stencilTest)
			glEnable(GL_STENCIL_TEST);
		else
			glDisable(GL_STENCIL_TEST);

		if (srgb)
			glEnable(GL_FRAMEBUFFER_SRGB);
		else
			glDisable(GL_FRAMEBUFFER_SRGB);

		ApplyBlendMode(blend);
	}

	void StartFrame() {
		glfwPollEvents();
		Console::Poll();

		double now = glfwGetTime();
		MoveCamera(static_cast<float>(std::min(now - s_lastFrameTime, MAX_FRAME_TIME)));
		s_lastFrameTime = now;

		BindScreen();
		glClearColor(0.1f, 0.12f, 0.15f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	}

	void EndFrame() {
		glfwSwapBuffers(s_handle);
	}
}
