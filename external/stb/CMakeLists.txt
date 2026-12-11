# stb_image + stb_image_write: headers from the fetched stb repo, implementations compiled once here.
add_library(stb_image STATIC stb_image.cpp stb_image_write.cpp)
target_include_directories(stb_image SYSTEM PUBLIC ${stb_SOURCE_DIR})
set_target_properties(stb_image PROPERTIES FOLDER "external")
