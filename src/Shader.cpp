#include "Shader.h"
#include "Gyros.h"
#include "Internal.h"

#include <glad/glad.h>
#include <glm/gtc/type_ptr.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace Gyros {

	static GLuint s_boundProgram = 0;

	void ResetBoundProgram() {
		s_boundProgram = 0;
	}

	static void DeleteProgram(GLuint program) {
		if (program == 0)
			return;
		if (program == s_boundProgram)
			s_boundProgram = 0;
		if (Gyros::HasContext())
			glDeleteProgram(program);
	}

	static std::string GetShaderLog(GLuint shader) {
		GLint length = 0;
		glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
		std::string log(static_cast<size_t>(length > 0 ? length : 1), '\0');
		glGetShaderInfoLog(shader, length, nullptr, log.data());
		return log;
	}

	static std::string GetProgramLog(GLuint program) {
		GLint length = 0;
		glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
		std::string log(static_cast<size_t>(length > 0 ? length : 1), '\0');
		glGetProgramInfoLog(program, length, nullptr, log.data());
		return log;
	}

	static GLuint CompileShader(GLenum type, const std::string& source, const char* stageName) {
		if (source.empty())
			throw std::invalid_argument(std::string(stageName) + " shader source is empty");

		GLuint shader = glCreateShader(type);
		if (shader == 0)
			throw std::runtime_error(std::string("glCreateShader failed for ") + stageName + " shader (no OpenGL context?)");

		const char* src = source.c_str();
		glShaderSource(shader, 1, &src, nullptr);
		glCompileShader(shader);

		GLint success = GL_FALSE;
		glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
		if (success != GL_TRUE) {
			std::string log = GetShaderLog(shader);
			glDeleteShader(shader);
			throw std::runtime_error(std::string(stageName) + " shader compilation failed:\n" + log);
		}

		return shader;
	}

	Shader::Shader(const std::string& vertexSrc, const std::string& fragmentSrc, const std::string& geometrySrc) : m_id(0) {
		struct Stage {
			GLenum type;
			const std::string* source;
			const char* name;
		};
		std::vector<Stage> stages = { { GL_VERTEX_SHADER, &vertexSrc, "Vertex" } };
		if (!geometrySrc.empty()) {
			stages.push_back({ GL_GEOMETRY_SHADER, &geometrySrc, "Geometry" });
		}
		stages.push_back({ GL_FRAGMENT_SHADER, &fragmentSrc, "Fragment" });

		std::vector<GLuint> shaders;
		auto deleteShaders = [&]() {
			for (GLuint shader : shaders) {
				glDeleteShader(shader);
			}
		};

		try {
			for (const Stage& stage : stages) {
				shaders.push_back(CompileShader(stage.type, *stage.source, stage.name));
			}
		} catch (...) {
			deleteShaders();
			throw;
		}

		GLuint program = glCreateProgram();
		if (program == 0) {
			deleteShaders();
			throw std::runtime_error("glCreateProgram failed (no OpenGL context?)");
		}

		for (GLuint shader : shaders) {
			glAttachShader(program, shader);
		}
		glLinkProgram(program);
		for (GLuint shader : shaders) {
			glDetachShader(program, shader);
		}
		deleteShaders();

		GLint success = GL_FALSE;
		glGetProgramiv(program, GL_LINK_STATUS, &success);
		if (success != GL_TRUE) {
			std::string log = GetProgramLog(program);
			glDeleteProgram(program);
			throw std::runtime_error("Shader program linking failed:\n" + log);
		}

		m_id = program;
	}

	static std::string ReadFile(const std::filesystem::path& path) {
		std::ifstream file(path, std::ios::binary);
		if (!file) {
			std::error_code error;
			std::filesystem::path absolute = std::filesystem::absolute(path, error);
			std::string reason = std::filesystem::exists(path, error) ? "file exists but could not be read" : "file not found";
			throw std::runtime_error("Failed to open shader file " + path.string() + " (" + reason + "; looked at " + absolute.string()
				+ ", working directory " + std::filesystem::current_path(error).string() + ")");
		}

		std::ostringstream contents;
		contents << file.rdbuf();
		return contents.str();
	}

	Shader Shader::LoadShader(const std::filesystem::path& sourcePath) {
		std::filesystem::path vertexPath = sourcePath;
		vertexPath += ".vert";
		std::filesystem::path fragmentPath = sourcePath;
		fragmentPath += ".frag";
		std::filesystem::path geometryPath = sourcePath;
		geometryPath += ".geom";

		try {
			std::error_code error;
			std::string geometry = std::filesystem::exists(geometryPath, error) ? ReadFile(geometryPath) : std::string();
			return Shader(ReadFile(vertexPath), ReadFile(fragmentPath), geometry);
		} catch (const std::exception& e) {
			throw std::runtime_error(sourcePath.string() + ": " + e.what());
		}
	}

	Shader::~Shader() {
		DeleteProgram(m_id);
	}

	Shader::Shader(Shader&& other) noexcept : m_id(std::exchange(other.m_id, 0)) {
	}

	Shader& Shader::operator=(Shader&& other) noexcept {
		if (this != &other) {
			DeleteProgram(m_id);
			m_id = std::exchange(other.m_id, 0);
		}
		return *this;
	}

	void Shader::Use() {
		glUseProgram(m_id);
		s_boundProgram = m_id;
	}

	static GLint Locate(GLuint program, const std::string& uniformID) {
		if (program == 0 || program != s_boundProgram)
			throw std::logic_error("SetUniform(\"" + uniformID + "\") called on a shader that is not bound; call Use() first");
		return glGetUniformLocation(program, uniformID.c_str());
	}

	void Shader::SetUniform(const std::string& uniformID, int value) {
		glUniform1i(Locate(m_id, uniformID), value);
	}

	void Shader::SetUniform(const std::string& uniformID, float value) {
		glUniform1f(Locate(m_id, uniformID), value);
	}

	void Shader::SetUniform(const std::string& uniformID, const glm::vec2& value) {
		glUniform2fv(Locate(m_id, uniformID), 1, glm::value_ptr(value));
	}

	void Shader::SetUniform(const std::string& uniformID, const glm::vec3& value) {
		glUniform3fv(Locate(m_id, uniformID), 1, glm::value_ptr(value));
	}

	void Shader::SetUniform(const std::string& uniformID, const glm::vec4& value) {
		glUniform4fv(Locate(m_id, uniformID), 1, glm::value_ptr(value));
	}

	void Shader::SetUniform(const std::string& uniformID, const glm::mat3& value) {
		glUniformMatrix3fv(Locate(m_id, uniformID), 1, GL_FALSE, glm::value_ptr(value));
	}

	void Shader::SetUniform(const std::string& uniformID, const glm::mat4& value) {
		glUniformMatrix4fv(Locate(m_id, uniformID), 1, GL_FALSE, glm::value_ptr(value));
	}

	void Shader::SetUniform(const std::string& uniformID, std::span<const float> values) {
		glUniform1fv(Locate(m_id, uniformID), static_cast<GLsizei>(values.size()), values.data());
	}

	void Shader::SetUniform(const std::string& uniformID, std::span<const glm::mat4> values) {
		if (values.empty()) {
			throw std::invalid_argument("SetUniform(\"" + uniformID + "\") called with an empty matrix array");
		}
		glUniformMatrix4fv(Locate(m_id, uniformID), static_cast<GLsizei>(values.size()), GL_FALSE, glm::value_ptr(values.front()));
	}
}
