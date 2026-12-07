#pragma once

#include <cstdint>

namespace Gyros {

	// Scoped to Gyros so they don't clash with the <windows.h> typedefs of the same name.
	using QWORD = std::uint64_t;
	using DWORD = std::uint32_t;
	using BYTE = std::uint8_t;

}
