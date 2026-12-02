#version 450

layout(set = 1, binding = 0, std140) uniform SpriteData {
    vec4 destRect;
    vec2 screenSize;
} sprite;

layout(location = 0) out vec2 uv;

const vec2 positions[4] = vec2[](
    vec2(0.0, 0.0),
    vec2(1.0, 0.0),
    vec2(0.0, 1.0),
    vec2(1.0, 1.0)
);

void main()
{
    vec2 p = positions[gl_VertexIndex];

    vec2 pixel = sprite.destRect.xy +
                 p * sprite.destRect.zw;

    vec2 ndc = pixel / sprite.screenSize * 2.0 - 1.0;
    ndc.y = -ndc.y;

    gl_Position = vec4(ndc, 0.0, 1.0);
    uv = p;
}