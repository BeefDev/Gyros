#include "AssetRegistry.h"
#include "Bloom.h"
#include "CascadedShadowMap.h"
#include "Console.h"
#include "DebugCommands.h"
#include "ECS.h"
#include "FrameBuffer.h"
#include "Gyros.h"
#include "Loaders.h"
#include "Mesh.h"
#include "PointShadowMap.h"
#include "Shader.h"
#include "Scene.h"
#include "SpotShadowMap.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <filesystem>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

static const std::filesystem::path RESOURCES = std::filesystem::path(GYROS_RESOURCE_ROOT) / "resources";
static const std::filesystem::path DEMO_SCENE = RESOURCES / "scenes/demo.gysc";

static constexpr float BLOOM_STRENGTH = 0.04f;
static constexpr Gyros::DWORD SHADOW_MAP_SLOT = 3;
static constexpr Gyros::DWORD POINT_SHADOW_MAP_SLOT = 4;
static constexpr Gyros::DWORD SPOT_SHADOW_MAP_SLOT = 5;

static const float CAMERA_FOV = glm::radians(60.0f);
static constexpr float CAMERA_NEAR = 0.1f;
static constexpr float CAMERA_FAR = 100.0f;
static constexpr float CAMERA_MOVE_SPEED = 5.0f;
static constexpr float CAMERA_LOOK_SENSITIVITY = 0.002f;
static const float CAMERA_MAX_PITCH = glm::radians(89.0f);

static bool s_debugCascades = false;
static Gyros::ECS* s_ecs = nullptr;
static Gyros::UUID ACTIVE_CAMERA = Gyros::UUID(0);

enum MoveKey { MOVE_FORWARD, MOVE_LEFT, MOVE_BACK, MOVE_RIGHT, MOVE_UP, MOVE_DOWN, MOVE_KEY_COUNT };
static bool s_moveKeys[MOVE_KEY_COUNT] = {};
static bool s_lookButtons[2] = {};
static bool s_firstMouseMove = true;
static glm::vec2 s_lastCursor(0.0f);

static constexpr Gyros::DWORD COLOR_TEXTURE_SLOT = 6;
static constexpr Gyros::DWORD METALLIC_TEXTURE_SLOT = 7;
static constexpr Gyros::DWORD ROUGHNESS_TEXTURE_SLOT = 8;
static constexpr Gyros::DWORD EMISSION_TEXTURE_SLOT = 9;

static bool DebugKeyHandler(Gyros::Event& event) {
	if (event.type != Gyros::KEY_USE_EVENT) {
		return false;
	}
	Gyros::KeyUsePayload key;
	std::memcpy(&key, event.payload, sizeof(key));
	if (key.keyCode != GLFW_KEY_C) {
		return false;
	}
	if (key.action == GLFW_PRESS) {
		s_debugCascades = !s_debugCascades;
	}
	return true;
}

static Gyros::TransformComponent* ActiveCameraTransform() {
	return s_ecs ? reinterpret_cast<Gyros::TransformComponent*>(s_ecs->GetComponent(ACTIVE_CAMERA, Gyros::TRANSFORM_COMPONENT)) : nullptr;
}

static bool IsCameraLooking() {
	return s_lookButtons[0] || s_lookButtons[1];
}

static bool CameraEventHandler(Gyros::Event& event) {
	switch (event.type) {
		case Gyros::MOUSE_BUTTON_USE_EVENT: {
			Gyros::MouseButtonUsePayload button;
			std::memcpy(&button, event.payload, sizeof(button));
			int index;
			switch (button.button) {
				case GLFW_MOUSE_BUTTON_LEFT: index = 0; break;
				case GLFW_MOUSE_BUTTON_RIGHT: index = 1; break;
				default: return false;
			}
			bool wasLooking = IsCameraLooking();
			s_lookButtons[index] = button.action == GLFW_PRESS;
			bool looking = IsCameraLooking();
			if (looking != wasLooking) {
				s_firstMouseMove = true;
				Gyros::SetCursorCaptured(looking);
			}
			return true;
		}
		case Gyros::MOUSE_MOVE_EVENT: {
			Gyros::MouseMovePayload move;
			std::memcpy(&move, event.payload, sizeof(move));
			glm::vec2 cursor(move.x, move.y);
			if (!IsCameraLooking()) {
				return false;
			}
			Gyros::TransformComponent* transform = ActiveCameraTransform();
			if (transform && !s_firstMouseMove) {
				glm::vec2 delta = cursor - s_lastCursor;
				glm::vec3 forward = -transform->orientation[2];
				float yaw = std::atan2(-forward.x, -forward.z) - delta.x * CAMERA_LOOK_SENSITIVITY;
				float pitch = glm::clamp(std::asin(glm::clamp(forward.y, -1.0f, 1.0f)) - delta.y * CAMERA_LOOK_SENSITIVITY, -CAMERA_MAX_PITCH, CAMERA_MAX_PITCH);
				glm::mat4 rotation = glm::rotate(glm::mat4(1.0f), yaw, glm::vec3(0.0f, 1.0f, 0.0f));
				rotation = glm::rotate(rotation, pitch, glm::vec3(1.0f, 0.0f, 0.0f));
				transform->orientation = glm::mat3(rotation);
			}
			s_firstMouseMove = false;
			s_lastCursor = cursor;
			return true;
		}
		case Gyros::KEY_USE_EVENT: {
			Gyros::KeyUsePayload key;
			std::memcpy(&key, event.payload, sizeof(key));
			int index;
			switch (key.keyCode) {
				case GLFW_KEY_W: index = MOVE_FORWARD; break;
				case GLFW_KEY_A: index = MOVE_LEFT; break;
				case GLFW_KEY_S: index = MOVE_BACK; break;
				case GLFW_KEY_D: index = MOVE_RIGHT; break;
				case GLFW_KEY_SPACE: index = MOVE_UP; break;
				case GLFW_KEY_LEFT_SHIFT: index = MOVE_DOWN; break;
				default: return false;
			}
			if (key.action != GLFW_REPEAT) {
				s_moveKeys[index] = key.action == GLFW_PRESS;
			}
			return true;
		}
		default:
			return false;
	}
}

static void MoveActiveCamera(float deltaTime) {
	Gyros::TransformComponent* transform = ActiveCameraTransform();
	if (!transform) {
		return;
	}
	glm::vec3 direction(0.0f);
	if (s_moveKeys[MOVE_FORWARD]) direction -= transform->orientation[2];
	if (s_moveKeys[MOVE_LEFT]) direction -= transform->orientation[0];
	if (s_moveKeys[MOVE_BACK]) direction += transform->orientation[2];
	if (s_moveKeys[MOVE_RIGHT]) direction += transform->orientation[0];
	if (s_moveKeys[MOVE_UP]) direction += glm::vec3(0.0f, 1.0f, 0.0f);
	if (s_moveKeys[MOVE_DOWN]) direction -= glm::vec3(0.0f, 1.0f, 0.0f);
	if (glm::dot(direction, direction) > 0.0f) {
		transform->pos += glm::normalize(direction) * CAMERA_MOVE_SPEED * deltaTime;
	}
}

static glm::mat4 ViewMatrix(const Gyros::TransformComponent& transform) {
	glm::mat3 inverseRotation = glm::transpose(transform.orientation);
	glm::mat4 view(inverseRotation);
	view[3] = glm::vec4(-(inverseRotation * transform.pos), 1.0f);
	return view;
}

static glm::mat4 ModelMatrix(const Gyros::TransformComponent& transform) {
	glm::mat4 model = glm::scale(glm::mat4(transform.orientation), transform.scale);
	model[3] = glm::vec4(transform.pos, 1.0f);
	return model;
}

static std::string FormatFloat(float value) {
	std::ostringstream stream;
	stream << value;
	return stream.str();
}

static void Run() {
	Gyros::Console::Load(RESOURCES / "fonts/JetBrainsMono-Regular.ttf", RESOURCES / "shaders/console");
	Gyros::Shader skyShader = Gyros::Shader::LoadShader(RESOURCES / "shaders/skybox");
	Gyros::Shader pbrShader = Gyros::Shader::LoadShader(RESOURCES / "shaders/pbr");
	Gyros::Shader tonemapShader = Gyros::Shader::LoadShader(RESOURCES / "shaders/tonemap");


	Gyros::AssetRegistry assets;

	Gyros::Texture whiteTexture(Gyros::TextureType::TEXTURE_2D, Gyros::RenderTargetFormat::RGBA_8, 1, 1);
	const Gyros::BYTE whitePixel[4] = { 255, 255, 255, 255 };
	whiteTexture.UploadData(Gyros::ImageFormat::RGBA, whitePixel, sizeof(whitePixel));
	auto materialTexture = [&](Gyros::UUID id) -> Gyros::Texture& {
		return assets.HasTexture(id) ? assets.GetTexture(id) : whiteTexture;
	};
	Gyros::Texture blackCubemap(Gyros::TextureType::TEXTURE_CUBEMAP, Gyros::RenderTargetFormat::RGBA_16F, 1, 1, 6);
	const float blackFaces[6 * 4] = {};
	blackCubemap.UploadDataFloat(Gyros::ImageFormat::RGBA, blackFaces, sizeof(blackFaces), 0, Gyros::Texture::ALL_LAYERS);
	Gyros::VertexContainer screenTriangle = Gyros::VertexContainer::CreateFullscreenTriangle();

	Gyros::ECS ecs;

	Gyros::CascadedShadowMap shadows(RESOURCES / "shaders/cascaded_sm");
	Gyros::PointShadowMap pointShadows(RESOURCES / "shaders/point_sm");
	Gyros::SpotShadowMap spotShadows(RESOURCES / "shaders/spot_sm");

	float exposure = 1.0f;
	float gamma = 2.2f;

	Gyros::Console::RegisterCommand("exp", "set exposure (> 0)", [&](float value) {
		if (value <= 0.0f) {
			return false;
		}
		exposure = value;
		Gyros::Console::Print("exposure = " + FormatFloat(exposure));
		return true;
	});
	Gyros::Console::RegisterCommand("gamma", "set display gamma (> 0, default 2.2)", [&](float value) {
		if (value <= 0.0f) {
			return false;
		}
		gamma = value;
		Gyros::Console::Print("gamma = " + FormatFloat(gamma));
		return true;
	});
	Gyros::GetEventDispatcher().PushHandlerBack(CameraEventHandler);
	Gyros::GetEventDispatcher().PushHandlerBack(DebugKeyHandler);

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

	s_ecs = &ecs;
	auto updateLenses = [&](float aspectRatio) {
		for (auto& [entity, component] : ecs.GetComponents(Gyros::LENS_COMPONENT).components) {
			reinterpret_cast<Gyros::LensComponent*>(component.payload)->projection = glm::perspective(CAMERA_FOV, aspectRatio, CAMERA_NEAR, CAMERA_FAR);
		}
	};

	auto findAsset = [&](const std::filesystem::path& path) -> std::optional<Gyros::UUID> {
		for (const auto& [id, params] : assets.GetLoadParams()) {
			if (params.path.lexically_normal() == path.lexically_normal()) {
				return id;
			}
		}
		return std::nullopt;
	};
	auto useCamera = [&](Gyros::UUID camera) {
		if (!ecs.HasComponent(camera, Gyros::TRANSFORM_COMPONENT) || !ecs.HasComponent(camera, Gyros::LENS_COMPONENT)) {
			camera = Gyros::UUID(0);
			for (const auto& [entity, component] : ecs.GetComponents(Gyros::LENS_COMPONENT).components) {
				if (ecs.HasComponent(entity, Gyros::TRANSFORM_COMPONENT)) {
					camera = entity;
					break;
				}
			}
		}
		if (camera == Gyros::UUID(0)) {
			camera = Gyros::UUID();
			Gyros::TransformComponent transform{ glm::vec3(0.0f), glm::mat3(1.0f), glm::vec3(1.0f) };
			Gyros::LensComponent lens{ glm::mat4(1.0f) };
			Gyros::NameComponent name = Gyros::MakeNameComponent("camera");
			ecs.AddComponent(camera, Gyros::TRANSFORM_COMPONENT, &transform, sizeof(transform));
			ecs.AddComponent(camera, Gyros::LENS_COMPONENT, &lens, sizeof(lens));
			ecs.AddComponent(camera, Gyros::NAME_COMPONENT, &name, sizeof(name));
			Gyros::Console::Print("The scene has no camera; spawned 'camera' at the origin");
		}
		ACTIVE_CAMERA = camera;
		glm::ivec2 size = glm::max(Gyros::GetFramebufferSize(), glm::ivec2(1));
		updateLenses(static_cast<float>(size.x) / static_cast<float>(size.y));
	};
	auto loadScene = [&]() {
		useCamera(Gyros::LoadScene(DEMO_SCENE, ecs, assets, RESOURCES));
	};
	try {
		loadScene();
	} catch (const std::exception& e) {
		Gyros::Console::Print(std::string("Could not load the demo scene: ") + e.what());
		useCamera(Gyros::UUID(0));
	}

	const std::filesystem::path skyboxMeshPath = RESOURCES / "models/cube.obj";
	const std::filesystem::path brdfPath = RESOURCES / "environments/BRDF.png";
	std::optional<Gyros::UUID> skyboxMesh = findAsset(skyboxMeshPath);
	Gyros::UUID cubeModel = skyboxMesh ? *skyboxMesh : Gyros::LoadMesh(assets, skyboxMeshPath);
	std::optional<Gyros::UUID> brdfAsset = findAsset(brdfPath);
	Gyros::UUID brdfLUT = brdfAsset ? *brdfAsset : Gyros::LoadTexture(assets, brdfPath, false, false);

	Gyros::RegisterDebugCommands(ecs, assets, [&](Gyros::UUID entity) {
		return ecs.HasComponent(entity, Gyros::ENVIRONMENT_COMPONENT) || ecs.HasComponent(entity, Gyros::LENS_COMPONENT);
	});
	Gyros::Console::RegisterCommand("othercam", "switch to the next camera (entity with a lens)", [&]() {
		std::vector<Gyros::UUID> cameras;
		for (const auto& [entity, component] : ecs.GetComponents(Gyros::LENS_COMPONENT).components) {
			if (ecs.HasComponent(entity, Gyros::TRANSFORM_COMPONENT)) {
				cameras.push_back(entity);
			}
		}
		if (cameras.empty()) {
			Gyros::Console::Print("There are no cameras");
			return true;
		}
		std::sort(cameras.begin(), cameras.end(), [](Gyros::UUID a, Gyros::UUID b) { return a.GetValue() < b.GetValue(); });
		auto current = std::find(cameras.begin(), cameras.end(), ACTIVE_CAMERA);
		ACTIVE_CAMERA = current == cameras.end() || current + 1 == cameras.end() ? cameras.front() : *(current + 1);
		Gyros::Console::Print("active camera = #" + std::to_string(std::distance(cameras.begin(), std::find(cameras.begin(), cameras.end(), ACTIVE_CAMERA)) + 1) + " of " + std::to_string(cameras.size()));
		return true;
	});
	Gyros::Console::RegisterCommand("savescene", "save the scene to resources/scenes/demo.gysc", [&]() {
		Gyros::SaveScene(DEMO_SCENE, ecs, assets, ACTIVE_CAMERA, RESOURCES);
		Gyros::Console::Print("scene saved to " + DEMO_SCENE.string());
		return true;
	});
	Gyros::Console::RegisterCommand("loadscene", "load the scene from resources/scenes/demo.gysc", [&]() {
		loadScene();
		Gyros::Console::Print("scene loaded from " + DEMO_SCENE.string());
		return true;
	});

	auto forEachModel = [&](auto&& draw) {
		for (auto& [entity, component] : ecs.GetComponents(Gyros::MODEL_COMPONENT).components) {
			if (entity == ACTIVE_CAMERA) {
				continue;
			}
			auto* transform = reinterpret_cast<Gyros::TransformComponent*>(ecs.GetComponent(entity, Gyros::TRANSFORM_COMPONENT));
			if (!transform) {
				continue;
			}
			auto* model = reinterpret_cast<Gyros::ModelComponent*>(component.payload);
			if (!assets.HasModel(model->modelID)) {
				continue;
			}
			draw(entity, *model, ModelMatrix(*transform));
		}
	};
	auto drawShadowCasters = [&](auto& shadowMap) {
		forEachModel([&](Gyros::UUID, const Gyros::ModelComponent& model, const glm::mat4& matrix) {
			if (!model.castsShadow) {
				return;
			}
			Gyros::VertexContainer& mesh = assets.GetModel(model.modelID);
			shadowMap.SetModel(matrix);
			mesh.Bind();
			mesh.Draw();
		});
	};

	while (!Gyros::ShouldClose()) {
		Gyros::StartFrame();
		MoveActiveCamera(Gyros::GetFrameTime());

		glm::ivec2 size = Gyros::GetFramebufferSize();
		if (size.x <= 0 || size.y <= 0) {
			Gyros::EndFrame();
			continue;
		}
		if (static_cast<Gyros::DWORD>(size.x) != hdrColor->GetWidth() || static_cast<Gyros::DWORD>(size.y) != hdrColor->GetHeight()) {
			createTargets(static_cast<Gyros::DWORD>(size.x), static_cast<Gyros::DWORD>(size.y));
			bloom.Resize(static_cast<Gyros::DWORD>(size.x), static_cast<Gyros::DWORD>(size.y));
			updateLenses(static_cast<float>(size.x) / static_cast<float>(size.y));
		}

		auto* cameraTransform = reinterpret_cast<Gyros::TransformComponent*>(ecs.GetComponent(ACTIVE_CAMERA, Gyros::TRANSFORM_COMPONENT));
		auto* cameraLens = reinterpret_cast<Gyros::LensComponent*>(ecs.GetComponent(ACTIVE_CAMERA, Gyros::LENS_COMPONENT));
		if (!cameraTransform || !cameraLens) {
			throw std::runtime_error("The active camera needs a transform and a lens component");
		}
		glm::mat4 view = ViewMatrix(*cameraTransform);
		glm::mat4 projection = cameraLens->projection;

		auto& environments = ecs.GetComponents(Gyros::ENVIRONMENT_COMPONENT).components;
		Gyros::EnvironmentComponent* env = environments.empty() ? nullptr : reinterpret_cast<Gyros::EnvironmentComponent*>(environments.begin()->second.payload);

		if (env) {
			shadows.Update(cameraTransform->pos, cameraTransform->orientation, projection, env->sunDirection);
			shadows.Begin();
			drawShadowCasters(shadows);
			shadows.End();
		}

		glm::vec3 pointRadiance(0.0f);
		auto& pointLights = ecs.GetComponents(Gyros::POINT_LIGHT_COMPONENT).components;
		auto* pointTransform = pointLights.empty() ? nullptr
			: reinterpret_cast<Gyros::TransformComponent*>(ecs.GetComponent(pointLights.begin()->first, Gyros::TRANSFORM_COMPONENT));
		if (pointTransform) {
			auto* light = reinterpret_cast<Gyros::PointLightComponent*>(pointLights.begin()->second.payload);
			pointRadiance = light->radiance;
			pointShadows.Update(pointTransform->pos, light->maxDist);
			pointShadows.Begin();
			drawShadowCasters(pointShadows);
		}

		glm::vec3 spotRadiance(0.0f);
		auto& spotLights = ecs.GetComponents(Gyros::SPOT_LIGHT_COMPONENT).components;
		auto* spotTransform = spotLights.empty() ? nullptr
			: reinterpret_cast<Gyros::TransformComponent*>(ecs.GetComponent(spotLights.begin()->first, Gyros::TRANSFORM_COMPONENT));
		if (spotTransform) {
			auto* light = reinterpret_cast<Gyros::SpotLightComponent*>(spotLights.begin()->second.payload);
			spotRadiance = light->radiance;
			spotShadows.Update(spotTransform->pos, -spotTransform->orientation[2], light->innerTheta, light->theta, light->maxDist);
			spotShadows.Begin();
			drawShadowCasters(spotShadows);
			spotShadows.End();
		}

		hdr.Bind(true);
		glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

		if (env && assets.HasTexture(env->skybox)) {
			glDepthMask(GL_FALSE);
			skyShader.Use();
			skyShader.SetUniform("cameraView", view);
			skyShader.SetUniform("cameraProjection", projection);
			assets.GetTexture(env->skybox).Bind(0);
			Gyros::VertexContainer& skyCube = assets.GetModel(cubeModel);
			skyCube.Bind();
			skyCube.Draw();
			glDepthMask(GL_TRUE);
		}

		pbrShader.Use();
		pbrShader.SetUniform("cameraView", view);
		pbrShader.SetUniform("cameraProjection", projection);
		pbrShader.SetUniform("cameraPosition", cameraTransform->pos);
		pbrShader.SetUniform("ao", 1.0f);
		pbrShader.SetUniform("lightDirection", env ? env->sunDirection : glm::vec3(0.0f, -1.0f, 0.0f));
		pbrShader.SetUniform("lightColor", env ? env->sunColor : glm::vec3(0.0f));
		pbrShader.SetUniform("debugCascades", s_debugCascades ? 1 : 0);
		if (env && assets.HasTexture(env->irradiance) && assets.HasTexture(env->prefiltered)) {
			Gyros::Texture& prefiltered = assets.GetTexture(env->prefiltered);
			pbrShader.SetUniform("prefilteredMaxLod", static_cast<float>(prefiltered.GetMipLevels() - 1));
			assets.GetTexture(env->irradiance).Bind(0);
			prefiltered.Bind(1);
		} else {
			pbrShader.SetUniform("prefilteredMaxLod", 0.0f);
			blackCubemap.Bind(0);
			blackCubemap.Bind(1);
		}
		assets.GetTexture(brdfLUT).Bind(2);
		shadows.Bind(pbrShader, SHADOW_MAP_SLOT);
		pbrShader.SetUniform("pointLightColor", pointRadiance);
		pointShadows.Bind(pbrShader, POINT_SHADOW_MAP_SLOT);
		pbrShader.SetUniform("spotLightColor", spotRadiance);
		spotShadows.Bind(pbrShader, SPOT_SHADOW_MAP_SLOT);

		forEachModel([&](Gyros::UUID entity, const Gyros::ModelComponent& model, const glm::mat4& matrix) {
			auto* materialPayload = reinterpret_cast<Gyros::MaterialComponent*>(ecs.GetComponent(entity, Gyros::MATERIAL_COMPONENT));
			Gyros::MaterialComponent material = materialPayload ? *materialPayload : Gyros::MaterialComponent{};
			pbrShader.SetUniform("model", matrix);
			pbrShader.SetUniform("normalMatrix", glm::transpose(glm::inverse(glm::mat3(matrix))));
			pbrShader.SetUniform("baseColor", material.color);
			pbrShader.SetUniform("metallic", material.metallic);
			pbrShader.SetUniform("roughness", material.roughness);
			pbrShader.SetUniform("emission", material.emission);
			materialTexture(material.colorTexture).Bind(COLOR_TEXTURE_SLOT);
			materialTexture(material.metallicTexture).Bind(METALLIC_TEXTURE_SLOT);
			materialTexture(material.roughnessTexture).Bind(ROUGHNESS_TEXTURE_SLOT);
			materialTexture(material.emissionTexture).Bind(EMISSION_TEXTURE_SLOT);
			Gyros::VertexContainer& mesh = assets.GetModel(model.modelID);
			mesh.Bind();
			mesh.Draw();
		});

		Gyros::Texture& bloomTexture = bloom.Apply(*hdrColor);

		Gyros::BindScreen(false);
		tonemapShader.Use();
		tonemapShader.SetUniform("exposure", exposure);
		tonemapShader.SetUniform("gamma", gamma);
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
		Gyros::Init(1920, 1080, "Gyros");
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
