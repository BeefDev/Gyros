#include <windows.h>
#include <atomic>
#include <deque>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

namespace Gyros::Console {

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
		if (!s_running)
			return;

		s_running = false;
		SetEvent(s_stopEvent);
		s_reader.join();

		CloseHandle(s_stopEvent);
		s_stopEvent = nullptr;
		SetConsoleMode(s_input, s_previousMode);
		SetConsoleCtrlHandler(CtrlHandler, FALSE);

		std::lock_guard lock(s_mutex);
		s_commands.clear();
		std::cout << std::endl;
	}

	void Poll() {
		std::lock_guard lock(s_mutex);
		while (!s_commands.empty()) {
			s_commands.pop_front();
			PrintPrompt();
		}
	}
}
