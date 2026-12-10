#version 430 core
layout(location = 0) in vec2 aPosition;

out vec2 textureCoordinates;

void main() {
	textureCoordinates = aPosition * 0.5 + 0.5;
	gl_Position = vec4(aPosition, 0.0, 1.0);
}
