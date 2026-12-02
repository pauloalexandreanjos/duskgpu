#version 450

// Recebido pelo fragment shader
layout(location = 0) out vec2 uv;

// Dados enviados pelo C++
layout(set = 1, binding = 0, std140) uniform SpriteData
{
    vec4 rect;        // x, y, width, height
    vec2 screenSize;  // largura, altura da janela
};

vec2 positions[4] = vec2[](
    vec2(0.0, 0.0),
    vec2(1.0, 0.0),
    vec2(0.0, 1.0),
    vec2(1.0, 1.0)
);

vec2 uvs[4] = vec2[](
    vec2(0.0, 0.0),
    vec2(1.0, 0.0),
    vec2(0.0, 1.0),
    vec2(1.0, 1.0)
);

void main()
{
    // rect:
    // x = rect.x
    // y = rect.y
    // width  = rect.z
    // height = rect.w

    vec2 pixelPosition =
        rect.xy + positions[gl_VertexIndex] * rect.zw;

    // Converte pixels para NDC
    vec2 ndc;

    ndc.x = (pixelPosition.x / screenSize.x) * 2.0 - 1.0;

    ndc.y = 1.0 - (pixelPosition.y / screenSize.y) * 2.0;

    gl_Position = vec4(ndc, 0.0, 1.0);

    uv = uvs[gl_VertexIndex];
}