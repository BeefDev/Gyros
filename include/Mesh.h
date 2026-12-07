//Wrapper which contains a VBO, VAO, EBO

#pragma once

#include "common.h"

#include <vector>
#include <filesystem>

namespace Gyros {

	// type is an OpenGL type enum (GL_FLOAT, GL_INT, ...), amount is the component count (1-4),
	// offset is in bytes from the start of a vertex.
	struct VertexAttribute {
		DWORD type;
		DWORD amount;
		DWORD offset;
		bool enabled = true;
	};

	enum class GeometryType {
		POINTS, LINES, TRIANGLES
	};

	class VertexContainer {
	private:
		DWORD m_bufferID[3]; // VAO, VBO, EBO
		GeometryType m_geometryType;
		DWORD m_indicesAmount = 0;

	public:
		VertexContainer(GeometryType geometryType = GeometryType::TRIANGLES);
		~VertexContainer();

		VertexContainer(VertexContainer&& other) noexcept;
		VertexContainer& operator=(VertexContainer&& other) noexcept;

		GeometryType GetGeometryType() { return m_geometryType; }
		unsigned int GetIndicesAmount() { return m_indicesAmount; }

		void Bind();

		void UploadData(DWORD size, void* data);
		void UploadIndices(DWORD amount, DWORD* indices);
		void SetLayout(const std::vector<VertexAttribute>& layout);

		void Draw();

		static VertexContainer LoadMesh(const std::filesystem::path& filePath);
	};
}
