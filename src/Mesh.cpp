#include "Mesh.h"
#include "Gyros.h"
#include "Internal.h"

#include <glad/glad.h>
#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>

namespace Gyros {

	enum BufferSlot { VAO, VBO, EBO };

	static GLuint s_boundVAO = 0;

	static void RequireBound(GLuint vao, const char* function) {
		if (vao == 0 || vao != s_boundVAO)
			throw std::logic_error(std::string("VertexContainer::") + function + " called on a container that is not bound; call Bind() first");
	}

	void ResetBoundVAO() {
		s_boundVAO = 0;
	}

	static void DeleteBuffers(DWORD (&ids)[3]) {
		if (ids[VAO] != 0 && ids[VAO] == s_boundVAO)
			s_boundVAO = 0;

		if (Gyros::HasContext()) {
			if (ids[VAO] != 0)
				glDeleteVertexArrays(1, &ids[VAO]);
			if (ids[VBO] != 0)
				glDeleteBuffers(1, &ids[VBO]);
			if (ids[EBO] != 0)
				glDeleteBuffers(1, &ids[EBO]);
		}
		ids[VAO] = ids[VBO] = ids[EBO] = 0;
	}

	static GLsizei TypeSize(DWORD type) {
		switch (type) {
		case GL_BYTE:
		case GL_UNSIGNED_BYTE:  return 1;
		case GL_SHORT:
		case GL_UNSIGNED_SHORT:
		case GL_HALF_FLOAT:     return 2;
		case GL_INT:
		case GL_UNSIGNED_INT:
		case GL_FLOAT:          return 4;
		case GL_DOUBLE:         return 8;
		default:
			throw std::invalid_argument("VertexAttribute has unsupported type " + std::to_string(type));
		}
	}

	static bool IsFloatType(DWORD type) {
		return type == GL_FLOAT || type == GL_HALF_FLOAT || type == GL_DOUBLE;
	}

	static GLenum ToGLMode(GeometryType type) {
		switch (type) {
		case GeometryType::POINTS: return GL_POINTS;
		case GeometryType::LINES:  return GL_LINES;
		default:                   return GL_TRIANGLES;
		}
	}

	VertexContainer::VertexContainer(GeometryType geometryType) : m_bufferID{ 0, 0, 0 }, m_geometryType(geometryType) {
		glGenVertexArrays(1, &m_bufferID[VAO]);
		glGenBuffers(2, &m_bufferID[VBO]);

		if (m_bufferID[VAO] == 0 || m_bufferID[VBO] == 0 || m_bufferID[EBO] == 0) {
			DeleteBuffers(m_bufferID);
			throw std::runtime_error("Failed to create VAO/VBO/EBO (no OpenGL context?)");
		}
	}

	VertexContainer::~VertexContainer() {
		DeleteBuffers(m_bufferID);
	}

	VertexContainer::VertexContainer(VertexContainer&& other) noexcept
		: m_bufferID{ std::exchange(other.m_bufferID[VAO], 0), std::exchange(other.m_bufferID[VBO], 0), std::exchange(other.m_bufferID[EBO], 0) },
		  m_geometryType(other.m_geometryType),
		  m_indicesAmount(std::exchange(other.m_indicesAmount, 0)),
		  m_attributeCount(std::exchange(other.m_attributeCount, 0)) {
	}

	VertexContainer& VertexContainer::operator=(VertexContainer&& other) noexcept {
		if (this != &other) {
			DeleteBuffers(m_bufferID);
			for (int i = 0; i < 3; i++)
				m_bufferID[i] = std::exchange(other.m_bufferID[i], 0);
			m_geometryType = other.m_geometryType;
			m_indicesAmount = std::exchange(other.m_indicesAmount, 0);
			m_attributeCount = std::exchange(other.m_attributeCount, 0);
		}
		return *this;
	}

	void VertexContainer::Bind() {
		glBindVertexArray(m_bufferID[VAO]);
		s_boundVAO = m_bufferID[VAO];
	}

	void VertexContainer::UploadData(DWORD size, void* data) {
		RequireBound(m_bufferID[VAO], "UploadData");
		if (size == 0)
			throw std::invalid_argument("VertexContainer::UploadData: size must be non-zero");

		glBindBuffer(GL_ARRAY_BUFFER, m_bufferID[VBO]);
		glBufferData(GL_ARRAY_BUFFER, size, data, GL_STATIC_DRAW);
	}

	void VertexContainer::UploadIndices(DWORD amount, DWORD* indices) {
		RequireBound(m_bufferID[VAO], "UploadIndices");
		if (amount == 0 || !indices)
			throw std::invalid_argument("VertexContainer::UploadIndices: indices must be non-empty");

		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_bufferID[EBO]);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(amount) * sizeof(DWORD), indices, GL_STATIC_DRAW);
		m_indicesAmount = amount;
	}

	void VertexContainer::SetLayout(const std::vector<VertexAttribute>& layout) {
		RequireBound(m_bufferID[VAO], "SetLayout");
		if (layout.empty())
			throw std::invalid_argument("VertexContainer::SetLayout: layout is empty");

		GLint maxAttributes = 0;
		glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &maxAttributes);
		if (layout.size() > static_cast<size_t>(maxAttributes))
			throw std::invalid_argument("VertexContainer::SetLayout: layout has " + std::to_string(layout.size()) + " attributes but the maximum is " + std::to_string(maxAttributes));

		GLsizei stride = 0;
		for (const VertexAttribute& attribute : layout) {
			if (attribute.amount < 1 || attribute.amount > 4)
				throw std::invalid_argument("VertexAttribute amount must be between 1 and 4, got " + std::to_string(attribute.amount));
			stride = std::max(stride, static_cast<GLsizei>(attribute.offset) + TypeSize(attribute.type) * static_cast<GLsizei>(attribute.amount));
		}

		glBindBuffer(GL_ARRAY_BUFFER, m_bufferID[VBO]);

		for (GLuint i = 0; i < layout.size(); i++) {
			const VertexAttribute& attribute = layout[i];
			const void* offset = reinterpret_cast<const void*>(static_cast<uintptr_t>(attribute.offset));

			if (IsFloatType(attribute.type))
				glVertexAttribPointer(i, attribute.amount, attribute.type, GL_FALSE, stride, offset);
			else
				glVertexAttribIPointer(i, attribute.amount, attribute.type, stride, offset);

			if (attribute.enabled)
				glEnableVertexAttribArray(i);
			else
				glDisableVertexAttribArray(i);
		}

		for (GLuint i = static_cast<GLuint>(layout.size()); i < m_attributeCount; i++)
			glDisableVertexAttribArray(i);
		m_attributeCount = static_cast<DWORD>(layout.size());
	}

	void VertexContainer::Draw() {
		RequireBound(m_bufferID[VAO], "Draw");
		if (m_indicesAmount == 0)
			throw std::logic_error("VertexContainer::Draw called before UploadIndices");

		glDrawElements(ToGLMode(m_geometryType), static_cast<GLsizei>(m_indicesAmount), GL_UNSIGNED_INT, nullptr);
	}

	VertexContainer VertexContainer::CreateFullscreenTriangle() {
		std::vector<float> positions = { -1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f };
		std::vector<DWORD> indices = { 0, 1, 2 };

		VertexContainer triangle(GeometryType::TRIANGLES);
		triangle.Bind();
		triangle.UploadData(static_cast<DWORD>(positions.size() * sizeof(float)), positions.data());
		triangle.UploadIndices(static_cast<DWORD>(indices.size()), indices.data());
		triangle.SetLayout({ { GL_FLOAT, 2, 0 } });
		return triangle;
	}
}
