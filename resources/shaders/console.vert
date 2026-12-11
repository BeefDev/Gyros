#version 430 core
layout(location = 0) in vec2 aPosition;
layout(location = 1) in vec2 aTextureCoordinates;
layout(location = 2) in vec4 aColor;

uniform vec2 screenSize;

out vec2 textureCoordinates;
out vec4 color;

void main() {
	textureCoordinates = aTextureCoordinates;
	color = aColor;
	gl_Position = vec4(aPosition.x / screenSize.x * 2.0 - 1.0, 1.0 - aPosition.y / screenSize.y * 2.0, 0.0, 1.0);
}
