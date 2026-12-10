#pragma once

#include "common.h"
#include "RenderState.h"
#include "Texture.h"

#include <array>

namespace Gyros {

	enum class FBAttachment {
		COLOR_0, COLOR_1, COLOR_2, COLOR_3, COLOR_4, COLOR_5, COLOR_6, COLOR_7,
		DEPTH, STENCIL, DEPTH_STENCIL
	};

	class FrameBuffer {
	private:
		static constexpr DWORD SLOT_COUNT = 10;

		DWORD m_id;
		std::array<shared_ptr<Texture>, SLOT_COUNT> m_attachments;
		std::array<DWORD, SLOT_COUNT> m_mips;
		std::array<DWORD, SLOT_COUNT> m_layers;

	public:
		FrameBuffer();
		~FrameBuffer();

		FrameBuffer(FrameBuffer&& other) noexcept;
		FrameBuffer& operator=(FrameBuffer&& other) noexcept;

		void SetAttachment(FBAttachment attachment, shared_ptr<Texture> texture, DWORD mip = 0, DWORD layer = 0);
		void ClearAttachment(FBAttachment attachment);
		shared_ptr<Texture> GetAttachment(FBAttachment attachment) const;
		DWORD GetAttachmentMip(FBAttachment attachment) const;
		DWORD GetAttachmentLayer(FBAttachment attachment) const;

		void UpdateState(BlendMode blend = BlendMode::NONE) const;
		void Bind(bool updateState = false, BlendMode blend = BlendMode::NONE) const;

		bool IsComplete() const;
	};
}
