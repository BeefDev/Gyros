#pragma once

#include "common.h"

#include <glm/glm.hpp>
#include <string>
#include <filesystem>

namespace Gyros {

	class Shader {
	private:
		DWORD m_id;

	public:
		Shader(const std::string& vertexSrc, const std::string& fragmentSrc);
		~Shader();

		Shader(Shader&& other) noexcept;
		Shader& operator=(Shader&& other) noexcept;

		void Use();

		void SetUniform(const std::string& uniformID, int value);
		void SetUniform(const std::string& uniformID, float value);
		void SetUniform(const std::string& uniformID, const glm::vec2& value);
		void SetUniform(const std::string& uniformID, const glm::vec3& value);
		void SetUniform(const std::string& uniformID, const glm::vec4& value);
		void SetUniform(const std::string& uniformID, const glm::mat3& value);
		void SetUniform(const std::string& uniformID, const glm::mat4& value);

		static Shader LoadShader(const std::filesystem::path& sourcePath);
	};
}