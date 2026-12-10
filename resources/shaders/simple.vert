#version 430 core
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;

uniform mat4 uModel;
uniform mat3 uNormalMatrix;
uniform mat4 uView;
uniform mat4 uProjection;

out vec3 vViewPosition;
out vec3 vViewNormal;

void main() {
	vec4 viewPosition = uView * uModel * vec4(aPosition, 1.0);
	vViewPosition = viewPosition.xyz;
	vViewNormal = mat3(uView) * uNormalMatrix * aNormal;
	gl_Position = uProjection * viewPosition;
}
