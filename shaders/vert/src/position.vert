
#version 450

layout(location = 0) out vec2 uv;

layout(set = 1, binding = 0, std140) uniform SpriteData {
    vec4 destRect;
    vec4 sourceRect;
    vec2 screenSize;
    vec2 textureSize;
    float rotationDegrees;
};

const vec2 positions[4] = vec2[](
    vec2(0.0, 0.0),
    vec2(1.0, 0.0),
    vec2(0.0, 1.0),
    vec2(1.0, 1.0)
);

void main()
{
    vec2 corner = positions[gl_VertexIndex];

    // Posição do sprite na tela
    vec2 pixelPosition = destRect.xy + corner * destRect.zw;
    if (rotationDegrees != 0.0) {
        vec2 localPosition = (corner - vec2(0.5)) * destRect.zw;
        float angle = radians(rotationDegrees);
        float s = sin(angle);
        float c = cos(angle);
        pixelPosition = destRect.xy + 0.5 * destRect.zw +
            vec2(c * localPosition.x - s * localPosition.y,
                 s * localPosition.x + c * localPosition.y);
    }

    vec2 ndc;
    ndc.x = pixelPosition.x / screenSize.x * 2.0 - 1.0;
    ndc.y = 1.0 - pixelPosition.y / screenSize.y * 2.0;

    gl_Position = vec4(ndc, 0.0, 1.0);

    // Coordenadas UV do recorte da textura
    uv = (sourceRect.xy + corner * sourceRect.zw)
         / textureSize;
}
