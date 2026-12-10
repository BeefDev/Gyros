#pragma once

namespace Gyros {

	enum class BlendMode {
		NONE, ADDITIVE, ALPHA
	};

	void ApplyBlendMode(BlendMode mode);
}
