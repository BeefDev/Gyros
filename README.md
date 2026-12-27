# Gyros

![The demo scene: a grid of PBR spheres lit by the sun, a point light and a red spotlight](docs/screenshot.png)

Gyros is a small OpenGL 4.3 core-profile rendering engine written in C++20 for Windows/MSVC. It has:

- **Physically based shading** with split-sum **image-based lighting**: irradiance map, GGX-prefiltered specular map and a BRDF LUT, baked from equirectangular HDR panoramas and cached on disk.
- **Shadowed direct lighting**: a directional sun with 4 **cascaded shadow maps**, one **omnidirectional point-light** shadow and one **spotlight** shadow. All three use hardware depth comparison, 3×3 PCF and texel-scaled normal-offset bias.
- **HDR post-processing**: physically based **bloom** (13-tap downsample with a Karis average, then a tent upsample) and **AgX** tone mapping with exposure and display-gamma controls.
- A **data-oriented ECS** with fixed 64-byte component payloads and **reflection without virtuals**.
- An **asset registry** keyed by UUID that records how each asset was produced, so it can be reloaded.
- A binary **scene format** (`.gysc`) that saves the ECS and the asset table.
- An **in-window developer console** rendered with a baked font atlas, plus generic, reflection-driven **world-editing commands** (`/ents`, `/inspect`, `/set`, …).

`src/main.cpp` is the demo client. It loads `resources/scenes/demo.gysc`, lets you fly around and edit the world live, and shows how all the parts fit together.

This document is for readers who already know OpenGL and the techniques above. It explains how the API is structured, how its parts depend on each other and how the engine works inside.

---

## Contents

1. [Building and running](#1-building-and-running)
2. [Repository layout](#2-repository-layout)
3. [Architecture at a glance](#3-architecture-at-a-glance)
4. [Engine core: window, frame loop, events](#4-engine-core-window-frame-loop-events)
5. [GL resource wrappers](#5-gl-resource-wrappers)
6. [Assets: UUIDs, registry, loaders](#6-assets-uuids-registry-loaders)
7. [The ECS and component reflection](#7-the-ecs-and-component-reflection)
8. [Scene files](#8-scene-files)
9. [Rendering features](#9-rendering-features)
10. [Console and debug commands](#10-console-and-debug-commands)
11. [The demo client: a full frame](#11-the-demo-client-a-full-frame)
12. [Reference tables](#12-reference-tables)
13. [Conventions, invariants and known limitations](#13-conventions-invariants-and-known-limitations)

---

## 1. Building and running

**Requirements:** Windows, Visual Studio 2022 (MSVC, C++20), CMake ≥ 3.24, and a GPU that supports OpenGL 4.3 core.

CMake fetches the dependencies itself with `FetchContent`:

| Library | Version | Used for |
|---|---|---|
| GLFW | 3.4 | window, context, input |
| GLM | 1.0.3 | math |
| stb | pinned commit | `stb_image`, `stb_image_write`, `stb_truetype` |
| Assimp | 6.0.6 | mesh import (only the OBJ, FBX and glTF importers; no exporters) |

glad, the GL loader, is vendored in `external/glad`. The stb implementation units are in `external/stb`.

```sh
cmake --preset vs2022                              # configures into ./build
cmake --build build --target Gyros --config Debug  # or: cmake --build --preset debug
```

Sources are collected with `GLOB_RECURSE … CONFIGURE_DEPENDS` over `src/*.cpp`, `include/*.h` and `src/*.h`, so new files are picked up on the next build.

`Gyros.exe` is written to the repository root, next to `resources/`; Debug and Release overwrite each other there. The demo loads everything from the fixed relative path `resources`, so run it with the folder containing the executable as the working directory (double-clicking it or starting it from Visual Studio does this).

CMake stores absolute paths in the generated `build/` tree. After moving the repository, delete `build/` and configure again.

The entities in `demo.gysc` are named: `floor`, `backwall`, `sphere_<row>_<column>` (`sphere_1_1` is top left, row 8 is the glowing one), `point_light`, `spot_light`, `camera_main` (active at startup), `camera_closeup` and `world` (environment and sun).

### Demo controls

| Input | Action |
|---|---|
| Hold LMB / RMB + move mouse | look around (the cursor is captured while a button is held) |
| `W A S D`, `Space`, `Left Shift` | move / up / down |
| `C` | toggle the cascade debug tint |
| `/` | open the console (small bar) |
| `Tab` | with the console open, toggle small bar / large panel |
| `Esc` | close the console |

Useful console commands: `/help`, `/exp <f>` (default 0.5), `/gamma <f>`, `/othercam`, `/savescene`, `/loadscene`, `/ents`, `/inspect`, `/set`. See [§10](#10-console-and-debug-commands).

---

## 2. Repository layout

```
include/            public, client-facing API
  common.h          DWORD/QWORD/BYTE aliases, shared_ptr/make_shared, RESOURCES (resource directory)
  Gyros.h           Init/Exit, frame loop, window events, BindScreen, BlendMode, SaveScene/LoadScene
  Event.h           Event + EventDispatcher
  Texture.h         Texture (2D, 2D array, cubemap) + format enums
  FrameBuffer.h     FrameBuffer + FBAttachment
  Mesh.h            VertexContainer (VAO/VBO/EBO), fullscreen triangle
  Shader.h          Shader program + SetUniform
  UUID.h            64-bit random entity/asset id
  AssetRegistry.h   UUID → mesh / texture / LoadParams; LoadMesh, LoadTexture, LoadEnvironment
  ECS.h             ECS, components, reflection (ComponentInfo/FieldInfo)
  Bloom.h           Bloom post-process
  ShadowMaps.h      CascadedShadowMap, PointShadowMap, SpotShadowMap
  Console.h         in-window console API, RegisterDebugCommands

src/                implementations + private headers
  Internal.h        engine-only hooks (context check, blend helper, console internals…)
  Cubemap.h/.cpp    per-face cubemap rendering, equirect → cubemap
  IBL.h/.cpp        irradiance / prefilter / BRDF LUT bakers
  main.cpp          the demo client

resources/
  shaders/          pbr, skybox, tonemap, cascaded_sm, point_sm, spot_sm, console, wireframe
  models/           cube.obj (also the skybox mesh), pyramid.obj (UVs: base = left half, sides = right half), sphere.obj
  textures/         flashlight_emission.png (makes only the base of the spotlight's pyramid glow)
  environments/     *.hdr panoramas (+ generated *_IRRADIANCE.bin, *_PREFILTERED.bin, BRDF.png)
  fonts/            JetBrains Mono (OFL) for the console
  scenes/           demo.gysc

OLD_CONTEXT/        original reference shaders (not built)
external/           glad, stb implementation units
```

**Public vs. private.** `include/` is the API a client sees. Declarations that only the engine uses live next to the sources: `src/Internal.h`, `src/Cubemap.h` and `src/IBL.h`. Engine `.cpp` files include those headers; client code must not. Helpers that macros need but clients should not call directly live in `Gyros::detail`.

---

## 3. Architecture at a glance

```
                        ┌────────────────────────────────────────────────┐
  client (main.cpp)     │ camera controller, render loop, own commands   │
                        └───────┬───────────────┬──────────────┬─────────┘
                                │               │              │
        ┌───────────────────────▼──┐   ┌────────▼───────┐  ┌───▼──────────────┐
  world │ ECS  ◄── DebugCommands ──┼──►│ AssetRegistry  │  │ Console          │
        │  ▲          │            │   │ (loads and     │  │ (font atlas, log,│
        │  └── Scene ─┼────────────┼──►│  owns assets)  │  │  command table)  │
        └─────────────┼────────────┘   └───────┬────────┘  └───▲──────────────┘
                      └──────────────────────────────────────►─┘
                                               │ (LoadEnvironment)
        ┌──────────────────────────────────────▼─────────────────────────────┐
  render│ Bloom   CascadedShadowMap   PointShadowMap   SpotShadowMap         │
        │ Cubemap (private)   IBL (private)                                  │
        └──────────────────────────────────┬─────────────────────────────────┘
        ┌──────────────────────────────────▼─────────────────────────────────┐
  GL    │ Texture   FrameBuffer   VertexContainer   Shader                   │
        └──────────────────────────────────┬─────────────────────────────────┘
        ┌──────────────────────────────────▼─────────────────────────────────┐
  core  │ Gyros: GLFW window + GL 4.3 context, frame loop, EventDispatcher   │
        └────────────────────────────────────────────────────────────────────┘
```

Design choices that run through the whole engine:

- **The engine renders nothing on its own.** There is no renderer, scene graph or camera object. The engine provides building blocks (GL wrappers, shadow-map and bloom passes, asset loading, ECS, scenes). The client decides what to draw and in what order. `main.cpp` is the reference "renderer".
- **Plain data in the ECS.** Components are trivially copyable structs of at most 64 bytes. They point at resources by `UUID` and never own them. GPU resources live in the `AssetRegistry`, or in the client for render targets and work textures.
- **RAII for every GL object**, combined with an explicit *context lifetime* rule: create GL objects after `Gyros::Init` and destroy them before `Gyros::Exit`. If a destructor runs after the context is gone, it skips its GL calls.
- **Explicit binding.** You must bind or use a mesh or shader before you upload to it, draw it or set its uniforms. The engine tracks the bound VAO and program and throws `std::logic_error` on misuse, so these bugs do not fail silently.
- **Loaders take paths exactly as given.** Resolving paths is the client's job.

---

## 4. Engine core: window, frame loop, events

### `Gyros.h`

```cpp
void Init(unsigned width, unsigned height, const std::string& title);
void Exit();
bool ShouldClose();
void StartFrame();
void EndFrame();
float GetFrameTime();
glm::ivec2 GetFramebufferSize();
EventDispatcher& GetEventDispatcher();
void SetCursorCaptured(bool);
void BindScreen(bool depthTest = true, bool stencilTest = false, bool srgb = false, BlendMode blend = BlendMode::NONE);
```

`Init` creates one GLFW window with a **4.3 core** context. Debug builds request a debug context. It also turns on vsync and `GL_TEXTURE_CUBE_MAP_SEAMLESS` and installs the GLFW callbacks. It then pushes the console's event handler to the *front* of the dispatcher and prints the GL version to the console.

> glad is still generated for 3.3 core. Everything the engine uses is reachable through it, but regenerate glad before calling 4.x entry points directly.

`Exit` stops the console (clearing its command registry, state and GL resources), resets the dispatcher, clears the trackers for the bound VAO and program, and destroys the window.

Each frame:

1. `StartFrame` polls events and computes the frame time (seconds since the previous `StartFrame`, capped at 0.1 s). It then calls `BindScreen()` and clears the window.
2. The client renders.
3. `EndFrame` draws the console on top of the default framebuffer, then swaps buffers.

`ShouldClose` returns true if the window was closed or if `/quit` was run.

`BindScreen` is the only way to target the window framebuffer. It binds FBO 0 and sets the viewport to the window size. It also sets depth test, stencil test, `GL_FRAMEBUFFER_SRGB` and the blend mode explicitly, so offscreen passes cannot leak state into on-screen drawing. `FrameBuffer` never represents FBO 0.

### Events (`Event.h`)

```cpp
struct Event { DWORD type; BYTE payload[16]; };
typedef bool (*EventHandler)(Event&);
```

An event is a type tag plus a 16-byte POD payload. Read the payload with `memcpy` into the matching struct:

| `WindowEventType` | Payload |
|---|---|
| `WINDOW_RESIZE_EVENT` | `WindowResizePayload {width, height}` (framebuffer pixels) |
| `KEY_USE_EVENT` | `KeyUsePayload {keyCode, action, mods}` (GLFW values) |
| `CHAR_EVENT` | `CharPayload {codepoint}` |
| `MOUSE_BUTTON_USE_EVENT` | `MouseButtonUsePayload {button, action}` |
| `MOUSE_MOVE_EVENT` | `MouseMovePayload {x, y}` |
| `MOUSE_SCROLL_EVENT` | `MouseScrollPayload {scrollX, scrollY}` |

`EventDispatcher` is an ordered list of plain function pointers. Handlers run front to back, and the first one that returns `true` *consumes* the event. The order therefore sets priority. The console is always first, so while it is open it swallows typing. Key *releases* always pass through, so movement keys held before opening the console do not get stuck. If a handler throws, the exception is caught and logged, and the GLFW callback never unwinds through C code.

---

## 5. GL resource wrappers

All four wrappers are move-only RAII types. A moved-from object has id 0, and using it throws.

### `Texture`

```cpp
Texture(TextureType type, RenderTargetFormat format, DWORD w, DWORD h, DWORD depth = 1, DWORD mipLevels = 1);
```

- **Types:** `TEXTURE_2D`, `TEXTURE_2D_ARRAY` (`depth` = layer count) and `TEXTURE_CUBEMAP` (`depth` must be 6). `GetDepth()` returns 1, the layer count, or 6.
- **Formats:** `RenderTargetFormat` covers float, normalized, sRGB, integer and depth/stencil internal formats (`RGBA_16F`, `SRGBA_8`, `DEPTH_32F`, `DEPTH_24_STENCIL_8`, …). `ImageFormat` describes the client-side pixel layout for uploads.
- **Allocation:** every mip level is allocated up front, and `GL_TEXTURE_MAX_LEVEL` is set to `mipLevels - 1`, so partially filled chains are never incomplete.
- **Upload/download:** `UploadData` (bytes), `UploadDataUInt`, `UploadDataFloat` and `DownloadDataFloat` take a mip and a layer, or `Texture::ALL_LAYERS` for every layer or face at once. Byte counts are validated against the format and size. `DownloadDataFloat` supports color formats on a 2D texture or one cubemap face.
- `GenerateMipmaps()` (color formats only), `SetParameter(...)` (int/uint/float/float*), `Bind(slot)`, and `MaxMipLevels(w, h)`.
- **Reserved texture unit:** editing a texture (upload, parameters, mipmaps) binds it on the *last* combined texture unit (`GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS - 1`) and then restores the previous active unit. This keeps edits from disturbing the bindings a draw relies on. `Bind(slot)` refuses that reserved unit.
- Move *assignment* is deleted; only move construction is allowed. To replace a texture, hold it in a `shared_ptr` and swap the pointer. This is also how `FrameBuffer` holds its attachments.

### `FrameBuffer`

```cpp
void SetAttachment(FBAttachment, shared_ptr<Texture>, DWORD mip = 0, DWORD layer = 0);
void ClearAttachment(FBAttachment);
void Bind(bool updateState = false, BlendMode blend = BlendMode::NONE) const;
bool IsComplete() const;
```

- Attachment points: `COLOR_0..7`, `DEPTH`, `STENCIL`, `DEPTH_STENCIL`. The attachment kind is checked against the texture format.
- **Layer addressing:**

  | Texture type | `layer` value | Attachment |
  |---|---|---|
  | 2D | n/a | `glFramebufferTexture2D` |
  | array | index | `glFramebufferTextureLayer` (single layer) |
  | cubemap | face index | `glFramebufferTexture2D(…POSITIVE_X + face)` |
  | array or cubemap | `Texture::ALL_LAYERS` | `glFramebufferTexture` (layered, for `gl_Layer` routing from a geometry shader) |

- The framebuffer holds attachments by `shared_ptr`, so render targets stay alive for as long as they are attached. Draw and read buffers are recomputed whenever the color attachments change.
- Edits use an RAII scope that saves and restores the previous draw/read FBO bindings. Attaching a texture therefore never changes what is currently bound.
- `Bind(true, blend)` runs the private `UpdateState`, which derives GL state from the attachments:
  - depth test is on only if a depth attachment exists;
  - stencil test is on only if a stencil attachment exists;
  - `GL_FRAMEBUFFER_SRGB` is on if any color attachment is sRGB;
  - the viewport is set to the smallest attachment size *at its attached mip*;
  - the blend mode is applied.

  This is why passes such as bloom can render into lower mips or smaller textures without setting the viewport by hand.

### `VertexContainer` (Mesh.h)

This class owns a VAO, VBO and EBO. You call `Bind()`, then `UploadData(bytes, ptr)`, `UploadIndices(count, DWORD*)`, `SetLayout({ {GL_FLOAT, n, byteOffset}, … })` and `Draw()`, which issues an indexed draw with 32-bit indices.

The engine's standard vertex layout is an interleaved **position (loc 0, vec3), normal (loc 1, vec3), uv (loc 2, vec2)**, used by `AssetRegistry::LoadMesh`. `CreateFullscreenTriangle()` emits a single 2D-position oversized triangle that every fullscreen pass uses.

### `Shader`

`Shader(vs, fs, gs = "")` compiles from source strings. `Shader::LoadShader(path)` loads `path.vert` + `path.frag`, plus `path.geom` if that file exists. Compile and link errors throw with the info log.

`SetUniform` has overloads for `int`, `float`, `vec2/3/4`, `mat3/4`, and `std::span<const float>` / `std::span<const glm::mat4>` for arrays. It **requires the program to be in use (`Use()`)** and throws otherwise. Locations are looked up by name on each call. Samplers in the project's GLSL use `layout(binding = N)`, so the C++ side only binds textures to the matching units.

---

## 6. Assets: UUIDs, registry, loaders

### `UUID`

A 64-bit id. The default constructor draws a random **non-zero** value from a thread-local `mt19937_64` seeded by `random_device`. `UUID(0)` is the "none" value. `UUID` is hashable and comparable. It identifies both entities and assets.

### `AssetRegistry`

```cpp
bool HasModel(UUID) const;   VertexContainer& GetModel(UUID);
bool HasTexture(UUID) const; Texture& GetTexture(UUID);
const std::unordered_map<UUID, LoadParams>& GetLoadParams() const;
```

The registry owns meshes and textures in two maps. A third map records **how each asset was made**:

```cpp
struct LoadParams {
    AssetSource source;           // MESH_FILE, TEXTURE_FILE,
                                  // ENVIRONMENT_SKYBOX / _IRRADIANCE / _PREFILTERED
    std::filesystem::path path;
    bool srgb = true, generateMipmaps = true;
};
```

`LoadParams` is what makes scenes portable. A scene stores *recipes*, not pixel data. The loading methods throw on `UUID(0)` or on an id that is already taken. `Get*` throws `std::out_of_range` for unknown ids, so use `Has*` for optional references. Work textures (render targets, shadow maps, bloom chains, the BRDF bake) deliberately stay outside the registry.

### Loading (`AssetRegistry` methods)

| Method | Behavior |
|---|---|
| `LoadMesh(path, id)` | Assimp with `Triangulate | JoinIdenticalVertices | PreTransformVertices | SortByPType | GenNormals`. All meshes in the file are flattened into one `VertexContainer` using the standard layout. UVs default to (0,0) when missing. |
| `LoadTexture(path, srgb, mips, id)` | stb_image, 2D only, flipped vertically. 1–4 channels map to R/RG/RGB/RGBA. LDR files use `*_8`, or `SRGB(A)_8` for 3/4 channels when `srgb` is set. `.hdr` files become `*_16F`. |
| `LoadEnvironment(path, recompute, cache, ids)` | The full IBL pipeline (below). Returns `EnvironmentTextures {skybox, irradiance, prefiltered}`. |

Every loader takes an optional `id`. This lets `LoadScene` restore assets under the ids they were saved with, so component references stay valid.

#### Environment pipeline

```
panorama.hdr ──LoadTextureFile──► RGB16F 2D ──LoadEquirectangularCubemap──► skybox cubemap
                                                (faceSize = height/2, RGBA16F, full mips)
                                                         │
             <stem>_IRRADIANCE.bin  ◄──cache──►  GenerateIrradianceMap   (32², RGBA16F)
             <stem>_PREFILTERED.bin ◄──cache──►  GeneratePrefilteredMap  (128², 5 mips)
             BRDF.png (if missing)  ◄──────────  GenerateBRDFLUT         (512², RG16F → 8-bit PNG)
```

- **Cubemap conversion:** `RenderCubemapFaces` (private, `Cubemap.cpp`) attaches each face of a cubemap mip to a temporary FBO and draws a fullscreen triangle. A shared GLSL snippet, `FaceDirection(p)`, maps clip-space `p` to the GL cube face direction (with the `face` uniform selecting the face). The conversion shader samples the panorama with `atan`/`asin`.
- **Irradiance:** uniform hemisphere integration (step 0.025 rad) that samples a ~64² mip of the source so the result does not alias. The output is radiance × π, so the PBR shader multiplies by albedo with no extra factor.
- **Prefiltered specular:** GGX importance sampling with Hammersley points. Roughness is `mip / (mips - 1)`. The source mip for each sample comes from the sample's PDF solid angle (Karis' *filtered importance sampling*), which removes fireflies. Mip 0 copies the source directly.
- **BRDF LUT:** x = N·V, y = roughness. It stores the split-sum scale and bias in R/G. It is written to an 8-bit PNG *flipped*, so that `LoadTexture` (which flips on load) reads it the right way up. The client loads it as a normal texture with `LoadTexture(dir/"BRDF.png", false, false)`. It is not part of `EnvironmentComponent` because it does not depend on the environment.
- **Cache format (`GYCM`):** magic `GYCM`, `DWORD version = 1`, `DWORD size`, `DWORD mipCount`, then RGBA32F texels for each mip, with 6 faces per mip. A missing, corrupt or mismatched file is regenerated. `recompute = true` forces a rebuild, and `cache = false` skips writing. The panorama → skybox conversion is never cached; it always runs on load.

---

## 7. The ECS and component reflection

### Storage model

```cpp
struct Component     { alignas(16) BYTE payload[64]; };
struct ComponentPool { std::unordered_map<UUID, Component> components; ComponentInfo info; };
class  ECS           { std::unordered_map<DWORD /*type*/, ComponentPool> m_pools; … };
```

An entity is just a `UUID`; there is no entity table. A component is a 64-byte, 16-byte-aligned blob in a per-type hash map. Every component has the same size, so the ECS needs no templates or type erasure, and serialization is a raw byte copy.

| API | Notes |
|---|---|
| `AddComponent(e, type, const BYTE(&)[64])` / `AddComponent(e, type, data, size)` | Overwrites an existing component. The sized form zero-fills the rest and throws if `size > 64`. |
| `GetComponent(e, type)` | Returns a `BYTE*` to the payload, or `nullptr`. The pointer stays valid until *that* component is removed (unordered_map node stability). |
| `HasComponent`, `RemoveComponent`, `DestroyEntity` | `DestroyEntity` erases the entity from every pool. |
| `GetComponents(type)` | Returns the mutable pool, creating an empty one if needed. This is the iteration entry point. |
| `GetPools()` | Const view of all pools, used for serialization and tooling. |
| `RegisterComponentType(type, info)` | Attaches reflection data to a type id. Clients use this for their own components. |

Usage patterns:

```cpp
TransformComponent t{ pos, glm::mat3(1.0f), glm::vec3(1.0f) };
ecs.AddComponent(entity, TRANSFORM_COMPONENT, &t, sizeof(t));

auto* t = reinterpret_cast<TransformComponent*>(ecs.GetComponent(entity, TRANSFORM_COMPONENT));
```

For systems that need several component types, iterate the *smallest* pool and check the rest with `HasComponent` or `GetComponent`. To erase entries while iterating, use the pool's iterator. Payloads must be plain data. Refer to resources by UUID or index, never by `shared_ptr` or `std::string`. Every built-in component is `static_assert`ed to fit in 64 bytes and to be trivially copyable.

### Reflection

```cpp
enum class FieldType { FLOAT, ANGLE, VEC3, DIRECTION, ROTATION, MAT4, BOOL, MODEL, TEXTURE, CUBEMAP, NAME };
struct FieldInfo     { std::string name; FieldType type; std::size_t offset; };
struct ComponentInfo { std::string name = "unknown component"; std::vector<FieldInfo> fields; };

#define GYROS_FIELD(Struct, member, TYPE) /* offsetof + static_assert on the C++ type */
```

`FieldType` describes how a field should be interpreted, not only its storage type:

- `ANGLE` is radians, shown in degrees.
- `DIRECTION` is a vec3 that stays normalized.
- `ROTATION` is a `mat3`.
- `MODEL`, `TEXTURE` and `CUBEMAP` are asset `UUID`s, filtered by asset kind.
- `NAME` is `char[64]`.

`GYROS_FIELD` calls `detail::MakeField`, which `static_assert`s that the member's C++ type matches `detail::FieldStorage<TYPE>`. A wrong annotation is therefore a compile error. The `ECS` constructor registers all built-in types. `LoadScene` carries the `ComponentInfo`s of client-registered types into the new ECS.

This metadata is all that `DebugCommands` uses to list, print, parse and edit *any* component, including client-defined ones.

### Built-in components

| Type id | Console name | Struct | Fields (reflected type) / notes |
|---|---|---|---|
| `TRANSFORM_COMPONENT` | `transform` | `TransformComponent` | `pos` (VEC3), `orientation` (ROTATION, mat3), `scale` (VEC3). The source of every entity's model matrix and of light/camera positions. |
| `POINT_LIGHT_COMPONENT` | `pointlight` | `PointLightComponent` | `radiance` (VEC3), `maxDist` (FLOAT: falloff range and shadow far plane) |
| `SPOT_LIGHT_COMPONENT` | `spotlight` | `SpotLightComponent` | `radiance`, `innerTheta`, `theta` (ANGLE, half-angles, outer), `maxDist`. The direction is `-orientation[2]` of the transform. |
| `MODEL_COMPONENT` | `model` | `ModelComponent` | `modelID` (MODEL), `castsShadow` (BOOL, default true) |
| `MATERIAL_COMPONENT` | `material` | `MaterialComponent` | `colorTexture`, `metallicTexture`, `roughnessTexture`, `emissionTexture` (TEXTURE, default `UUID(0)`), `color` (1), `metallic` (0), `roughness` (0.5), `emission` (0). Exactly 64 B. |
| `ENVIRONMENT_COMPONENT` | `environment` | `EnvironmentComponent` | `skybox`, `irradiance`, `prefiltered` (CUBEMAP), `sunDirection` (DIRECTION, default normalize(-0.4,-1,-0.6)), `sunColor` (3, 2.85, 2.6) |
| `LENS_COMPONENT` | `lens` | `LensComponent` | `projection` (MAT4, read-only in the console) |
| `NAME_COMPONENT` | `name` | `NameComponent` | `name` (NAME, `char[64]`, NUL-padded). Build it with `MakeNameComponent(sv)`, which truncates to 63 characters. |

A **camera** is any entity with a Transform + Lens. Lights take their position from their Transform. Cameras look down local −Z: view = inverse(rotation) · translate(−pos). Lights and cameras need no model or material component: the demo renderer draws a built-in model for them (see [§11](#11-the-demo-client-a-full-frame)).

---

## 8. Scene files

```cpp
void SaveScene(const path& file, const ECS&, const AssetRegistry&, UUID activeCamera);
UUID LoadScene(const path& file, ECS&, AssetRegistry&);  // returns the active camera
```

### Format: `GYSC` version 2, little-endian, raw

```
char[4]  "GYSC"
DWORD    version = 2
QWORD    activeCamera
DWORD    assetCount
  repeat: QWORD id, DWORD source, DWORD pathBytes, u8 path[pathBytes] (UTF-8, '/' separators,
          relative to RESOURCES), BYTE srgb, BYTE mips
DWORD    poolCount
  repeat: DWORD componentType, DWORD payloadSize (=64), DWORD count,
          repeat: QWORD entity, BYTE payload[payloadSize]
```

### Load semantics

1. The whole file is parsed into memory first. A bad magic or version, a truncated file, or an absurd path length throws, and **nothing is applied**.
2. Each asset whose id is not already in the registry is rebuilt from its `LoadParams` under its saved id. The three environment entries that share a path are grouped into a single `LoadEnvironment` call. A failed asset prints a warning and loading continues. Components that point at the missing asset will then reference an unknown id, and the client must tolerate that (the demo skips or substitutes).
3. A new `ECS` is built, copying the old ECS's `ComponentInfo`s. Pools with a different payload size are skipped with a warning. The new ECS then replaces the old one.

Asset paths are stored **relative to `RESOURCES`** (`common.h`). They are computed *before* the output file is opened, so a path that cannot be represented throws without truncating an existing scene. On load, relative paths are resolved against `RESOURCES`; absolute paths are still accepted. Payloads are stored raw, so a scene is tied to the component struct layouts. Changing a component's layout requires re-saving or migrating scenes.

---

## 9. Rendering features

### 9.1 PBR shading (`pbr.vert` / `pbr.frag`)

- **Vertex stage:** outputs world position, world normal (via the `normalMatrix` uniform), UV and *view depth* (−z in view space, used to select a cascade).
- **Material:** each property is a texture sample multiplied by a constant: `albedo = colorTexture.rgb × baseColor`, `metal = metallicTexture.r × metallic`, `rough = roughnessTexture.r × roughness`, `emitted = emissionTexture.rgb × emission`. The client binds a 1×1 white texture for absent maps, so constants alone also work.
- **Direct BRDF:** Cook-Torrance with GGX D, Smith-Schlick G (k = (r+1)²/8) and Schlick F. Roughness is clamped to ≥ 0.089 for analytic lights, which avoids aliased highlights.
- **IBL (split-sum):** `kS` comes from a roughness-aware Fresnel. Diffuse is `kD · albedo · irradiance(N)`. Specular is `prefiltered(R, lod = roughness · prefilteredMaxLod) · (kS · A + B)`, where A and B come from the BRDF LUT. The result is multiplied by `ao`.
- **Lights:** one sun (`lightDirection` is the direction the light *travels*), one point light and one spotlight. Point and spot lights use inverse-square attenuation with a windowed falloff, `(1 − (d/range)⁴)² / (d² + 1)`, which reaches exactly zero at `maxDist`. The spot cone is `smoothstep(cosOuter, cosInner, ·)`.
- Output radiance is clamped to 65 000 to stay within the range of `RGBA16F`. `debugCascades` tints fragments by cascade.

### 9.2 Shadows

All three shadow maps share the same design:

- a `DEPTH_32F` texture with `GL_COMPARE_REF_TO_TEXTURE` and `GL_LEQUAL`, sampled through a `*Shadow` sampler, so a linear filter gives 2×2 hardware PCF;
- a 3×3 tap kernel on top of that in `pbr.frag`;
- a **texel-scaled normal-offset bias**: the receiver is moved along N by `texelWorldSize · (min + slope · sinθ)`;
- caster-side slope-scaled `glPolygonOffset` for the 2D maps;
- the same API: `Update(...)` → `Begin()` → for each caster `SetModel(m); mesh.Bind(); mesh.Draw();` → `End()` → `Bind(receiverShader, slot)`.

`Bind` uploads every uniform the receiver needs and binds the depth texture. Each class leaves its own framebuffer bound, so the client must bind its next target afterwards.

| | `CascadedShadowMap` | `PointShadowMap` | `SpotShadowMap` |
|---|---|---|---|
| Texture | 2D array, 4 layers, 2048² | cubemap, 1024² | 2D, 1024² |
| Projection | ortho per cascade | 90° perspective × 6 | `perspective(2·outer, 1, near, range)` |
| One draw per mesh via | GS `invocations = 4`, `gl_Layer` | GS `invocations = 6`, `gl_Layer` | single pass |
| Depth stored | standard | **linear** `length(p − light) / range` via `gl_FragDepth` | standard |
| Out-of-map | border = 1 (lit) | n/a | border = 1 (lit) |
| Extras | depth clamp (pancaking), cascade blend | | texel size from `spotShadowTexelScale × axisDistance` |
| Receiver uniforms | `lightSpaceMatrices[4]`, `cascadeSplits[4]`, `cascadeTexelSizes[4]` | `pointLightPosition`, `pointLightRange` | `spotLightMatrix/Position/Direction/Range/CosInner/CosOuter`, `spotShadowTexelScale` |

**Cascade construction (`CascadedShadowMap::Update`):**

1. The camera's near and far planes are **recovered from the projection matrix**, and the far plane is limited to `shadowDistance` (default 60).
2. The splits use the *practical split scheme*: a `splitLambda` (0.75) blend between logarithmic and uniform splits.
3. Each cascade covers a **bounding sphere** of its frustum slice. The slice is extended backwards by the 10 % blend band (`CASCADE_BLEND`), so the band can sample both cascades. The sphere radius is quantized to 1/16, which keeps the ortho size stable as the camera rotates.
4. The sphere center is transformed into light space and **snapped to the texel grid**, which stops shadow edges from shimmering as the camera moves.
5. The ortho depth range is centered on the sphere. `GL_DEPTH_CLAMP` keeps casters outside that range from being clipped.

In `pbr.frag`, the cascade is chosen by view depth. Inside the last 10 % of a cascade, the shadow is `smoothstep`-blended with the next cascade.

> `CASCADE_COUNT = 4` and `CASCADE_BLEND = 0.1` are hard-coded in three places that must match: `CascadedShadowMap.{h,cpp}`, `cascaded_sm.geom` and `pbr.frag`.

### 9.3 Bloom (`Bloom.h`)

`Bloom(width, height, levels = 6)` creates a chain of separate `RGBA16F` textures. The first is half resolution and each next one halves again. The chain is limited by `MaxMipLevels`. `Apply(hdrScene)` does the following:

1. **Downsample** into each level with a 13-tap filter (five overlapping 2×2 box groups weighted 0.5 / 4×0.125). The first pass applies a **Karis average** (luma-weighted), which suppresses fireflies.
2. **Upsample** back up with a 3×3 tent filter (`filterRadius` in UV, aspect-corrected) into the next larger level, with additive blending.
3. Return level 0. The tone mapper then does `mix(scene, bloom, bloomStrength)`, an energy-conserving blend rather than an add.

The fullscreen passes rely on `FrameBuffer::Bind(true, …)` to set the viewport to each level's size. `Resize` rebuilds the chain; the demo calls it when the window size changes.

### 9.4 Tone mapping (`tonemap.frag`)

`hdr = mix(scene, bloom, bloomStrength) * exposure` goes through **AgX**:

1. inset matrix;
2. log2 encoding over the range [−12.47, +4.03] EV;
3. a 6th-order polynomial contrast curve;
4. outset matrix.

The result is display-encoded for gamma 2.2. A final `pow(x, 2.2 / gamma)` lets `/gamma` adjust for other displays; the default of 2.2 leaves the image unchanged. The demo writes to a non-sRGB default framebuffer (`BindScreen(false)` leaves `GL_FRAMEBUFFER_SRGB` off), so this encoding is the only one applied.

### 9.5 Skybox

`skybox.vert` removes the translation from the view matrix (`mat3(cameraView)`). The demo draws the skybox first, into the HDR target with depth writes disabled, so every opaque pass overdraws it.

---

## 10. Console and debug commands

### Console (`Console.h`)

The console is a self-contained immediate-mode overlay:

- **`Console::Load(fontPath, shaderPath, pixelHeight = 20)`** bakes ASCII 32–126 with `stb_truetype` into a 512×514 `R_8` atlas. The two extra rows are white and give solid-rectangle UVs, so text and panels are drawn by a single shader (`console.*`) from a single `VertexContainer`. That container is rebuilt and re-uploaded every frame. Until `Load` is called, the console ignores input.
- **Rendering:** `Console::Render`, called inside `EndFrame`, draws to the default framebuffer with alpha blending and with depth and sRGB disabled. It uses pixel-space quads with per-vertex color and a `screenSize` uniform.
- **Modes** (`/` opens the small bar with the `/` already typed, `Tab` toggles small/large, `Esc` closes):
  - *closed*;
  - *small*: an input bar at the bottom, with the last few log lines fading out above it over about 6 s;
  - *large*: a panel over the top 45 % of the screen with a wrapped log and a scrollbar. PageUp, PageDown and the mouse wheel scroll it.
- **Editing:** caret movement (with Ctrl word jumps), Home/End, Backspace/Delete, 100-entry history that keeps your draft, Ctrl+V paste, Ctrl+L clear, Enter, Esc. Input is ASCII only.
- **Log:** `Print(text)` splits on `\n`, keeps the last 1000 lines and also echoes to stdout.
- **Commands:** names are case-insensitive and typed with a leading `/`. Built-ins are `/help`, `/clear` and `/quit`; these names are reserved. Registration overloads:

  ```cpp
  RegisterCommand(name, description, std::function<bool()>)                  // no args
  RegisterCommand(name, description, std::function<bool(float)>)             // <float>
  RegisterCommand(name, description, usage, std::function<bool(std::span<const std::string_view>)>)
  ```

  Returning `false` prints the usage string. The tokenized overload splits on whitespace, keeps `{…}` groups together and strips `"…"` quotes. Numeric parsing rejects `nan` and `inf`.

### Debug commands (`Console.h`)

`Console::RegisterDebugCommands(ecs, assets, isProtected)` installs world-editing commands. They work on **any** component through its `ComponentInfo`, without knowing the C++ types. The handlers keep references to `ecs` and `assets`.

| Command | Purpose |
|---|---|
| `/ents [component]` | list entities (optionally only those that have a component) |
| `/sel [entity]` | select an entity, or show the current selection |
| `/inspect [entity]` | print every component and field |
| `/get [entity] comp[.field[.x\|y\|z]]` | print a component, field or element |
| `/set [entity] comp.field[.x\|y\|z] [=\|+=\|-=] value` | edit a field (the operator may be attached, e.g. `transform.pos.x=1`) |
| `/rename [entity] name` | set the name (adds a `name` component if needed) |
| `/destroy [entity]` | destroy an entity (refused if `isProtected(e)` is true) |
| `/dup [entity]` | copy all components, name the copy `<name>_copy[N]` and select it |
| `/types` | list component types and their fields |

- **Targeting:** an entity is resolved by name (case-insensitive) or by `#hex` id prefix. Unnamed entities print as `#` followed by 8 hex digits. If the first token is not an entity, the command acts on the selection. For `/get` and `/set`, a first token whose part before the `.` is a component name means "use the selection".
- **Typed I/O:**
  - `ANGLE` is shown and entered in degrees.
  - `ROTATION` is shown and entered as `{axis} degrees`. `+=` and `-=` pre-multiply a world-space rotation.
  - `VEC3` and `DIRECTION` accept `.x/.y/.z` or `.r/.g/.b` element access. `DIRECTION` is re-normalized.
  - Asset fields accept readable names (the path stem, `<stem>_skybox` / `_irradiance` / `_prefiltered`, or `none`) or id prefixes. The choices are filtered by asset kind through `LoadParams.source`.
  - `MAT4` is read-only.
  - `NAME` edits go through rename validation: the name must be unique, must not contain spaces or `.`, must not start with `#`, and must not be a component name.
- **Validation:** edits are applied to a copy and committed only if `ValidateComponent` passes. A spotlight needs `0 ≤ inner < outer < 89°`. A light's `maxDist` must exceed the shadow near planes. The checks mirror the shadow maps' own preconditions, so a console typo cannot make the next frame throw.

---

## 11. The demo client: a full frame

Startup in `main.cpp`:

1. `Gyros::Init(1920, 1080)`. Then `Console::Load`, and loading of the `skybox`, `pbr`, `wireframe` and `tonemap` shaders.
2. Creation of the `AssetRegistry`, a **1×1 white texture** (fallback for material maps) and a **1×1 black cubemap** (fallback IBL when the environment's maps are missing). Then the three shadow maps, the HDR target (`RGBA16F` + `DEPTH_24`) and `Bloom`.
3. `LoadScene(demo.gysc)` selects the active camera:
   - the scene's saved camera;
   - otherwise the first entity that has a lens and a transform;
   - otherwise a newly spawned `camera` entity.

   If loading fails, an empty scene is used. Lens projections are rebuilt from `CAMERA_FOV/NEAR/FAR` after every load and whenever the window is resized.
4. The demo looks up `models/cube.obj` (the skybox mesh), `models/sphere.obj` (point lights), `models/pyramid.obj` (spotlights and cameras), `environments/BRDF.png` and `textures/flashlight_emission.png` in the registry by path, and loads them if the scene does not have them.
5. It registers the debug commands (entities with an environment or lens component are protected) plus `/exp`, `/gamma`, `/othercam`, `/savescene` and `/loadscene`. It pushes the camera and debug-key handlers to the *back* of the dispatcher.

Each frame:

```
StartFrame ─► move camera (WASD × frameTime) ─► resize targets/bloom/lenses if needed
           ─► view = inverse(camera transform), projection = lens
           ─► env = first ENVIRONMENT_COMPONENT (none ⇒ no sun, no sky, black IBL)
  shadow   ─► if env:          CSM.Update(camera, sunDirection); draw casters
  passes   ─► first pointlight: PointShadowMap.Update(pos, maxDist); draw casters
           ─► first spotlight:  SpotShadowMap.Update(pos, -orientation[2], angles, maxDist); draw casters
  main     ─► hdr.Bind(true); clear
  pass     ─► skybox (depth mask off) if env.skybox exists
           ─► pbr: camera, sun, IBL (0,1), BRDF LUT (2), CSM (3), point (4), spot (5)
                  for each MODEL entity with a transform and a known mesh:
                      model/normal matrix, material (or defaults), maps (6–9, white fallback), draw
                  for each point light: black sphere, emission = radiance
                  for each spotlight:   dark metal pyramid, base emission = radiance (flashlight_emission.png)
  post     ─► bloom.Apply(hdrColor)
           ─► BindScreen(false); tonemap(hdr, bloom, exposure, gamma) over the fullscreen triangle
           ─► wireframe: a pyramid per inactive camera as orange lines, tested against the HDR depth
EndFrame   ─► console overlay, swap
```

"Casters" are every model entity with `castsShadow` set (the built-in light and camera models cast none), drawn once per shadow map, each map using a single draw per mesh. Only the **first** point light and the **first** spotlight in their pools are rendered and shadowed, and only the first environment is used. The order of an `unordered_map` is arbitrary, so "first" is too.

---

## 12. Reference tables

### Texture units used by `pbr.frag`

| Unit | Sampler | Source |
|---|---|---|
| 0 | `samplerCube irradianceMap` | env irradiance or black cubemap |
| 1 | `samplerCube prefilteredMap` | env prefiltered or black cubemap |
| 2 | `sampler2D brdfLUT` | `BRDF.png` |
| 3 | `sampler2DArrayShadow shadowMap` | `CascadedShadowMap::Bind` |
| 4 | `samplerCubeShadow pointShadowMap` | `PointShadowMap::Bind` |
| 5 | `sampler2DShadow spotShadowMap` | `SpotShadowMap::Bind` |
| 6–9 | `color/metallic/roughness/emissionTexture` | material or 1×1 white |
| last | (reserved) | internal binds for texture editing |

### Shaders (`resources/shaders`)

| Program | Stages | Purpose |
|---|---|---|
| `pbr` | vert, frag | lit geometry (see §9.1) |
| `skybox` | vert, frag | cubemap background (`samplerCube` @0) |
| `wireframe` | vert, frag | unlit single color, discarded behind the scene depth (@0); inactive cameras, drawn with `GL_LINE` polygon mode |
| `tonemap` | vert, frag | bloom mix, exposure, AgX, gamma |
| `cascaded_sm` | vert, geom, frag | CSM depth (4 GS invocations) |
| `point_sm` | vert, geom, frag | cube depth with linear distance (6 GS invocations) |
| `spot_sm` | vert, frag | spotlight depth |
| `console` | vert, frag | console quads (R8 atlas as alpha) |

`Cubemap.cpp`, `IBL.cpp` and `Bloom.cpp` still embed their GLSL as strings. The project rule is that new shaders live in their own files under `resources/shaders`, and these three are due to be migrated.

### Generated files (gitignored)

`resources/environments/<stem>_IRRADIANCE.bin`, `<stem>_PREFILTERED.bin` and `BRDF.png` are created on the first `LoadEnvironment` and can be deleted at any time to force a rebuild.

---

## 13. Conventions, invariants and known limitations

**Lifetime and threading**
- One window, one context, one thread. Every GL-owning object (`Texture`, `FrameBuffer`, `VertexContainer`, `Shader`, and through them `AssetRegistry`, the shadow maps and `Bloom`) must be created after `Init` and destroyed before `Exit`. Destructors check `HasContext()` and skip GL calls once the context is gone.

**State discipline**
- Every pass binds its own target through `FrameBuffer::Bind(true, blend)` or `BindScreen(...)`. Both set depth, stencil, sRGB, viewport and blend from scratch. Shadow-map passes, `Bloom::Apply` and `RenderCubemapFaces` leave an offscreen FBO bound, and `LoadEquirectangularCubemap` calls `BindScreen()` afterwards.
- You must `Bind()` a `VertexContainer` before upload or draw and `Use()` a `Shader` before `SetUniform`. Otherwise these throw `std::logic_error`.
- `Texture` edits never disturb user texture units, because they go through the reserved last unit.

**Data rules**
- Component payloads are ≤ 64 B, trivially copyable, and refer to resources by `UUID`. `UUID(0)` means "none" everywhere.
- The registry is indexed by `UUID` and tolerates dangling references by design: check with `Has*`, because `Get*` throws.
- Scenes store raw payloads, so changing a component struct's layout invalidates existing `.gysc` files.

**Code style** (enforced across the repo)
- Opening braces go on the same line. No comments in code.
- Include order: project headers (`"…"`) first, a blank line, then all external and standard headers as one block.

**Known limitations / TODO**
- Only one shadowed point light, one spotlight and one environment are used per frame. There is no clustered or deferred lighting, no frustum culling and no instancing beyond the shadow geometry shaders.
- Meshes are flattened into one `VertexContainer` per file. There are no per-submesh materials, no tangents and no normal mapping.
- Windows/MSVC only, and glad is still generated for GL 3.3 even though the context is 4.3.
