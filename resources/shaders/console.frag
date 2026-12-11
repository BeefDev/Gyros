#version 430 core

in vec2 textureCoordinates;
in vec4 color;

layout(binding = 0) uniform sampler2D atlas;

out vec4 FragmentColor;

void main() {
	FragmentColor = vec4(color.rgb, color.a * texture(atlas, textureCoordinates).r);
}
