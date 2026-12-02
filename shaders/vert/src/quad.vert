#version 450

layout(set = 1, binding = 0, std140) uniform QuadData {
    vec4 vertices[4];
    vec2 screenSize;
};

void main() {
    vec2 pixelPosition = vertices[gl_VertexIndex].xy;
    vec2 ndc = vec2(
        pixelPosition.x / screenSize.x * 2.0 - 1.0,
        1.0 - pixelPosition.y / screenSize.y * 2.0
    );
    gl_Position = vec4(ndc, 0.0, 1.0);
}
