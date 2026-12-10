# Gyros

## Include order
- Project headers (`"..."`) first, then one blank line, then all external includes (libraries and the standard library) as a single block.

## Project map
- `common.h`: shared aliases (`Gyros::DWORD/QWORD/BYTE`, `Gyros::shared_ptr/make_shared`).
- `Gyros.h/.cpp`: engine entry points (`Init/Exit`, `StartFrame/EndFrame`, `ShouldClose`, `HasContext`, `GetFramebufferSize`, `BindScreen(depth, stencil, srgb)` which binds the window framebuffer and restores viewport/state; `StartFrame` calls it before clearing); owns the GLFW window + GL 4.3 core context (glad is still generated for 3.3 core; regenerate it before calling 4.x functions), the global `EventDispatcher`, the `FreeCamera` and its mouse/WASD controls; defines window event types/payloads.
- `Event.h/.cpp`: `Event` (type + 16-byte payload) and `EventDispatcher` (ordered list of handlers; first returning true consumes).
- `Console.cpp`: background thread waiting on the console input handle + a stop event, reading key events (manual echo/backspace) into a line queue; `Start/Stop/Poll` declared in Gyros.cpp (no header).
- `Camera.h/.cpp`: `FreeCamera` (position, orientation matrix, perspective params) producing view/projection matrices.
- `Mesh.h/.cpp`: `VertexContainer` (VAO+VBO+EBO RAII), vertex layout, indexed draw, `LoadMesh` via Assimp (position+normal), `CreateSphere` (same layout), `CreateFullscreenTriangle` (2D position only).
- `Shader.h/.cpp`: `Shader` program RAII, `LoadShader(path)` loads `path.vert` + `path.frag`, `SetUniform` (requires `Use()`).
- `Texture.h/.cpp`: `Texture` RAII for `TextureType` 2D / 2D array / cubemap (`GetDepth()` = 1 / layer count / 6), format enums, allocation, per-layer or `Texture::ALL_LAYERS` upload, mipmaps, parameters, `Load` (2D only) via stb_image; move assignment deleted; last texture unit reserved for internal binds.
- `FrameBuffer.h/.cpp`: `FrameBuffer` RAII with color/depth/stencil texture attachments, attachment by mip + layer/cube face or `Texture::ALL_LAYERS` (layered), draw-buffer setup, `UpdateState` (depth/stencil/sRGB/viewport). Id 0 is never valid; use `Gyros::BindScreen` for the window.
- `Cubemap.h/.cpp`: `RenderCubemapFaces(target, mip, shader, triangle)` draws one fullscreen pass per face into a cubemap mip (sets the `face` uniform); shared GLSL `CUBEMAP_FACE_VERTEX_SOURCE` and `CUBEMAP_FACE_DIRECTION_SOURCE` (`FaceDirection(p)`, GL face convention). `LoadEquirectangularCubemap(path, faceSize = height/2, generateMipmaps)` turns an HDR panorama into an `RGBA_16F` cubemap with it; calls `BindScreen()` afterwards.
- `IBL.h/.cpp`: bakes split-sum IBL inputs with embedded shaders (ported from `OLD_CONTEXT/`, with fixes): `GenerateIrradianceMap` (32² cubemap, radiance × π, samples a ~64² mip of the source), `GeneratePrefilteredMap` (128², 5 mips, roughness = mip/(mips-1), GGX importance sampling with pdf-based source mip), `GenerateBRDFLUT` (512² `RG_16F`, x = N·V, y = roughness).
- `Bloom.h/.cpp`: `Bloom(width, height, mipCount = 6)` owns a half-resolution `RGBA_16F` mip chain; `Apply(hdrScene)` runs 13-tap downsamples (Karis average on the first) then additive 3×3 tent upsamples (`filterRadius`, aspect-corrected) and returns the chain (result in mip 0). Restricts `GL_TEXTURE_BASE/MAX_LEVEL` to the source mip per pass to avoid feedback loops, restores them after; enables blending only during upsampling. `Resize` recreates the chain. Leaves an offscreen framebuffer bound.
- `main.cpp`: PBR+IBL demo; loads `env.hdr`, bakes irradiance/prefiltered/BRDF LUT, renders into an HDR FrameBuffer (`RGBA_16F` + `DEPTH_24`, resized with the window): skybox (`cube.obj`, depth writes off) then a 7×7 sphere grid (metallic by row, roughness by column) plus an 8th row of emissive spheres (hue around the wheel, intensity 1→64), then `Bloom::Apply` and a tone-map pass to the screen (`bloomStrength` 0.04).
- `resources/shaders`: `simple.*` (Phong in view space), `basic.*` (flat color), `skybox.*` (GLSL 430, `samplerCube` at binding 0, `cameraView`/`cameraProjection`), `pbr.*` (IBL-only PBR, constant material uniforms incl. `emission` (added after AO), irradiance/prefiltered/BRDF LUT at bindings 0/1/2, `prefilteredMaxLod`), `tonemap.*` (fullscreen, `mix(scene, bloom, bloomStrength)` with `bloomImage` at binding 1, then `exposure`, then AgX (display-encoded output, no separate gamma)). `OLD_CONTEXT/`: the user's original PBR/convolution shaders (reference only, not built). `resources/models`: meshes. `resources/environments`: equirectangular `.hdr` panoramas.
- `external/`: glad (GL loader) and the stb_image implementation unit.

### Relations
- Gyros owns the window/context; every GL-owning class (Mesh, Shader, Texture, FrameBuffer) needs it alive, so create them after `Init` and destroy before `Exit` (destructors skip GL calls once the context is gone). `Exit` clears the dispatcher and the Mesh/Shader bound trackers.
- Gyros feeds GLFW callbacks into `EventDispatcher`; its camera handler is the first registered handler. Gyros drives Console (`Start` in Init, `Poll` in StartFrame, `Stop` in Exit).
- FrameBuffer holds `shared_ptr<Texture>` attachments and uses Texture types/formats/sizes; attachments whose texture was moved from are rejected by `UpdateState`/`IsComplete`.
- Bloom uses Texture, FrameBuffer, Shader, Mesh and Cubemap's fullscreen vertex source.
- Cubemap and IBL use Texture, FrameBuffer, Shader, Mesh and Gyros (`BindScreen`); IBL uses Cubemap's face renderer and GLSL snippets.
- main uses Gyros (camera, frame loop, framebuffer size), Mesh, Shader, Texture, FrameBuffer, Cubemap, IBL and Bloom.
- Mesh and Shader keep file-static shadows of the bound VAO/program to enforce Bind/Use before use.
- External libs: GLFW (Gyros.cpp), glad (all GL .cpp files), GLM (Camera, Gyros, Shader, main), stb_image (Texture.cpp), Assimp (Mesh.cpp), Win32 API (Console.cpp).

### Build
- CMake (Windows/MSVC only) fetches GLFW, GLM, stb, Assimp; sources are `GLOB_RECURSE ... CONFIGURE_DEPENDS` over `src/*.cpp` and `include/*.h`, so new files are picked up on the next build (re-run `cmake` if they are not). Build: `cmake --build build --target Gyros --config Debug`.
- Engine loaders (`Shader::LoadShader`, `VertexContainer::LoadMesh`, `Texture::Load`, `LoadEquirectangularCubemap`) use the path exactly as given; resolving paths is the client's job. The demo (`main.cpp`) builds absolute paths from `GYROS_RESOURCE_ROOT` (the repo's absolute path, compiled in by CMake from `CMAKE_SOURCE_DIR`), so the exe works from any working directory.

## TODO before production
- **Replace `GYROS_RESOURCE_ROOT`.** It hard-codes this machine's repo path into the exe, so builds don't work on other machines or after moving the repo. Before shipping, have the client find resources another way (next to the exe, or a packaged/configured location) and remove the define from CMakeLists.txt.