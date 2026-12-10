#version 430 core
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;

out vec3 worldPosition;
out vec3 worldNormal;

uniform mat4 model;
uniform mat3 normalMatrix;
uniform mat4 cameraView;
uniform mat4 cameraProjection;

void main() {
	vec4 position = model * vec4(aPosition, 1.0);
	worldPosition = position.xyz;
	worldNormal = normalMatrix * aNormal;
	gl_Position = cameraProjection * cameraView * position;
}
