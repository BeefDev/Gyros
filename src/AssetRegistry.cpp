#include "AssetRegistry.h"
#include "Cubemap.h"
#include "IBL.h"
#include "Internal.h"

#include <glad/glad.h>
#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <stb_image.h>
#include <stb_image_write.h>
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace Gyros {

	static constexpr DWORD IRRADIANCE_SIZE = 32;
	static constexpr DWORD PREFILTER_SIZE = 128;
	static constexpr DWORD PREFILTER_MIPS = 5;
	static constexpr DWORD BRDF_SIZE = 512;
	static constexpr char CUBEMAP_CACHE_MAGIC[4] = { 'G', 'Y', 'C', 'M' };
	static constexpr DWORD CUBEMAP_CACHE_VERSION = 1;

	static void RequireFreeID(const std::unordered_map<UUID, LoadParams>& loadParams, UUID id) {
		if (id == UUID(0)) {
			throw std::invalid_argument("Assets cannot be registered under UUID 0");
		}
		if (loadParams.contains(id)) {
			throw std::invalid_argument("An asset is already registered with id " + std::to_string(id.GetValue()));
		}
	}

	Texture LoadTextureFile(const std::filesystem::path& path, bool srgb, bool generateMipmaps) {
		std::string file = path.string();
		stbi_set_flip_vertically_on_load(true);

		int width = 0;
		int height = 0;
		int channels = 0;
		bool hdr = stbi_is_hdr(file.c_str()) != 0;

		std::unique_ptr<void, decltype(&stbi_image_free)> pixels(
			hdr ? static_cast<void*>(stbi_loadf(file.c_str(), &width, &height, &channels, 0))
				: static_cast<void*>(stbi_load(file.c_str(), &width, &height, &channels, 0)),
			&stbi_image_free);

		if (!pixels) {
			const char* reason = stbi_failure_reason();
			throw std::runtime_error("Failed to load texture " + file + ": " + (reason ? reason : "unknown error"));
		}

		static const RenderTargetFormat hdrFormats[] = { RenderTargetFormat::R_16F, RenderTargetFormat::RG_16F, RenderTargetFormat::RGB_16F, RenderTargetFormat::RGBA_16F };
		static const RenderTargetFormat ldrFormats[] = { RenderTargetFormat::R_8, RenderTargetFormat::RG_8, RenderTargetFormat::RGB_8, RenderTargetFormat::RGBA_8 };
		static const RenderTargetFormat srgbFormats[] = { RenderTargetFormat::R_8, RenderTargetFormat::RG_8, RenderTargetFormat::SRGB_8, RenderTargetFormat::SRGBA_8 };
		static const ImageFormat imageFormats[] = { ImageFormat::R, ImageFormat::RG, ImageFormat::RGB, ImageFormat::RGBA };

		if (channels < 1 || channels > 4) {
			throw std::runtime_error("Texture " + file + " has an unsupported channel count: " + std::to_string(channels));
		}

		std::size_t index = static_cast<std::size_t>(channels - 1);
		RenderTargetFormat format = hdr ? hdrFormats[index] : (srgb ? srgbFormats[index] : ldrFormats[index]);

		Texture texture(TextureType::TEXTURE_2D, format, static_cast<DWORD>(width), static_cast<DWORD>(height));
		std::size_t byteCount = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * static_cast<std::size_t>(channels) * (hdr ? sizeof(float) : 1);
		if (hdr) {
			texture.UploadDataFloat(imageFormats[index], static_cast<const float*>(pixels.get()), byteCount);
		} else {
			texture.UploadData(imageFormats[index], static_cast<const BYTE*>(pixels.get()), byteCount);
		}

		if (generateMipmaps) {
			texture.GenerateMipmaps();
		}

		return texture;
	}

	static std::filesystem::path CachePath(const std::filesystem::path& path, const char* suffix) {
		return path.parent_path() / (path.stem().string() + suffix);
	}

	static void SaveCubemap(const Texture& cubemap, const std::filesystem::path& file) {
		std::ofstream out(file, std::ios::binary);
		if (!out) {
			throw std::runtime_error("Failed to open " + file.string() + " for writing");
		}

		DWORD header[3] = { CUBEMAP_CACHE_VERSION, cubemap.GetWidth(), cubemap.GetMipLevels() };
		out.write(CUBEMAP_CACHE_MAGIC, sizeof(CUBEMAP_CACHE_MAGIC));
		out.write(reinterpret_cast<const char*>(header), sizeof(header));

		for (DWORD mip = 0; mip < cubemap.GetMipLevels(); ++mip) {
			std::size_t faceFloats = static_cast<std::size_t>(cubemap.GetWidth(mip)) * cubemap.GetHeight(mip) * 4;
			std::vector<float> pixels(faceFloats);
			for (DWORD face = 0; face < 6; ++face) {
				cubemap.DownloadDataFloat(ImageFormat::RGBA, pixels.data(), pixels.size() * sizeof(float), mip, face);
				out.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size() * sizeof(float)));
			}
		}

		if (!out) {
			throw std::runtime_error("Failed to write " + file.string());
		}
	}

	static std::optional<Texture> ReadCubemap(const std::filesystem::path& file) {
		std::ifstream in(file, std::ios::binary);
		char magic[4] = {};
		DWORD header[3] = {};
		in.read(magic, sizeof(magic));
		in.read(reinterpret_cast<char*>(header), sizeof(header));
		if (!in || std::memcmp(magic, CUBEMAP_CACHE_MAGIC, sizeof(magic)) != 0 || header[0] != CUBEMAP_CACHE_VERSION) {
			return std::nullopt;
		}

		DWORD size = header[1];
		DWORD mipLevels = header[2];
		if (size == 0 || mipLevels == 0 || mipLevels > Texture::MaxMipLevels(size, size)) {
			return std::nullopt;
		}

		Texture cubemap(TextureType::TEXTURE_CUBEMAP, RenderTargetFormat::RGBA_16F, size, size, 6, mipLevels);
		for (DWORD mip = 0; mip < mipLevels; ++mip) {
			std::vector<float> pixels(static_cast<std::size_t>(cubemap.GetWidth(mip)) * cubemap.GetHeight(mip) * 4 * 6);
			in.read(reinterpret_cast<char*>(pixels.data()), static_cast<std::streamsize>(pixels.size() * sizeof(float)));
			if (!in) {
				return std::nullopt;
			}
			cubemap.UploadDataFloat(ImageFormat::RGBA, pixels.data(), pixels.size() * sizeof(float), mip, Texture::ALL_LAYERS);
		}
		return cubemap;
	}

	static Texture LoadOrGenerate(const std::filesystem::path& file, bool recompute, bool cache, const std::function<Texture()>& generate) {
		std::error_code error;
		if (!recompute && std::filesystem::exists(file, error)) {
			std::optional<Texture> cached = ReadCubemap(file);
			if (cached) {
				return std::move(*cached);
			}
		}
		Texture generated = generate();
		if (cache) {
			SaveCubemap(generated, file);
		}
		return generated;
	}

	static void EnsureBRDF(const std::filesystem::path& file) {
		std::error_code error;
		if (std::filesystem::exists(file, error)) {
			return;
		}

		Texture lut = GenerateBRDFLUT(BRDF_SIZE);
		std::vector<float> rg(static_cast<std::size_t>(BRDF_SIZE) * BRDF_SIZE * 2);
		lut.DownloadDataFloat(ImageFormat::RG, rg.data(), rg.size() * sizeof(float));

		std::vector<BYTE> rgb(static_cast<std::size_t>(BRDF_SIZE) * BRDF_SIZE * 3, 0);
		for (std::size_t i = 0; i < static_cast<std::size_t>(BRDF_SIZE) * BRDF_SIZE; ++i) {
			rgb[i * 3 + 0] = static_cast<BYTE>(std::clamp(rg[i * 2 + 0], 0.0f, 1.0f) * 255.0f + 0.5f);
			rgb[i * 3 + 1] = static_cast<BYTE>(std::clamp(rg[i * 2 + 1], 0.0f, 1.0f) * 255.0f + 0.5f);
		}

		stbi_flip_vertically_on_write(1);
		int written = stbi_write_png(file.string().c_str(), static_cast<int>(BRDF_SIZE), static_cast<int>(BRDF_SIZE), 3, rgb.data(), static_cast<int>(BRDF_SIZE * 3));
		stbi_flip_vertically_on_write(0);
		if (written == 0) {
			throw std::runtime_error("Failed to write " + file.string());
		}
	}

	UUID AssetRegistry::Add(VertexContainer&& model, const LoadParams& params, UUID id) {
		RequireFreeID(m_loadParams, id);
		m_models.emplace(id, std::move(model));
		m_loadParams.emplace(id, params);
		return id;
	}

	UUID AssetRegistry::Add(Texture&& texture, const LoadParams& params, UUID id) {
		RequireFreeID(m_loadParams, id);
		m_textures.emplace(id, std::move(texture));
		m_loadParams.emplace(id, params);
		return id;
	}

	UUID AssetRegistry::LoadMesh(const std::filesystem::path& path, UUID id) {
		Assimp::Importer importer;
		const aiScene* scene = importer.ReadFile(path.string(),
			aiProcess_Triangulate | aiProcess_JoinIdenticalVertices | aiProcess_PreTransformVertices | aiProcess_SortByPType | aiProcess_GenNormals);

		if (!scene || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) || !scene->mRootNode) {
			throw std::runtime_error("Failed to load mesh " + path.string() + ": " + importer.GetErrorString());
		}

		std::vector<float> vertices;
		std::vector<DWORD> indices;

		for (unsigned int m = 0; m < scene->mNumMeshes; m++) {
			const aiMesh* mesh = scene->mMeshes[m];
			DWORD baseVertex = static_cast<DWORD>(vertices.size() / 8);

			for (unsigned int v = 0; v < mesh->mNumVertices; v++) {
				const aiVector3D& position = mesh->mVertices[v];
				aiVector3D normal = mesh->mNormals ? mesh->mNormals[v] : aiVector3D(0.0f, 0.0f, 0.0f);
				aiVector3D texCoord = mesh->HasTextureCoords(0) ? mesh->mTextureCoords[0][v] : aiVector3D(0.0f, 0.0f, 0.0f);
				vertices.insert(vertices.end(), { position.x, position.y, position.z, normal.x, normal.y, normal.z, texCoord.x, texCoord.y });
			}

			for (unsigned int f = 0; f < mesh->mNumFaces; f++) {
				const aiFace& face = mesh->mFaces[f];
				if (face.mNumIndices != 3) {
					continue;
				}
				for (unsigned int i = 0; i < 3; i++) {
					indices.push_back(baseVertex + face.mIndices[i]);
				}
			}
		}

		if (vertices.empty() || indices.empty()) {
			throw std::runtime_error("Mesh " + path.string() + " contains no triangles");
		}

		VertexContainer container(GeometryType::TRIANGLES);
		container.Bind();
		container.UploadData(static_cast<DWORD>(vertices.size() * sizeof(float)), vertices.data());
		container.UploadIndices(static_cast<DWORD>(indices.size()), indices.data());
		container.SetLayout({ { GL_FLOAT, 3, 0 }, { GL_FLOAT, 3, 3 * sizeof(float) }, { GL_FLOAT, 2, 6 * sizeof(float) } });
		return Add(std::move(container), LoadParams{ .source = AssetSource::MESH_FILE, .path = path }, id);
	}

	UUID AssetRegistry::LoadTexture(const std::filesystem::path& path, bool srgb, bool generateMipmaps, UUID id) {
		LoadParams params{ .source = AssetSource::TEXTURE_FILE, .path = path, .srgb = srgb, .generateMipmaps = generateMipmaps };
		return Add(LoadTextureFile(path, srgb, generateMipmaps), params, id);
	}

	EnvironmentTextures AssetRegistry::LoadEnvironment(const std::filesystem::path& path, bool recompute, bool cache, EnvironmentTextures ids) {
		Texture sky = LoadEquirectangularCubemap(path);
		Texture irradiance = LoadOrGenerate(CachePath(path, "_IRRADIANCE.bin"), recompute, cache, [&]() {
			return GenerateIrradianceMap(sky, IRRADIANCE_SIZE);
		});
		Texture prefiltered = LoadOrGenerate(CachePath(path, "_PREFILTERED.bin"), recompute, cache, [&]() {
			return GeneratePrefilteredMap(sky, PREFILTER_SIZE, PREFILTER_MIPS);
		});
		EnsureBRDF(path.parent_path() / "BRDF.png");

		UUID skyboxID = Add(std::move(sky), LoadParams{ .source = AssetSource::ENVIRONMENT_SKYBOX, .path = path }, ids.skybox);
		UUID irradianceID = Add(std::move(irradiance), LoadParams{ .source = AssetSource::ENVIRONMENT_IRRADIANCE, .path = path }, ids.irradiance);
		UUID prefilteredID = Add(std::move(prefiltered), LoadParams{ .source = AssetSource::ENVIRONMENT_PREFILTERED, .path = path }, ids.prefiltered);
		return { skyboxID, irradianceID, prefilteredID };
	}
}
