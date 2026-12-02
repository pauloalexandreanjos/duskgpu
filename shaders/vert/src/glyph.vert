
#version 450

layout(location = 0) out vec2 uv;

layout(set = 1, binding = 0, std140) uniform SpriteData
{
    vec4 destRect;    // x, y, width, height
    vec4 sourceRect;  // x, y, width, height, em pixels
    vec2 screenSize;
    vec2 textureSize;
};

const vec2 corners[4] = vec2[](
    vec2(0.0, 0.0),
    vec2(1.0, 0.0),
    vec2(0.0, 1.0),
    vec2(1.0, 1.0)
);

void main()
{
    vec2 corner = corners[gl_VertexIndex];

    // Posição em pixels na tela.
    vec2 pixelPos =
        destRect.xy + corner * destRect.zw;

    // Coordenadas normalizadas do dispositivo.
    vec2 ndc = (pixelPos / screenSize) * 2.0 - 1.0;

    // SDL usa origem superior esquerda para a tela.
    ndc.y = -ndc.y;

    gl_Position = vec4(ndc, 0.0, 1.0);

    // Coordenadas normalizadas do atlas.
    vec2 pixelUV =
        sourceRect.xy + corner * sourceRect.zw;

    uv = pixelUV / textureSize;
}
