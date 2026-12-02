#version 450

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D texSampler;

void main()
{
    vec2 center = vec2(0.5);
    float radius = 0.5;

    float dist = distance(uv, center);

    float aa = fwidth(dist);

    float alpha = 1.0 - smoothstep(
        radius - aa,
        radius + aa,
        dist
    );

    vec4 color = texture(texSampler, uv);

    color.a *= alpha;

    outColor = color;
}