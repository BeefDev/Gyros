#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>

namespace Gyros {

	using std::shared_ptr;
	using std::make_shared;

	using QWORD = std::uint64_t;
	using DWORD = std::uint32_t;
	using BYTE = std::uint8_t;

	inline const std::filesystem::path RESOURCES = "resources";
}
