#version 450

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;

layout(set = 2, binding = 0) uniform sampler2D tex;
layout(set = 3, binding = 0, std140) uniform HSVData {
    float hue;
    float saturation;
    float value;
};

vec3 rgbToHSV(vec3 color) {
    float maximum = max(color.r, max(color.g, color.b));
    float minimum = min(color.r, min(color.g, color.b));
    float chroma = maximum - minimum;
    float h = 0.0;
    if (chroma > 0.0) {
        if (maximum == color.r) {
            h = (color.g - color.b) / chroma;
        } else if (maximum == color.g) {
            h = (color.b - color.r) / chroma + 2.0;
        } else {
            h = (color.r - color.g) / chroma + 4.0;
        }
        h = fract(h / 6.0);
    }
    float s = maximum > 0.0 ? chroma / maximum : 0.0;
    return vec3(h, s, maximum);
}

vec3 hsvToRGB(vec3 color) {
    vec3 channels = clamp(abs(fract(color.xxx + vec3(0.0, 2.0 / 3.0,
                                                    1.0 / 3.0)) * 6.0 - 3.0)
                          - 1.0, 0.0, 1.0);
    return color.z * mix(vec3(1.0), channels, color.y);
}

void main() {
    vec4 sampled = texture(tex, uv);
    vec3 hsv = rgbToHSV(sampled.rgb);
    hsv.x = fract(hsv.x + hue);
    hsv.y = clamp(hsv.y * saturation, 0.0, 1.0);
    hsv.z = clamp(hsv.z * value, 0.0, 1.0);
    outColor = vec4(hsvToRGB(hsv), sampled.a);
}
