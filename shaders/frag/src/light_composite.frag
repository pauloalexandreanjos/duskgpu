#version 450

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D tex;
layout(set = 3, binding = 0, std140) uniform LightIntensity {
    float intensity;
};

void main() {
    vec4 light = texture(tex, uv);
    outColor = vec4(light.rgb * intensity, light.a);
}
