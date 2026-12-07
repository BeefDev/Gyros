# stb_image: header from the fetched stb repo, implementation compiled once here.
add_library(stb_image STATIC stb_image.cpp)
target_include_directories(stb_image SYSTEM PUBLIC ${stb_SOURCE_DIR})
set_target_properties(stb_image PROPERTIES FOLDER "external")
