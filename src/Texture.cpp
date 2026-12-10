#include "Texture.h"
#include "Gyros.h"

#include <glad/glad.h>
#include <stb_image.h>
#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace Gyros {

	enum class FormatKind {
		Color, UInt, Depth, DepthStencil
	};

	struct GLFormat {
		GLenum internalFormat;
		GLenum baseFormat;
		GLenum type;
		FormatKind kind;
	};

	static GLFormat ToGL(RenderTargetFormat format) {
		switch (format) {
			case RenderTargetFormat::RGBA_32F: return { GL_RGBA32F, GL_RGBA, GL_FLOAT, FormatKind::Color };
			case RenderTargetFormat::RGBA_16F: return { GL_RGBA16F, GL_RGBA, GL_FLOAT, FormatKind::Color };
			case RenderTargetFormat::RGBA_8: return { GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, FormatKind::Color };
			case RenderTargetFormat::SRGBA_8: return { GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE, FormatKind::Color };
			case RenderTargetFormat::RGB_32F: return { GL_RGB32F, GL_RGB, GL_FLOAT, FormatKind::Color };
			case RenderTargetFormat::RGB_16F: return { GL_RGB16F, GL_RGB, GL_FLOAT, FormatKind::Color };
			case RenderTargetFormat::RGB_8: return { GL_RGB8, GL_RGB, GL_UNSIGNED_BYTE, FormatKind::Color };
			case RenderTargetFormat::SRGB_8: return { GL_SRGB8, GL_RGB, GL_UNSIGNED_BYTE, FormatKind::Color };
			case RenderTargetFormat::RG_32F: return { GL_RG32F, GL_RG, GL_FLOAT, FormatKind::Color };
			case RenderTargetFormat::RG_16F: return { GL_RG16F, GL_RG, GL_FLOAT, FormatKind::Color };
			case RenderTargetFormat::RG_8: return { GL_RG8, GL_RG, GL_UNSIGNED_BYTE, FormatKind::Color };
			case RenderTargetFormat::R_32F: return { GL_R32F, GL_RED, GL_FLOAT, FormatKind::Color };
			case RenderTargetFormat::R_16F: return { GL_R16F, GL_RED, GL_FLOAT, FormatKind::Color };
			case RenderTargetFormat::R_8: return { GL_R8, GL_RED, GL_UNSIGNED_BYTE, FormatKind::Color };
			case RenderTargetFormat::RGBA_32UI: return { GL_RGBA32UI, GL_RGBA_INTEGER, GL_UNSIGNED_INT, FormatKind::UInt };
			case RenderTargetFormat::RG_32UI: return { GL_RG32UI, GL_RG_INTEGER, GL_UNSIGNED_INT, FormatKind::UInt };
			case RenderTargetFormat::R_32UI: return { GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, FormatKind::UInt };
			case RenderTargetFormat::RGBA_8UI: return { GL_RGBA8UI, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, FormatKind::UInt };
			case RenderTargetFormat::R_8UI: return { GL_R8UI, GL_RED_INTEGER, GL_UNSIGNED_BYTE, FormatKind::UInt };
			case RenderTargetFormat::DEPTH_32F: return { GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT, FormatKind::Depth };
			case RenderTargetFormat::DEPTH_24: return { GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, FormatKind::Depth };
			case RenderTargetFormat::DEPTH_24_STENCIL_8: return { GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, FormatKind::DepthStencil };
		}
		throw std::invalid_argument("Unknown RenderTargetFormat");
	}

	static GLenum ToGL(ImageFormat format) {
		switch (format) {
			case ImageFormat::RGBA: return GL_RGBA;
			case ImageFormat::RGB: return GL_RGB;
			case ImageFormat::RG: return GL_RG;
			case ImageFormat::R: return GL_RED;
			case ImageFormat::RGBA_INT: return GL_RGBA_INTEGER;
			case ImageFormat::RGB_INT: return GL_RGB_INTEGER;
			case ImageFormat::RG_INT: return GL_RG_INTEGER;
			case ImageFormat::R_INT: return GL_RED_INTEGER;
			case ImageFormat::DEPTH: return GL_DEPTH_COMPONENT;
			case ImageFormat::DEPTH_STENCIL: return GL_DEPTH_STENCIL;
		}
		throw std::invalid_argument("Unknown ImageFormat");
	}

	static FormatKind KindOf(ImageFormat format) {
		switch (format) {
			case ImageFormat::RGBA:
			case ImageFormat::RGB:
			case ImageFormat::RG:
			case ImageFormat::R:
				return FormatKind::Color;
			case ImageFormat::RGBA_INT:
			case ImageFormat::RGB_INT:
			case ImageFormat::RG_INT:
			case ImageFormat::R_INT:
				return FormatKind::UInt;
			case ImageFormat::DEPTH:
				return FormatKind::Depth;
			case ImageFormat::DEPTH_STENCIL:
				return FormatKind::DepthStencil;
		}
		throw std::invalid_argument("Unknown ImageFormat");
	}

	static std::size_t ComponentCount(ImageFormat format) {
		switch (format) {
			case ImageFormat::RGBA:
			case ImageFormat::RGBA_INT:
				return 4;
			case ImageFormat::RGB:
			case ImageFormat::RGB_INT:
				return 3;
			case ImageFormat::RG:
			case ImageFormat::RG_INT:
				return 2;
			default:
				return 1;
		}
	}

	static std::size_t TypeSize(GLenum type) {
		return type == GL_UNSIGNED_BYTE ? 1 : 4;
	}

	static GLenum TargetOf(TextureType type) {
		switch (type) {
			case TextureType::TEXTURE_2D: return GL_TEXTURE_2D;
			case TextureType::TEXTURE_2D_ARRAY: return GL_TEXTURE_2D_ARRAY;
			case TextureType::TEXTURE_CUBEMAP: return GL_TEXTURE_CUBE_MAP;
		}
		throw std::invalid_argument("Unknown TextureType");
	}

	static void RequireUsable(const Texture& texture) {
		if (texture.GetID() == 0) {
			throw std::logic_error("Texture was moved from and can no longer be used");
		}
	}

	static void ValidateShape(TextureType type, DWORD width, DWORD height, DWORD depth) {
		if (width == 0 || height == 0) {
			throw std::invalid_argument("Texture dimensions must be non-zero");
		}
		switch (type) {
			case TextureType::TEXTURE_2D:
				if (depth != 1) {
					throw std::invalid_argument("TEXTURE_2D depth must be 1, got " + std::to_string(depth));
				}
				break;
			case TextureType::TEXTURE_2D_ARRAY: {
				GLint maxLayers = 0;
				glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &maxLayers);
				if (depth == 0 || depth > static_cast<DWORD>(maxLayers)) {
					throw std::invalid_argument("TEXTURE_2D_ARRAY depth must be between 1 and " + std::to_string(maxLayers) + ", got " + std::to_string(depth));
				}
				break;
			}
			case TextureType::TEXTURE_CUBEMAP:
				if (depth != 6) {
					throw std::invalid_argument("TEXTURE_CUBEMAP depth must be 6, got " + std::to_string(depth));
				}
				if (width != height) {
					throw std::invalid_argument("TEXTURE_CUBEMAP faces must be square, got " + std::to_string(width) + "x" + std::to_string(height));
				}
				break;
		}
	}

	static void DeleteTexture(GLuint id) {
		if (id != 0 && Gyros::HasContext()) {
			glDeleteTextures(1, &id);
		}
	}

	static GLenum BindForEdit(GLenum target, GLuint id) {
		GLint previous = GL_TEXTURE0;
		glGetIntegerv(GL_ACTIVE_TEXTURE, &previous);
		glActiveTexture(GL_TEXTURE0 + Texture::GetParameterSlot());
		glBindTexture(target, id);
		return static_cast<GLenum>(previous);
	}

	DWORD Texture::GetParameterSlot() {
		static const DWORD slot = [] {
			GLint units = 0;
			glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &units);
			if (units <= 1) {
				throw std::runtime_error("Could not query texture unit count (no OpenGL context?)");
			}
			return static_cast<DWORD>(units - 1);
		}();
		return slot;
	}

	DWORD Texture::MaxMipLevels(DWORD width, DWORD height) {
		DWORD size = std::max(width, height);
		DWORD levels = 1;
		while (size > 1) {
			size >>= 1;
			++levels;
		}
		return levels;
	}

	static void Allocate(const Texture& texture) {
		GLFormat gl = ToGL(texture.GetFormat());
		GLenum target = TargetOf(texture.GetType());
		DWORD mipLevels = texture.GetMipLevels();
		GLenum previous = BindForEdit(target, texture.GetID());
		for (DWORD mip = 0; mip < mipLevels; ++mip) {
			GLsizei width = static_cast<GLsizei>(texture.GetWidth(mip));
			GLsizei height = static_cast<GLsizei>(texture.GetHeight(mip));
			switch (texture.GetType()) {
				case TextureType::TEXTURE_2D:
					glTexImage2D(GL_TEXTURE_2D, static_cast<GLint>(mip), static_cast<GLint>(gl.internalFormat),
						width, height, 0, gl.baseFormat, gl.type, nullptr);
					break;
				case TextureType::TEXTURE_2D_ARRAY:
					glTexImage3D(GL_TEXTURE_2D_ARRAY, static_cast<GLint>(mip), static_cast<GLint>(gl.internalFormat),
						width, height, static_cast<GLsizei>(texture.GetDepth()), 0, gl.baseFormat, gl.type, nullptr);
					break;
				case TextureType::TEXTURE_CUBEMAP:
					for (DWORD face = 0; face < 6; ++face) {
						glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, static_cast<GLint>(mip), static_cast<GLint>(gl.internalFormat),
							width, height, 0, gl.baseFormat, gl.type, nullptr);
					}
					break;
			}
		}
		glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(mipLevels - 1));
		glActiveTexture(previous);
	}

	static void Upload(const Texture& texture, ImageFormat format, GLenum type, const void* data, std::size_t byteCount, DWORD mip, DWORD layer) {
		RequireUsable(texture);
		if (data == nullptr) {
			throw std::invalid_argument("Texture upload data is null");
		}
		if (mip >= texture.GetMipLevels()) {
			throw std::out_of_range("Texture mip level " + std::to_string(mip) + " does not exist (texture has " + std::to_string(texture.GetMipLevels()) + ")");
		}
		if (layer != Texture::ALL_LAYERS && layer >= texture.GetDepth()) {
			throw std::out_of_range("Texture layer " + std::to_string(layer) + " does not exist (texture has " + std::to_string(texture.GetDepth()) + ")");
		}

		FormatKind textureKind = ToGL(texture.GetFormat()).kind;
		if (KindOf(format) != textureKind) {
			throw std::invalid_argument("ImageFormat does not match the texture's format category (color, integer, depth or depth-stencil)");
		}
		if (textureKind == FormatKind::UInt && type == GL_FLOAT) {
			throw std::invalid_argument("Float data cannot be uploaded to an integer texture");
		}
		if (textureKind == FormatKind::DepthStencil && type != GL_UNSIGNED_INT) {
			throw std::invalid_argument("Depth-stencil data must be uploaded with UploadDataUInt as packed 24/8 values");
		}

		DWORD firstLayer = layer == Texture::ALL_LAYERS ? 0 : layer;
		DWORD layerCount = layer == Texture::ALL_LAYERS ? texture.GetDepth() : 1;
		GLsizei width = static_cast<GLsizei>(texture.GetWidth(mip));
		GLsizei height = static_cast<GLsizei>(texture.GetHeight(mip));
		std::size_t layerBytes = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * ComponentCount(format) * TypeSize(type);
		std::size_t expected = layerBytes * layerCount;
		if (byteCount < expected) {
			throw std::invalid_argument("Texture upload buffer is " + std::to_string(byteCount) + " bytes but mip " + std::to_string(mip) + " needs " + std::to_string(expected));
		}
		if (textureKind == FormatKind::DepthStencil) {
			type = GL_UNSIGNED_INT_24_8;
		}

		GLenum pixelFormat = ToGL(format);
		GLint previousAlignment = 4;
		glGetIntegerv(GL_UNPACK_ALIGNMENT, &previousAlignment);
		GLenum previous = BindForEdit(TargetOf(texture.GetType()), texture.GetID());
		glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
		switch (texture.GetType()) {
			case TextureType::TEXTURE_2D:
				glTexSubImage2D(GL_TEXTURE_2D, static_cast<GLint>(mip), 0, 0, width, height, pixelFormat, type, data);
				break;
			case TextureType::TEXTURE_2D_ARRAY:
				glTexSubImage3D(GL_TEXTURE_2D_ARRAY, static_cast<GLint>(mip), 0, 0, static_cast<GLint>(firstLayer),
					width, height, static_cast<GLsizei>(layerCount), pixelFormat, type, data);
				break;
			case TextureType::TEXTURE_CUBEMAP: {
				const BYTE* bytes = static_cast<const BYTE*>(data);
				for (DWORD i = 0; i < layerCount; ++i) {
					glTexSubImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + firstLayer + i, static_cast<GLint>(mip), 0, 0,
						width, height, pixelFormat, type, bytes + layerBytes * i);
				}
				break;
			}
		}
		glPixelStorei(GL_UNPACK_ALIGNMENT, previousAlignment);
		glActiveTexture(previous);
	}

	Texture::Texture(TextureType type, RenderTargetFormat format, DWORD width, DWORD height, DWORD depth, DWORD mipLevels)
		: m_id(0), m_type(type), m_width(width), m_height(height), m_depth(depth), m_mipLevels(mipLevels), m_format(format) {
		GLenum target = TargetOf(type);
		ValidateShape(type, width, height, depth);
		if (mipLevels == 0 || mipLevels > MaxMipLevels(width, height)) {
			throw std::invalid_argument("Texture mip level count must be between 1 and " + std::to_string(MaxMipLevels(width, height)));
		}

		GLFormat gl = ToGL(format);

		GLuint id = 0;
		glGenTextures(1, &id);
		if (id == 0) {
			throw std::runtime_error("glGenTextures failed (no OpenGL context?)");
		}
		m_id = id;

		Allocate(*this);

		GLint minFilter = GL_LINEAR;
		GLint magFilter = GL_LINEAR;
		if (gl.kind == FormatKind::UInt) {
			minFilter = mipLevels > 1 ? GL_NEAREST_MIPMAP_NEAREST : GL_NEAREST;
			magFilter = GL_NEAREST;
		} else if (mipLevels > 1) {
			minFilter = GL_LINEAR_MIPMAP_LINEAR;
		}

		GLenum previous = BindForEdit(target, m_id);
		glTexParameteri(target, GL_TEXTURE_MIN_FILTER, minFilter);
		glTexParameteri(target, GL_TEXTURE_MAG_FILTER, magFilter);
		glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		if (type == TextureType::TEXTURE_CUBEMAP) {
			glTexParameteri(target, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
		}
		glActiveTexture(previous);
	}

	Texture::~Texture() {
		DeleteTexture(m_id);
	}

	Texture::Texture(Texture&& other) noexcept
		: m_id(std::exchange(other.m_id, 0)),
		m_type(other.m_type),
		m_width(other.m_width),
		m_height(other.m_height),
		m_depth(other.m_depth),
		m_mipLevels(other.m_mipLevels),
		m_format(other.m_format) {
	}

	DWORD Texture::GetWidth(DWORD mip) const {
		return mip >= 32 ? 1 : std::max<DWORD>(1, m_width >> mip);
	}

	DWORD Texture::GetHeight(DWORD mip) const {
		return mip >= 32 ? 1 : std::max<DWORD>(1, m_height >> mip);
	}

	void Texture::UploadData(ImageFormat format, const BYTE* data, std::size_t byteCount, DWORD mip, DWORD layer) {
		Upload(*this, format, GL_UNSIGNED_BYTE, data, byteCount, mip, layer);
	}

	void Texture::UploadDataUInt(ImageFormat format, const DWORD* data, std::size_t byteCount, DWORD mip, DWORD layer) {
		Upload(*this, format, GL_UNSIGNED_INT, data, byteCount, mip, layer);
	}

	void Texture::UploadDataFloat(ImageFormat format, const float* data, std::size_t byteCount, DWORD mip, DWORD layer) {
		Upload(*this, format, GL_FLOAT, data, byteCount, mip, layer);
	}

	void Texture::GenerateMipmaps() {
		RequireUsable(*this);
		if (ToGL(m_format).kind != FormatKind::Color) {
			throw std::logic_error("Mipmaps can only be generated for color textures");
		}

		GLenum target = TargetOf(m_type);
		GLenum previous = BindForEdit(target, m_id);
		if (m_mipLevels == 1) {
			m_mipLevels = MaxMipLevels(m_width, m_height);
			glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(m_mipLevels - 1));
		}
		glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		glGenerateMipmap(target);
		glActiveTexture(previous);
	}

	void Texture::SetParameter(DWORD parameter, int value) {
		RequireUsable(*this);
		GLenum target = TargetOf(m_type);
		GLenum previous = BindForEdit(target, m_id);
		glTexParameteri(target, parameter, value);
		glActiveTexture(previous);
	}

	void Texture::SetParameter(DWORD parameter, unsigned int value) {
		SetParameter(parameter, static_cast<int>(value));
	}

	void Texture::SetParameter(DWORD parameter, float value) {
		RequireUsable(*this);
		GLenum target = TargetOf(m_type);
		GLenum previous = BindForEdit(target, m_id);
		glTexParameterf(target, parameter, value);
		glActiveTexture(previous);
	}

	void Texture::SetParameter(DWORD parameter, const float* value) {
		RequireUsable(*this);
		if (value == nullptr) {
			throw std::invalid_argument("Texture parameter value is null");
		}
		GLenum target = TargetOf(m_type);
		GLenum previous = BindForEdit(target, m_id);
		glTexParameterfv(target, parameter, value);
		glActiveTexture(previous);
	}

	void Texture::Bind(DWORD slot) {
		RequireUsable(*this);
		DWORD reserved = GetParameterSlot();
		if (slot >= reserved) {
			throw std::out_of_range("Texture slot " + std::to_string(slot) + " is out of range; slots 0-" + std::to_string(reserved - 1) + " are available (slot " + std::to_string(reserved) + " is reserved)");
		}
		glActiveTexture(GL_TEXTURE0 + slot);
		glBindTexture(TargetOf(m_type), m_id);
	}

	Texture Texture::Load(const std::filesystem::path& path, bool srgb, bool generateMipmaps) {
		std::string file = path.string();
		stbi_set_flip_vertically_on_load(true);

		int width = 0;
		int height = 0;
		int channels = 0;
		bool hdr = stbi_is_hdr(file.c_str()) != 0;

		std::unique_ptr<void, decltype(&stbi_image_free)> pixels(
			hdr ? static_cast<void*>(stbi_loadf(file.c_str(), &width, &height, &channels, 0))
				: static_cast<void*>(stbi_load(file.c_str(), &width, &height, &channels, 0)),
			&stbi_image_free);

		if (!pixels) {
			const char* reason = stbi_failure_reason();
			throw std::runtime_error("Failed to load texture " + file + ": " + (reason ? reason : "unknown error"));
		}

		static const RenderTargetFormat hdrFormats[] = { RenderTargetFormat::R_16F, RenderTargetFormat::RG_16F, RenderTargetFormat::RGB_16F, RenderTargetFormat::RGBA_16F };
		static const RenderTargetFormat ldrFormats[] = { RenderTargetFormat::R_8, RenderTargetFormat::RG_8, RenderTargetFormat::RGB_8, RenderTargetFormat::RGBA_8 };
		static const RenderTargetFormat srgbFormats[] = { RenderTargetFormat::R_8, RenderTargetFormat::RG_8, RenderTargetFormat::SRGB_8, RenderTargetFormat::SRGBA_8 };
		static const ImageFormat imageFormats[] = { ImageFormat::R, ImageFormat::RG, ImageFormat::RGB, ImageFormat::RGBA };

		if (channels < 1 || channels > 4) {
			throw std::runtime_error("Texture " + file + " has an unsupported channel count: " + std::to_string(channels));
		}

		std::size_t index = static_cast<std::size_t>(channels - 1);
		RenderTargetFormat format = hdr ? hdrFormats[index] : (srgb ? srgbFormats[index] : ldrFormats[index]);

		Texture texture(TextureType::TEXTURE_2D, format, static_cast<DWORD>(width), static_cast<DWORD>(height));
		std::size_t byteCount = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * static_cast<std::size_t>(channels) * (hdr ? sizeof(float) : 1);
		if (hdr) {
			texture.UploadDataFloat(imageFormats[index], static_cast<const float*>(pixels.get()), byteCount);
		} else {
			texture.UploadData(imageFormats[index], static_cast<const BYTE*>(pixels.get()), byteCount);
		}

		if (generateMipmaps) {
			texture.GenerateMipmaps();
		}

		return texture;
	}
}
