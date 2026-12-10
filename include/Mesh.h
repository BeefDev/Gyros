#pragma once

#include "common.h"

#include <vector>
#include <filesystem>

namespace Gyros {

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
		DWORD m_bufferID[3];
		GeometryType m_geometryType;
		DWORD m_indicesAmount = 0;
		DWORD m_attributeCount = 0;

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
		static VertexContainer CreateFullscreenTriangle();
		static VertexContainer CreateSphere(DWORD segments = 64, DWORD rings = 32);
	};
}
