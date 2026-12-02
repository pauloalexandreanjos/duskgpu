#version 450

layout(set = 1, binding = 0, std140) uniform RectData {
    vec4 rect;
    vec2 screenSize;
};

const vec2 corners[4] = vec2[](
    vec2(0.0, 0.0),
    vec2(1.0, 0.0),
    vec2(0.0, 1.0),
    vec2(1.0, 1.0)
);

void main() {
    vec2 pixelPosition = rect.xy + corners[gl_VertexIndex] * rect.zw;
    vec2 ndc = vec2(
        pixelPosition.x / screenSize.x * 2.0 - 1.0,
        1.0 - pixelPosition.y / screenSize.y * 2.0
    );
    gl_Position = vec4(ndc, 0.0, 1.0);
}
