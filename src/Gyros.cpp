#include "Gyros.h"
#include "Console.h"
#include "Internal.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <exception>
#include <stdexcept>

namespace Gyros {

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

	static void KeyCallback(GLFWwindow*, int key, int, int action, int mods) {
		Dispatch(KEY_USE_EVENT, KeyUsePayload{ key, action, mods });
	}

	static void CharCallback(GLFWwindow*, unsigned int codepoint) {
		Dispatch(CHAR_EVENT, CharPayload{ codepoint });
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
		glfwSetCharCallback(s_handle, CharCallback);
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

	static double s_lastFrameTime = 0.0;
	static float s_frameTime = 0.0f;
	constexpr double MAX_FRAME_TIME = 0.1;

	void Init(unsigned int width, unsigned int height, const std::string& title) {
		CreateMainWindow(width, height, title);

		try {
			s_lastFrameTime = glfwGetTime();
			s_frameTime = 0.0f;

			BindScreen();

			s_dispatcher.PushHandlerFront(Console::HandleEvent);
			Console::Print(std::string("Gyros started (OpenGL ") + reinterpret_cast<const char*>(glGetString(GL_VERSION)) + ")");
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

	void SetCursorCaptured(bool captured) {
		if (s_handle)
			glfwSetInputMode(s_handle, GLFW_CURSOR, captured ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
	}

	float GetFrameTime() {
		return s_frameTime;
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

		double now = glfwGetTime();
		s_frameTime = static_cast<float>(std::min(now - s_lastFrameTime, MAX_FRAME_TIME));
		s_lastFrameTime = now;

		BindScreen();
		glClearColor(0.1f, 0.12f, 0.15f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	}

	void EndFrame() {
		if (!s_handle)
			return;
		Console::Render();
		glfwSwapBuffers(s_handle);
	}
}
