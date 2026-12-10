#include "Bloom.h"
#include "Cubemap.h"
#include "FrameBuffer.h"
#include "Gyros.h"
#include "IBL.h"
#include "Mesh.h"
#include "Shader.h"

#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <exception>
#include <filesystem>
#include <iostream>
#include <stdexcept>

static const std::filesystem::path RESOURCES = std::filesystem::path(GYROS_RESOURCE_ROOT) / "resources";

static constexpr int GRID_SIZE = 7;
static constexpr float GRID_SPACING = 2.5f;
static constexpr Gyros::DWORD PREFILTER_MIPS = 5;
static constexpr float BLOOM_STRENGTH = 0.04f;

static glm::vec3 Hue(float hue) {
	float r = std::abs(hue * 6.0f - 3.0f) - 1.0f;
	float g = 2.0f - std::abs(hue * 6.0f - 2.0f);
	float b = 2.0f - std::abs(hue * 6.0f - 4.0f);
	return glm::clamp(glm::vec3(r, g, b), 0.0f, 1.0f);
}

static void Run() {
	Gyros::Shader skyShader = Gyros::Shader::LoadShader(RESOURCES / "shaders/skybox");
	Gyros::Shader pbrShader = Gyros::Shader::LoadShader(RESOURCES / "shaders/pbr");
	Gyros::Shader tonemapShader = Gyros::Shader::LoadShader(RESOURCES / "shaders/tonemap");

	Gyros::VertexContainer cube = Gyros::VertexContainer::LoadMesh(RESOURCES / "models/cube.obj");
	Gyros::VertexContainer sphere = Gyros::VertexContainer::CreateSphere();
	Gyros::VertexContainer screenTriangle = Gyros::VertexContainer::CreateFullscreenTriangle();

	Gyros::Texture sky = Gyros::LoadEquirectangularCubemap(RESOURCES / "environments/env.hdr");
	Gyros::Texture irradiance = Gyros::GenerateIrradianceMap(sky);
	Gyros::Texture prefiltered = Gyros::GeneratePrefilteredMap(sky, 128, PREFILTER_MIPS);
	Gyros::Texture brdfLUT = Gyros::GenerateBRDFLUT();

	Gyros::FrameBuffer hdr;
	Gyros::shared_ptr<Gyros::Texture> hdrColor;
	auto createTargets = [&](Gyros::DWORD width, Gyros::DWORD height) {
		hdrColor = Gyros::make_shared<Gyros::Texture>(Gyros::TextureType::TEXTURE_2D, Gyros::RenderTargetFormat::RGBA_16F, width, height);
		hdr.SetAttachment(Gyros::FBAttachment::COLOR_0, hdrColor);
		hdr.SetAttachment(Gyros::FBAttachment::DEPTH,
			Gyros::make_shared<Gyros::Texture>(Gyros::TextureType::TEXTURE_2D, Gyros::RenderTargetFormat::DEPTH_24, width, height));
		if (!hdr.IsComplete()) {
			throw std::runtime_error("HDR framebuffer is incomplete");
		}
	};

	glm::ivec2 screenSize = glm::max(Gyros::GetFramebufferSize(), glm::ivec2(1));
	createTargets(static_cast<Gyros::DWORD>(screenSize.x), static_cast<Gyros::DWORD>(screenSize.y));
	Gyros::Bloom bloom(hdrColor->GetWidth(), hdrColor->GetHeight());

	Gyros::FreeCamera& camera = Gyros::GetCamera();
	camera.position = glm::vec3(0.0f, 0.0f, 21.0f);

	float gridOffsetX = (GRID_SIZE - 1) * GRID_SPACING * 0.5f;
	float gridOffsetY = GRID_SIZE * GRID_SPACING * 0.5f;

	while (!Gyros::ShouldClose()) {
		Gyros::StartFrame();

		glm::ivec2 size = Gyros::GetFramebufferSize();
		if (size.x <= 0 || size.y <= 0) {
			Gyros::EndFrame();
			continue;
		}
		if (static_cast<Gyros::DWORD>(size.x) != hdrColor->GetWidth() || static_cast<Gyros::DWORD>(size.y) != hdrColor->GetHeight()) {
			createTargets(static_cast<Gyros::DWORD>(size.x), static_cast<Gyros::DWORD>(size.y));
			bloom.Resize(static_cast<Gyros::DWORD>(size.x), static_cast<Gyros::DWORD>(size.y));
		}

		hdr.Bind(true);
		glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

		glm::mat4 view = camera.GetView();
		glm::mat4 projection = camera.GetProjection();

		glDepthMask(GL_FALSE);
		skyShader.Use();
		skyShader.SetUniform("cameraView", view);
		skyShader.SetUniform("cameraProjection", projection);
		sky.Bind(0);
		cube.Bind();
		cube.Draw();
		glDepthMask(GL_TRUE);

		pbrShader.Use();
		pbrShader.SetUniform("cameraView", view);
		pbrShader.SetUniform("cameraProjection", projection);
		pbrShader.SetUniform("cameraPosition", camera.position);
		pbrShader.SetUniform("ao", 1.0f);
		pbrShader.SetUniform("prefilteredMaxLod", static_cast<float>(PREFILTER_MIPS - 1));
		pbrShader.SetUniform("normalMatrix", glm::mat3(1.0f));
		irradiance.Bind(0);
		prefiltered.Bind(1);
		brdfLUT.Bind(2);
		sphere.Bind();

		pbrShader.SetUniform("baseColor", glm::vec3(0.9f, 0.6f, 0.3f));
		pbrShader.SetUniform("emission", glm::vec3(0.0f));
		for (int row = 0; row < GRID_SIZE; ++row) {
			float metallic = static_cast<float>(row) / static_cast<float>(GRID_SIZE - 1);
			for (int column = 0; column < GRID_SIZE; ++column) {
				float roughness = glm::mix(0.05f, 1.0f, static_cast<float>(column) / static_cast<float>(GRID_SIZE - 1));
				glm::vec3 position(column * GRID_SPACING - gridOffsetX, gridOffsetY - row * GRID_SPACING, 0.0f);

				pbrShader.SetUniform("model", glm::translate(glm::mat4(1.0f), position));
				pbrShader.SetUniform("metallic", metallic);
				pbrShader.SetUniform("roughness", roughness);
				sphere.Draw();
			}
		}

		pbrShader.SetUniform("baseColor", glm::vec3(0.05f));
		pbrShader.SetUniform("metallic", 0.0f);
		pbrShader.SetUniform("roughness", 0.5f);
		for (int column = 0; column < GRID_SIZE; ++column) {
			float intensity = 10*static_cast<float>(1 << column);
			glm::vec3 position(column * GRID_SPACING - gridOffsetX, gridOffsetY - GRID_SIZE * GRID_SPACING, 0.0f);

			pbrShader.SetUniform("model", glm::translate(glm::mat4(1.0f), position));
			pbrShader.SetUniform("emission", Hue(static_cast<float>(column) / static_cast<float>(GRID_SIZE)) * intensity);
			sphere.Draw();
		}

		Gyros::Texture& bloomTexture = bloom.Apply(*hdrColor);

		Gyros::BindScreen(false);
		tonemapShader.Use();
		tonemapShader.SetUniform("exposure", 1.0f);
		tonemapShader.SetUniform("bloomStrength", BLOOM_STRENGTH);
		hdrColor->Bind(0);
		bloomTexture.Bind(1);
		screenTriangle.Bind();
		screenTriangle.Draw();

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
