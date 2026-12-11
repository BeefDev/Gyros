cmake_minimum_required(VERSION 3.24)
project(Gyros LANGUAGES C CXX)

if(NOT WIN32)
    message(FATAL_ERROR "Gyros only supports Windows.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# ---------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------
include(FetchContent)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

# GLFW
set(GLFW_BUILD_DOCS     OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS    OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL        OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG        3.4
    GIT_SHALLOW    TRUE
)

# GLM (header-only)
set(GLM_BUILD_TESTS   OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_LIBRARY OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    glm
    GIT_REPOSITORY https://github.com/g-truc/glm.git
    GIT_TAG        1.0.3
    GIT_SHALLOW    TRUE
)

# stb (no CMake project; pinned commit, populated only)
FetchContent_Declare(
    stb
    URL https://github.com/nothings/stb/archive/6b5799bae8a1fe3792691ef4b72ae26434c3e799.zip
)

# Assimp (static, no tools/tests, only common importers, no exporters)
set(ASSIMP_BUILD_TESTS                    OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_ASSIMP_TOOLS             OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_SAMPLES                  OFF CACHE BOOL "" FORCE)
set(ASSIMP_INSTALL                        OFF CACHE BOOL "" FORCE)
set(ASSIMP_WARNINGS_AS_ERRORS             OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_ZLIB                     ON  CACHE BOOL "" FORCE)
set(ASSIMP_NO_EXPORT                      ON  CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_ALL_IMPORTERS_BY_DEFAULT OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_OBJ_IMPORTER             ON  CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_FBX_IMPORTER             ON  CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_GLTF_IMPORTER            ON  CACHE BOOL "" FORCE)

FetchContent_Declare(
    assimp
    GIT_REPOSITORY https://github.com/assimp/assimp.git
    GIT_TAG        v6.0.6
    GIT_SHALLOW    TRUE
)

FetchContent_MakeAvailable(glfw glm stb assimp)

add_subdirectory(external/glad)
add_subdirectory(external/stb)

foreach(dep_target glfw assimp zlibstatic)
    if(TARGET ${dep_target})
        set_target_properties(${dep_target} PROPERTIES FOLDER "external")
    endif()
endforeach()

# ---------------------------------------------------------------------------
# Executable
# ---------------------------------------------------------------------------
file(GLOB_RECURSE GYROS_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/*.cpp)
file(GLOB_RECURSE GYROS_HEADERS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/include/*.h ${CMAKE_SOURCE_DIR}/include/*.hpp)
file(GLOB_RECURSE GYROS_PRIVATE_HEADERS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/*.h)

add_executable(Gyros ${GYROS_SOURCES} ${GYROS_HEADERS} ${GYROS_PRIVATE_HEADERS})

target_include_directories(Gyros PRIVATE ${CMAKE_SOURCE_DIR}/include)
target_link_libraries(Gyros PRIVATE glfw glad glm::glm stb_image assimp::assimp opengl32)
target_compile_definitions(Gyros PRIVATE GLFW_INCLUDE_NONE NOMINMAX WIN32_LEAN_AND_MEAN GYROS_RESOURCE_ROOT="${CMAKE_SOURCE_DIR}")

if(MSVC)
    target_compile_options(Gyros PRIVATE /W4 /permissive- /utf-8 /MP)
endif()

source_group(TREE ${CMAKE_SOURCE_DIR}/src     PREFIX "src"     FILES ${GYROS_SOURCES} ${GYROS_PRIVATE_HEADERS})
source_group(TREE ${CMAKE_SOURCE_DIR}/include PREFIX "include" FILES ${GYROS_HEADERS})

set_property(DIRECTORY ${CMAKE_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT Gyros)
set_target_properties(Gyros PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
