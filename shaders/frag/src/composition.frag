#version 450

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D scene;
layout(set = 2, binding = 1) uniform sampler2D bloom;

void main()
{
    vec3 original = texture(scene, uv).rgb;
    vec3 glow     = texture(bloom, uv).rgb;

    const float bloomStrength = 1.0;
    vec3 result = original + glow * bloomStrength;

    outColor = vec4(result, 1.0);
}
