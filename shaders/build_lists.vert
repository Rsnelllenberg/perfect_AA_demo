#version 450

layout(location = 0) in vec3 inPos;
layout(location = 1) in int  inTriIndex;

out flat int vTriIndex;

uniform mat4 uMVP;

void main() {
    vTriIndex = inTriIndex;
    gl_Position = uMVP * vec4(inPos, 1.0);
}