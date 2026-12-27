#version 430 core
out vec4 FragmentColor;

layout (binding = 0) uniform sampler2D sceneDepth;

uniform vec3 color;

void main() {
    if (gl_FragCoord.z > texelFetch(sceneDepth, ivec2(gl_FragCoord.xy), 0).r) {
        discard;
    }
    FragmentColor = vec4(color, 1.0);
}
