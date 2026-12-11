#include "Cubemap.h"
#include "FrameBuffer.h"
#include "Gyros.h"

#include <glad/glad.h>
#include <stdexcept>
#include <string>
#include <utility>

namespace Gyros {

	Texture LoadTextureFile(const std::filesystem::path& path, bool srgb, bool generateMipmaps);

	const char* const CUBEMAP_FACE_VERTEX_SOURCE = R"(#version 430 core
layout(location = 0) in vec2 aPosition;

out vec2 vPosition;

void main() {
	vPosition = aPosition;
	gl_Position = vec4(aPosition, 0.0, 1.0);
}
)";

	const char* const CUBEMAP_FACE_DIRECTION_SOURCE = R"(
uniform int face;

vec3 FaceDirection(vec2 p) {
	if (face == 0) return vec3(1.0, -p.y, -p.x);
	if (face == 1) return vec3(-1.0, -p.y, p.x);
	if (face == 2) return vec3(p.x, 1.0, p.y);
	if (face == 3) return vec3(p.x, -1.0, -p.y);
	if (face == 4) return vec3(p.x, -p.y, 1.0);
	return vec3(-p.x, -p.y, -1.0);
}
)";

	static const char* const CONVERT_FRAGMENT_BODY = R"(
in vec2 vPosition;

out vec4 FragmentColor;

uniform sampler2D panorama;

const float PI = 3.14159265358979;

void main() {
	vec3 d = normalize(FaceDirection(vPosition));
	vec2 uv = vec2(atan(d.z, d.x) / (2.0 * PI), asin(clamp(d.y, -1.0, 1.0)) / PI) + 0.5;
	FragmentColor = vec4(textureLod(panorama, uv, 0.0).rgb, 1.0);
}
)";

	static bool IsFloatFormat(RenderTargetFormat format) {
		switch (format) {
			case RenderTargetFormat::RGBA_32F:
			case RenderTargetFormat::RGBA_16F:
			case RenderTargetFormat::RGB_32F:
			case RenderTargetFormat::RGB_16F:
			case RenderTargetFormat::RG_32F:
			case RenderTargetFormat::RG_16F:
			case RenderTargetFormat::R_32F:
			case RenderTargetFormat::R_16F:
				return true;
			default:
				return false;
		}
	}

	void RenderCubemapFaces(const shared_ptr<Texture>& target, DWORD mip, Shader& shader, VertexContainer& triangle) {
		if (!target || target->GetType() != TextureType::TEXTURE_CUBEMAP) {
			throw std::invalid_argument("RenderCubemapFaces needs a cubemap target");
		}

		FrameBuffer frameBuffer;
		shader.Use();
		triangle.Bind();

		for (DWORD face = 0; face < 6; ++face) {
			frameBuffer.SetAttachment(FBAttachment::COLOR_0, target, mip, face);
			if (!frameBuffer.IsComplete()) {
				throw std::runtime_error("Cubemap face framebuffer is incomplete (mip " + std::to_string(mip) + ", face " + std::to_string(face) + ")");
			}
			frameBuffer.Bind(true);
			shader.SetUniform("face", static_cast<int>(face));
			triangle.Draw();
		}

		frameBuffer.ClearAttachment(FBAttachment::COLOR_0);
	}

	Texture LoadEquirectangularCubemap(const std::filesystem::path& path, DWORD faceSize, bool generateMipmaps) {
		Texture panorama = LoadTextureFile(path, false, false);
		if (!IsFloatFormat(panorama.GetFormat())) {
			throw std::runtime_error(path.string() + " is not an HDR panorama");
		}
		panorama.SetParameter(GL_TEXTURE_WRAP_S, GL_REPEAT);

		if (faceSize == 0) {
			faceSize = panorama.GetHeight() / 2;
		}
		if (faceSize == 0) {
			throw std::runtime_error(path.string() + " is too small to build a cubemap from");
		}

		DWORD mipLevels = generateMipmaps ? Texture::MaxMipLevels(faceSize, faceSize) : 1;
		auto cube = make_shared<Texture>(TextureType::TEXTURE_CUBEMAP, RenderTargetFormat::RGBA_16F, faceSize, faceSize, 6, mipLevels);

		Shader shader(CUBEMAP_FACE_VERTEX_SOURCE, std::string("#version 430 core\n") + CUBEMAP_FACE_DIRECTION_SOURCE + CONVERT_FRAGMENT_BODY);
		VertexContainer triangle = VertexContainer::CreateFullscreenTriangle();

		shader.Use();
		shader.SetUniform("panorama", 0);
		panorama.Bind(0);
		RenderCubemapFaces(cube, 0, shader, triangle);
		BindScreen();

		if (generateMipmaps) {
			cube->GenerateMipmaps();
		}

		Texture result(std::move(*cube));
		return result;
	}
}
