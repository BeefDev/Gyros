#pragma once

#include "common.h"
#include "FrameBuffer.h"
#include "Mesh.h"
#include "Shader.h"
#include "Texture.h"

#include <vector>

namespace Gyros {

	class Bloom {
	private:
		std::vector<shared_ptr<Texture>> m_levels;
		Shader m_downsample;
		Shader m_upsample;
		VertexContainer m_triangle;
		FrameBuffer m_frameBuffer;
		DWORD m_requestedLevels;
		DWORD m_width = 0;
		DWORD m_height = 0;

	public:
		float filterRadius = 0.005f;

		Bloom(DWORD width, DWORD height, DWORD levelCount = 6);

		void Resize(DWORD width, DWORD height);
		Texture& Apply(Texture& hdrScene);

		DWORD GetLevelCount() const {
			return static_cast<DWORD>(m_levels.size());
		}
	};
}
