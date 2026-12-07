#include "Gyros.h"
#include "Mesh.h"
#include "Shader.h"

#include <glm/gtc/matrix_transform.hpp>
#include <exception>
#include <iostream>

static void Run() {
	Gyros::Shader shader = Gyros::Shader::LoadShader("resources/shaders/simple");
	Gyros::VertexContainer cube = Gyros::VertexContainer::LoadMesh("resources/models/cube.obj");

	glm::mat4 model(1.0f);
	model = glm::translate(model, glm::vec3(0.0f, 0.0f, -1.0f));
	model = glm::rotate(model, glm::radians(30.0f), glm::vec3(0.0f, 1.0f, 0.0f));
	model = glm::rotate(model, glm::radians(20.0f), glm::vec3(1.0f, 0.0f, 0.0f));
	model = glm::scale(model, glm::vec3(1.5f));
	glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(model)));

	Gyros::FreeCamera& camera = Gyros::GetCamera();
	camera.position = glm::vec3(0.0f, 0.0f, 3.0f);

	while (!Gyros::ShouldClose()) {
		Gyros::StartFrame();

		shader.Use();
		shader.SetUniform("uModel", model);
		shader.SetUniform("uNormalMatrix", normalMatrix);
		shader.SetUniform("uView", camera.GetView());
		shader.SetUniform("uProjection", camera.GetProjection());

		cube.Bind();
		cube.Draw();

		Gyros::EndFrame();
	}
}

int main() {
	try {
		Gyros::Init(1280, 720, "Gyros");
	} catch (const std::exception& e) {
		std::cerr << e.what() << '\n';
		return 1;
	}

	int result = 0;
	try {
		Run();
	} catch (const std::exception& e) {
		std::cerr << e.what() << '\n';
		result = 1;
	}

	Gyros::Exit();
	return result;
}
