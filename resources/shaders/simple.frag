#version 330 core
in vec3 vViewPosition;
in vec3 vViewNormal;

uniform mat4 uView;

out vec4 fragColor;

const float MATERIAL_AMBIENT = 0.1;
const vec3 MATERIAL_DIFFUSE = vec3(1.0, 0.5, 0.2);
const vec3 MATERIAL_SPECULAR = vec3(0.5);
const float MATERIAL_SHININESS = 32.0;

const vec3 LIGHT_DIRECTION = vec3(-0.4, -1.0, -0.6);
const vec3 LIGHT_COLOR = vec3(1.0);

void main() {
	vec3 n = normalize(vViewNormal);
	vec3 l = normalize(-(mat3(uView) * LIGHT_DIRECTION));
	vec3 v = normalize(-vViewPosition);
	vec3 r = reflect(-l, n);

	vec3 ambient = MATERIAL_AMBIENT * MATERIAL_DIFFUSE;
	vec3 diffuse = max(dot(n, l), 0.0) * MATERIAL_DIFFUSE;
	vec3 specular = pow(max(dot(r, v), 0.0), MATERIAL_SHININESS) * MATERIAL_SPECULAR;

	fragColor = vec4((ambient + diffuse + specular) * LIGHT_COLOR, 1.0);
}
