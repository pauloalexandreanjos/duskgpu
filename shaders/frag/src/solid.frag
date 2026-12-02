#version 450

layout(set = 3, binding = 0, std140) uniform SolidColor {
    vec4 color;
};

layout(location = 0) out vec4 outColor;

void main() {
    outColor = color;
}
