#include <windows.h>
#include <atomic>
#include <deque>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

// Internal to the engine: called from Gyros::Init/Exit and Gyros::StartFrame (Gyros.cpp).
namespace Gyros::Console {

	static std::thread s_reader;
	static std::mutex s_mutex;
	static std::deque<std::string> s_commands;
	static std::atomic<bool> s_running = false;

	static void PrintPrompt() {
		std::cout << "> " << std::flush;
	}

	// Cooked mode: Windows handles echo, cursor movement, editing and history itself.
	static void EnableLineMode() {
		HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
		::DWORD mode = 0;
		if (input != INVALID_HANDLE_VALUE && GetConsoleMode(input, &mode))
			SetConsoleMode(input, mode | ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT);
	}

	static void ReadLoop() {
		std::string line;
		while (s_running && std::getline(std::cin, line))
		{
			std::lock_guard lock(s_mutex);
			s_commands.push_back(std::move(line));
		}
	}

	void Start() {
		if (s_running)
			return;

		EnableLineMode();
		s_running = true;
		s_reader = std::thread(ReadLoop);
		PrintPrompt();
	}

	void Stop() {
		if (!s_running)
			return;

		s_running = false;

		// The reader is blocked inside the console read; cancel it so the thread can exit.
		HANDLE thread = s_reader.native_handle();
		CancelSynchronousIo(thread);
		if (WaitForSingleObject(thread, 500) == WAIT_OBJECT_0)
			s_reader.join();
		else
			s_reader.detach();

		std::cout << std::endl;
	}

	void Poll() {
		std::lock_guard lock(s_mutex);
		while (!s_commands.empty())
		{
			// Command handling goes here.
			s_commands.pop_front();
			PrintPrompt();
		}
	}
}
