#pragma once

#include "common.h"

#include <cstddef>
#include <functional>

namespace Gyros {

	class UUID {
	private:
		QWORD m_value;

	public:
		UUID();
		explicit UUID(QWORD value);

		QWORD GetValue() const {
			return m_value;
		}

		bool operator==(const UUID& other) const = default;
	};
}

template <>
struct std::hash<Gyros::UUID> {
	std::size_t operator()(const Gyros::UUID& uuid) const noexcept {
		return static_cast<std::size_t>(uuid.GetValue());
	}
};
