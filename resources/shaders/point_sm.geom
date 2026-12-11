#version 430 core

layout(triangles, invocations = 6) in;
layout(triangle_strip, max_vertices = 3) out;

uniform mat4 lightSpaceMatrices[6];

out vec3 worldPosition;

void main() {
    for (int i = 0; i < 3; ++i) {
        worldPosition = gl_in[i].gl_Position.xyz;
        gl_Position = lightSpaceMatrices[gl_InvocationID] * gl_in[i].gl_Position;
        gl_Layer = gl_InvocationID;
        EmitVertex();
    }
    EndPrimitive();
}
