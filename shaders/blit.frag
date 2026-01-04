#version 450
in vec2 uv;
out vec4 fragColor;

layout(binding = 0) uniform sampler2D img;

void main() {
    fragColor = texture(img, uv);
}