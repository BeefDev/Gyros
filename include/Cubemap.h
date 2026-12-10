#pragma once

#include "common.h"
#include "Mesh.h"
#include "Shader.h"
#include "Texture.h"

#include <filesystem>

namespace Gyros {

	extern const char* const CUBEMAP_FACE_VERTEX_SOURCE;
	extern const char* const CUBEMAP_FACE_DIRECTION_SOURCE;

	void RenderCubemapFaces(const shared_ptr<Texture>& target, DWORD mip, Shader& shader, VertexContainer& triangle);

	Texture LoadEquirectangularCubemap(const std::filesystem::path& path, DWORD faceSize = 0, bool generateMipmaps = true);
}
