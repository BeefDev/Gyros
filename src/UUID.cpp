#include "UUID.h"

#include <random>

namespace Gyros {

	static QWORD RandomQWORD() {
		thread_local std::mt19937_64 engine([] {
			std::random_device device;
			std::seed_seq seed{ device(), device(), device(), device() };
			return std::mt19937_64(seed);
		}());
		QWORD value = engine();
		while (value == 0) {
			value = engine();
		}
		return value;
	}

	UUID::UUID() : m_value(RandomQWORD()) {
	}

	UUID::UUID(QWORD value) : m_value(value) {
	}
}
