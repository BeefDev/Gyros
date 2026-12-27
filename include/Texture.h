#pragma once

#include "common.h"

#include <cstddef>
#include <algorithm>

namespace Gyros {

	enum class RenderTargetFormat {
		RGBA_32F, RGBA_16F, RGBA_8, SRGBA_8,
		RGB_32F, RGB_16F, RGB_8, SRGB_8,
		RG_32F, RG_16F, RG_8,
		R_32F, R_16F, R_8,
		RGBA_32UI, RG_32UI, R_32UI,
		RGBA_8UI, R_8UI,
		DEPTH_32F, DEPTH_24,
		DEPTH_24_STENCIL_8
	};

	enum class ImageFormat {
		RGBA, RGB, RG, R,
		RGBA_INT, RGB_INT, RG_INT, R_INT,
		DEPTH, DEPTH_STENCIL
	};

	enum class TextureType {
		TEXTURE_2D, TEXTURE_2D_ARRAY, TEXTURE_CUBEMAP
	};

	class Texture {
	private:
		DWORD m_id;
		TextureType m_type;
		DWORD m_width;
		DWORD m_height;
		DWORD m_depth;
		DWORD m_mipLevels;
		RenderTargetFormat m_format;

	public:
		static constexpr DWORD ALL_LAYERS = 0xFFFFFFFF;

		Texture(TextureType type, RenderTargetFormat format, DWORD width, DWORD height, DWORD depth = 1, DWORD mipLevels = 1);
		~Texture();

		Texture(Texture&& other) noexcept;
		Texture& operator=(Texture&& other) = delete;

		DWORD GetID() const {
			return m_id;
		}

		TextureType GetType() const {
			return m_type;
		}

		DWORD GetWidth(DWORD mip = 0) const {
			return mip >= 32 ? 1 : std::max<DWORD>(1, m_width >> mip);
		}

		DWORD GetHeight(DWORD mip = 0) const {
			return mip >= 32 ? 1 : std::max<DWORD>(1, m_height >> mip);
		}

		DWORD GetDepth() const {
			return m_depth;
		}

		DWORD GetMipLevels() const {
			return m_mipLevels;
		}

		RenderTargetFormat GetFormat() const {
			return m_format;
		}

		void UploadData(ImageFormat format, const BYTE* data, std::size_t byteCount, DWORD mip = 0, DWORD layer = 0);
		void UploadDataUInt(ImageFormat format, const DWORD* data, std::size_t byteCount, DWORD mip = 0, DWORD layer = 0);
		void UploadDataFloat(ImageFormat format, const float* data, std::size_t byteCount, DWORD mip = 0, DWORD layer = 0);
		void DownloadDataFloat(ImageFormat format, float* data, std::size_t byteCount, DWORD mip = 0, DWORD layer = 0) const;

		void GenerateMipmaps();

		void SetParameter(DWORD parameter, int value);
		void SetParameter(DWORD parameter, unsigned int value);
		void SetParameter(DWORD parameter, float value);
		void SetParameter(DWORD parameter, const float* value);

		void Bind(DWORD slot);

		static DWORD MaxMipLevels(DWORD width, DWORD height);

	};
}
