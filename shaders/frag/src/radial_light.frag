#version 450

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

layout(set = 3, binding = 0, std140) uniform LightColor {
    vec4 color;
};

void main() {
    float radius = length((uv - vec2(0.5)) * 2.0);
    float falloff = 1.0 - smoothstep(0.0, 1.0, radius);
    outColor = vec4(color.rgb, color.a * falloff * falloff);
}
