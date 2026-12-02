#version 450

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D scene;

void main()
{
    vec3 color = texture(scene, uv).rgb;
    float brightness = dot(color, vec3(0.2126, 0.7152, 0.0722));

    // Fade highlights in over the upper 30% of the SDR range.
    float contribution = smoothstep(0.7, 1.0, brightness);
    outColor = vec4(color * contribution, 1.0);
}
