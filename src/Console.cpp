#include "Console.h"

#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <charconv>
#include <deque>
#include <exception>
#include <iostream>
#include <map>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace Gyros::Console {

	struct Command {
		std::string usage;
		std::string description;
		std::function<bool(std::string_view)> handler;
	};

	static std::map<std::string, Command> s_registry;
	static std::thread s_reader;
	static std::mutex s_mutex;
	static std::deque<std::string> s_commands;
	static std::atomic<bool> s_running = false;
	static HANDLE s_input = INVALID_HANDLE_VALUE;
	static HANDLE s_output = INVALID_HANDLE_VALUE;
	static HANDLE s_stopEvent = nullptr;
	static ::DWORD s_previousMode = 0;
	static std::atomic<bool> s_quitRequested = false;

	static void PrintPrompt() {
		std::cout << "> " << std::flush;
	}

	static void Echo(const wchar_t* text, ::DWORD length) {
		::DWORD written = 0;
		WriteConsoleW(s_output, text, length, &written, nullptr);
	}

	static std::string ToUtf8(const std::wstring& text) {
		if (text.empty())
			return {};
		int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
		std::string result(static_cast<size_t>(size), '\0');
		WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);
		return result;
	}

	static void HandleKey(const KEY_EVENT_RECORD& key, std::wstring& line) {
		if (!key.bKeyDown)
			return;

		for (WORD repeat = 0; repeat < key.wRepeatCount; ++repeat) {
			wchar_t c = key.uChar.UnicodeChar;
			if (key.wVirtualKeyCode == VK_RETURN) {
				Echo(L"\r\n", 2);
				std::lock_guard lock(s_mutex);
				s_commands.push_back(ToUtf8(line));
				line.clear();
			} else if (key.wVirtualKeyCode == VK_BACK) {
				if (!line.empty()) {
					line.pop_back();
					Echo(L"\b \b", 3);
				}
			} else if (c >= L' ') {
				line.push_back(c);
				Echo(&c, 1);
			}
		}
	}

	static void ReadLoop() {
		std::wstring line;
		HANDLE handles[2] = { s_stopEvent, s_input };
		INPUT_RECORD records[64];

		while (true) {
			::DWORD signaled = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
			if (signaled != WAIT_OBJECT_0 + 1)
				return;

			::DWORD available = 0;
			if (!GetNumberOfConsoleInputEvents(s_input, &available))
				return;
			if (available == 0)
				continue;

			::DWORD count = 0;
			::DWORD toRead = available < 64 ? available : 64;
			if (!ReadConsoleInputW(s_input, records, toRead, &count))
				return;

			for (::DWORD i = 0; i < count; ++i) {
				if (records[i].EventType == KEY_EVENT)
					HandleKey(records[i].Event.KeyEvent, line);
			}
		}
	}

	static BOOL WINAPI CtrlHandler(::DWORD type) {
		if ((type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT) && !s_quitRequested.exchange(true))
			return TRUE;
		SetConsoleMode(s_input, s_previousMode);
		return FALSE;
	}

	static bool IsSpace(char c) {
		return std::isspace(static_cast<unsigned char>(c)) != 0;
	}

	static std::string_view Trim(std::string_view text) {
		while (!text.empty() && IsSpace(text.front())) {
			text.remove_prefix(1);
		}
		while (!text.empty() && IsSpace(text.back())) {
			text.remove_suffix(1);
		}
		return text;
	}

	static std::optional<float> ParseFloat(std::string_view text) {
		text = Trim(text);
		if (!text.empty() && text.front() == '+') {
			text.remove_prefix(1);
		}
		if (text.empty()) {
			return std::nullopt;
		}
		float value = 0.0f;
		auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
		if (error != std::errc() || end != text.data() + text.size()) {
			return std::nullopt;
		}
		return value;
	}

	static std::optional<glm::vec3> ParseVec3(std::string_view text) {
		text = Trim(text);
		if (!text.empty() && text.front() == '{') {
			if (text.size() < 2 || text.back() != '}') {
				return std::nullopt;
			}
			text = text.substr(1, text.size() - 2);
		}

		bool commaSeparated = text.find(',') != std::string_view::npos;
		glm::vec3 result(0.0f);
		int count = 0;
		size_t position = 0;
		while (position <= text.size()) {
			size_t end = position;
			while (end < text.size() && (commaSeparated ? text[end] != ',' : !IsSpace(text[end]))) {
				++end;
			}
			std::string_view token = text.substr(position, end - position);
			if (commaSeparated || !token.empty()) {
				std::optional<float> value = ParseFloat(token);
				if (!value || count == 3) {
					return std::nullopt;
				}
				result[count++] = *value;
			}
			position = end + 1;
		}
		if (count != 3) {
			return std::nullopt;
		}
		return result;
	}

	static std::string ToLower(std::string_view text) {
		std::string result(text);
		std::transform(result.begin(), result.end(), result.begin(), [](char c) {
			return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		});
		return result;
	}

	static void AddCommand(const std::string& name, std::string usage, const std::string& description, std::function<bool(std::string_view)> handler) {
		std::string key = ToLower(name);
		if (key.empty() || key == "help") {
			throw std::invalid_argument("Console command name '" + name + "' is empty or reserved");
		}
		if (std::any_of(key.begin(), key.end(), IsSpace) || key.front() == '/') {
			throw std::invalid_argument("Console command name '" + name + "' must not contain whitespace or start with '/'");
		}
		s_registry[key] = Command{ std::move(usage), description, std::move(handler) };
	}

	void RegisterCommand(const std::string& name, const std::string& description, std::function<bool()> handler) {
		AddCommand(name, "", description, [handler = std::move(handler)](std::string_view args) {
			return Trim(args).empty() && handler();
		});
	}

	void RegisterCommand(const std::string& name, const std::string& description, std::function<bool(float)> handler) {
		AddCommand(name, "<float>", description, [handler = std::move(handler)](std::string_view args) {
			std::optional<float> value = ParseFloat(args);
			return value.has_value() && handler(*value);
		});
	}

	void RegisterCommand(const std::string& name, const std::string& description, std::function<bool(const glm::vec3&)> handler) {
		AddCommand(name, "{x,y,z}", description, [handler = std::move(handler)](std::string_view args) {
			std::optional<glm::vec3> value = ParseVec3(args);
			return value.has_value() && handler(*value);
		});
	}

	void UnregisterCommand(const std::string& name) {
		s_registry.erase(ToLower(name));
	}

	static void PrintHelp() {
		std::cout << "Commands:\n";
		std::cout << "  /help - list commands\n";
		for (const auto& [name, command] : s_registry) {
			std::cout << "  /" << name;
			if (!command.usage.empty()) {
				std::cout << ' ' << command.usage;
			}
			if (!command.description.empty()) {
				std::cout << " - " << command.description;
			}
			std::cout << '\n';
		}
	}

	static void Execute(std::string_view line) {
		line = Trim(line);
		if (line.empty()) {
			return;
		}
		if (line.front() != '/') {
			std::cout << "Commands start with '/', type /help\n";
			return;
		}
		line.remove_prefix(1);

		size_t split = 0;
		while (split < line.size() && !IsSpace(line[split])) {
			++split;
		}
		std::string name = ToLower(line.substr(0, split));
		std::string_view args = line.substr(split);

		if (name == "help") {
			PrintHelp();
			return;
		}

		auto it = s_registry.find(name);
		if (it == s_registry.end()) {
			std::cout << "Unknown command '/" << name << "', type /help\n";
			return;
		}

		std::function<bool(std::string_view)> handler = it->second.handler;
		std::string usage = it->second.usage;
		try {
			if (!handler(args)) {
				std::cout << "Usage: /" << name << (usage.empty() ? "" : " ") << usage << '\n';
			}
		} catch (const std::exception& e) {
			std::cout << "/" << name << " failed: " << e.what() << '\n';
		}
	}

	bool QuitRequested() {
		return s_quitRequested;
	}

	void Start() {
		if (s_running)
			return;

		s_quitRequested = false;

		s_input = GetStdHandle(STD_INPUT_HANDLE);
		s_output = GetStdHandle(STD_OUTPUT_HANDLE);
		if (s_input == INVALID_HANDLE_VALUE || s_input == nullptr || !GetConsoleMode(s_input, &s_previousMode))
			return;

		s_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
		if (!s_stopEvent)
			return;

		SetConsoleMode(s_input, (s_previousMode & ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT)) | ENABLE_PROCESSED_INPUT);
		FlushConsoleInputBuffer(s_input);

		SetConsoleCtrlHandler(CtrlHandler, TRUE);

		try {
			s_reader = std::thread(ReadLoop);
		} catch (...) {
			SetConsoleCtrlHandler(CtrlHandler, FALSE);
			SetConsoleMode(s_input, s_previousMode);
			CloseHandle(s_stopEvent);
			s_stopEvent = nullptr;
			throw;
		}
		s_running = true;
		PrintPrompt();
	}

	void Stop() {
		s_registry.clear();
		if (!s_running)
			return;

		s_running = false;
		SetEvent(s_stopEvent);
		s_reader.join();

		CloseHandle(s_stopEvent);
		s_stopEvent = nullptr;
		SetConsoleMode(s_input, s_previousMode);
		SetConsoleCtrlHandler(CtrlHandler, FALSE);

		{
			std::lock_guard lock(s_mutex);
			s_commands.clear();
		}
		std::cout << std::endl;
	}

	void Poll() {
		std::deque<std::string> lines;
		{
			std::lock_guard lock(s_mutex);
			lines.swap(s_commands);
		}
		for (const std::string& line : lines) {
			Execute(line);
			PrintPrompt();
		}
	}
}
