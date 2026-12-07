# glad: OpenGL 3.3 Core loader (generated with glad 0.1.36)
add_library(glad STATIC src/glad.c)
target_include_directories(glad PUBLIC include)
set_target_properties(glad PROPERTIES FOLDER "external")
