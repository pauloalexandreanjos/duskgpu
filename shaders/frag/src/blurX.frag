#version 450

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D scene;

layout(set = 1, binding = 0, std140) uniform BlurData
{
    vec2 texelSize;
};

void main()
{
    vec3 color = vec3(0.0);

    color += texture(scene, uv + vec2(-12.0 * texelSize.x, 0)).rgb * 0.125;
    color += texture(scene, uv + vec2(-6.0 * texelSize.x, 0)).rgb * 0.225;
    color += texture(scene, uv).rgb * 0.3;
    color += texture(scene, uv + vec2( 6.0 * texelSize.x, 0)).rgb * 0.225;
    color += texture(scene, uv + vec2(12.0 * texelSize.x, 0)).rgb * 0.125;

    outColor = vec4(color, 1.0);
}
