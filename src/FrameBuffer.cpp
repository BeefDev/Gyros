#include "FrameBuffer.h"
#include "Gyros.h"

#include <glad/glad.h>
#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>
#include <utility>

namespace Gyros {

	static constexpr DWORD COLOR_SLOTS = 8;
	static constexpr DWORD DEPTH_SLOT = 8;
	static constexpr DWORD STENCIL_SLOT = 9;

	enum class AttachKind {
		Color, Depth, DepthStencil
	};

	struct AttachPoint {
		GLenum point;
		DWORD firstSlot;
		DWORD lastSlot;
	};

	static AttachKind KindOf(RenderTargetFormat format) {
		switch (format) {
			case RenderTargetFormat::DEPTH_32F:
			case RenderTargetFormat::DEPTH_24:
				return AttachKind::Depth;
			case RenderTargetFormat::DEPTH_24_STENCIL_8:
				return AttachKind::DepthStencil;
			default:
				return AttachKind::Color;
		}
	}

	static bool IsSRGB(RenderTargetFormat format) {
		return format == RenderTargetFormat::SRGBA_8 || format == RenderTargetFormat::SRGB_8;
	}

	static AttachPoint PointOf(FBAttachment attachment) {
		switch (attachment) {
			case FBAttachment::DEPTH: return { GL_DEPTH_ATTACHMENT, DEPTH_SLOT, DEPTH_SLOT };
			case FBAttachment::STENCIL: return { GL_STENCIL_ATTACHMENT, STENCIL_SLOT, STENCIL_SLOT };
			case FBAttachment::DEPTH_STENCIL: return { GL_DEPTH_STENCIL_ATTACHMENT, DEPTH_SLOT, STENCIL_SLOT };
			default: break;
		}
		DWORD index = static_cast<DWORD>(attachment);
		if (index >= COLOR_SLOTS) {
			throw std::invalid_argument("Unknown FBAttachment");
		}
		return { GL_COLOR_ATTACHMENT0 + index, index, index };
	}

	static void RequireUsable(DWORD id) {
		if (id == 0) {
			throw std::logic_error("FrameBuffer was moved from and can no longer be used");
		}
	}

	template <typename Slots>
	static bool HasMovedFromAttachment(const Slots& slots) {
		for (const auto& texture : slots) {
			if (texture && texture->GetID() == 0) {
				return true;
			}
		}
		return false;
	}

	static void AttachTexture(GLenum point, const Texture& texture, DWORD mip, DWORD layer) {
		GLuint id = texture.GetID();
		GLint level = static_cast<GLint>(mip);
		switch (texture.GetType()) {
			case TextureType::TEXTURE_2D:
				glFramebufferTexture2D(GL_FRAMEBUFFER, point, GL_TEXTURE_2D, id, level);
				break;
			case TextureType::TEXTURE_2D_ARRAY:
				if (layer == Texture::ALL_LAYERS) {
					glFramebufferTexture(GL_FRAMEBUFFER, point, id, level);
				} else {
					glFramebufferTextureLayer(GL_FRAMEBUFFER, point, id, level, static_cast<GLint>(layer));
				}
				break;
			case TextureType::TEXTURE_CUBEMAP:
				if (layer == Texture::ALL_LAYERS) {
					glFramebufferTexture(GL_FRAMEBUFFER, point, id, level);
				} else {
					glFramebufferTexture2D(GL_FRAMEBUFFER, point, GL_TEXTURE_CUBE_MAP_POSITIVE_X + layer, id, level);
				}
				break;
		}
	}

	class FrameBufferEditScope {
	private:
		GLint m_previousDraw = 0;
		GLint m_previousRead = 0;

	public:
		explicit FrameBufferEditScope(GLuint id) {
			glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &m_previousDraw);
			glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &m_previousRead);
			glBindFramebuffer(GL_FRAMEBUFFER, id);
		}

		~FrameBufferEditScope() {
			glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(m_previousDraw));
			glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(m_previousRead));
		}
	};

	static void UpdateDrawBuffers(const FrameBuffer& frameBuffer) {
		std::array<GLenum, COLOR_SLOTS> buffers{};
		GLsizei count = 0;
		GLenum readBuffer = GL_NONE;

		for (DWORD i = 0; i < COLOR_SLOTS; ++i) {
			if (frameBuffer.GetAttachment(static_cast<FBAttachment>(i))) {
				buffers[i] = GL_COLOR_ATTACHMENT0 + i;
				count = static_cast<GLsizei>(i + 1);
				if (readBuffer == GL_NONE) {
					readBuffer = buffers[i];
				}
			} else {
				buffers[i] = GL_NONE;
			}
		}

		if (count == 0) {
			glDrawBuffer(GL_NONE);
		} else {
			glDrawBuffers(count, buffers.data());
		}
		glReadBuffer(readBuffer);
	}

	FrameBuffer::FrameBuffer() : m_id(0), m_attachments{}, m_mips{}, m_layers{} {
		GLuint id = 0;
		glGenFramebuffers(1, &id);
		if (id == 0) {
			throw std::runtime_error("glGenFramebuffers failed (no OpenGL context?)");
		}
		m_id = id;
	}

	FrameBuffer::~FrameBuffer() {
		if (m_id != 0 && Gyros::HasContext()) {
			GLuint id = m_id;
			glDeleteFramebuffers(1, &id);
		}
	}

	FrameBuffer::FrameBuffer(FrameBuffer&& other) noexcept
		: m_id(std::exchange(other.m_id, 0)),
		m_attachments(std::move(other.m_attachments)),
		m_mips(other.m_mips),
		m_layers(other.m_layers) {
	}

	FrameBuffer& FrameBuffer::operator=(FrameBuffer&& other) noexcept {
		if (this != &other) {
			if (m_id != 0 && Gyros::HasContext()) {
				GLuint id = m_id;
				glDeleteFramebuffers(1, &id);
			}
			m_id = std::exchange(other.m_id, 0);
			m_attachments = std::move(other.m_attachments);
			m_mips = other.m_mips;
			m_layers = other.m_layers;
		}
		return *this;
	}

	void FrameBuffer::SetAttachment(FBAttachment attachment, shared_ptr<Texture> texture, DWORD mip, DWORD layer) {
		RequireUsable(m_id);
		if (!texture) {
			ClearAttachment(attachment);
			return;
		}
		if (texture->GetID() == 0) {
			throw std::invalid_argument("Cannot attach a Texture that was moved from");
		}
		if (mip >= texture->GetMipLevels()) {
			throw std::out_of_range("Mip level " + std::to_string(mip) + " does not exist on the attached texture (it has " + std::to_string(texture->GetMipLevels()) + ")");
		}
		if (layer != Texture::ALL_LAYERS && layer >= texture->GetDepth()) {
			throw std::out_of_range("Layer " + std::to_string(layer) + " does not exist on the attached texture (it has " + std::to_string(texture->GetDepth()) + ")");
		}
		if (texture->GetType() == TextureType::TEXTURE_2D) {
			layer = 0;
		}

		AttachKind kind = KindOf(texture->GetFormat());
		switch (attachment) {
			case FBAttachment::DEPTH:
				if (kind == AttachKind::Color) {
					throw std::invalid_argument("DEPTH attachment requires a depth or depth-stencil texture");
				}
				break;
			case FBAttachment::STENCIL:
			case FBAttachment::DEPTH_STENCIL:
				if (kind != AttachKind::DepthStencil) {
					throw std::invalid_argument("STENCIL and DEPTH_STENCIL attachments require a DEPTH_24_STENCIL_8 texture");
				}
				break;
			default:
				if (kind != AttachKind::Color) {
					throw std::invalid_argument("Color attachments require a color or integer texture");
				}
				break;
		}

		AttachPoint point = PointOf(attachment);
		FrameBufferEditScope scope(m_id);
		AttachTexture(point.point, *texture, mip, layer);
		for (DWORD slot = point.firstSlot; slot <= point.lastSlot; ++slot) {
			m_attachments[slot] = texture;
			m_mips[slot] = mip;
			m_layers[slot] = layer;
		}
		if (point.firstSlot < COLOR_SLOTS) {
			UpdateDrawBuffers(*this);
		}
	}

	void FrameBuffer::ClearAttachment(FBAttachment attachment) {
		RequireUsable(m_id);

		AttachPoint point = PointOf(attachment);
		FrameBufferEditScope scope(m_id);
		glFramebufferTexture(GL_FRAMEBUFFER, point.point, 0, 0);
		for (DWORD slot = point.firstSlot; slot <= point.lastSlot; ++slot) {
			m_attachments[slot].reset();
			m_mips[slot] = 0;
			m_layers[slot] = 0;
		}
		if (point.firstSlot < COLOR_SLOTS) {
			UpdateDrawBuffers(*this);
		}
	}

	shared_ptr<Texture> FrameBuffer::GetAttachment(FBAttachment attachment) const {
		AttachPoint point = PointOf(attachment);
		if (point.firstSlot != point.lastSlot && m_attachments[point.firstSlot] != m_attachments[point.lastSlot]) {
			return nullptr;
		}
		return m_attachments[point.firstSlot];
	}

	DWORD FrameBuffer::GetAttachmentMip(FBAttachment attachment) const {
		return GetAttachment(attachment) ? m_mips[PointOf(attachment).firstSlot] : 0;
	}

	DWORD FrameBuffer::GetAttachmentLayer(FBAttachment attachment) const {
		return GetAttachment(attachment) ? m_layers[PointOf(attachment).firstSlot] : 0;
	}

	void FrameBuffer::UpdateState(BlendMode blend) const {
		RequireUsable(m_id);
		if (HasMovedFromAttachment(m_attachments)) {
			throw std::logic_error("FrameBuffer has an attached Texture that was moved from; attach a valid texture first");
		}

		GLint bound = 0;
		glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &bound);
		if (static_cast<DWORD>(bound) != m_id) {
			throw std::logic_error("UpdateState() called on a framebuffer that is not bound; call Bind() first");
		}

		if (m_attachments[DEPTH_SLOT]) {
			glEnable(GL_DEPTH_TEST);
		} else {
			glDisable(GL_DEPTH_TEST);
		}

		if (m_attachments[STENCIL_SLOT]) {
			glEnable(GL_STENCIL_TEST);
		} else {
			glDisable(GL_STENCIL_TEST);
		}

		bool srgb = false;
		for (DWORD slot = 0; slot < COLOR_SLOTS; ++slot) {
			if (m_attachments[slot] && IsSRGB(m_attachments[slot]->GetFormat())) {
				srgb = true;
			}
		}
		if (srgb) {
			glEnable(GL_FRAMEBUFFER_SRGB);
		} else {
			glDisable(GL_FRAMEBUFFER_SRGB);
		}

		bool hasAttachment = false;
		DWORD width = 0;
		DWORD height = 0;
		for (DWORD slot = 0; slot < SLOT_COUNT; ++slot) {
			if (!m_attachments[slot]) {
				continue;
			}
			DWORD w = m_attachments[slot]->GetWidth(m_mips[slot]);
			DWORD h = m_attachments[slot]->GetHeight(m_mips[slot]);
			width = hasAttachment ? std::min(width, w) : w;
			height = hasAttachment ? std::min(height, h) : h;
			hasAttachment = true;
		}
		if (hasAttachment) {
			glViewport(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height));
		}

		ApplyBlendMode(blend);
	}

	void FrameBuffer::Bind(bool updateState, BlendMode blend) const {
		RequireUsable(m_id);
		glBindFramebuffer(GL_FRAMEBUFFER, m_id);
		if (updateState) {
			UpdateState(blend);
		}
	}

	bool FrameBuffer::IsComplete() const {
		RequireUsable(m_id);
		if (HasMovedFromAttachment(m_attachments)) {
			return false;
		}
		FrameBufferEditScope scope(m_id);
		return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
	}
}
