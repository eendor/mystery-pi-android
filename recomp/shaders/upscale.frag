#version 450
// Catmull-Rom bicubic upscale of a software-drawn screen, in nine bilinear taps.
layout(location = 0) in vec2 v_texcoord;
layout(location = 1) in vec4 v_color;
layout(set = 0, binding = 0) uniform sampler2D image;
layout(location = 0) out vec4 color;

void main() {
    vec2 size = vec2(textureSize(image, 0));
    vec2 at = v_texcoord * size;
    vec2 t1 = floor(at - 0.5) + 0.5;
    vec2 f = at - t1;
    vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    vec2 w3 = f * f * (-0.5 + 0.5 * f);
    vec2 w12 = w1 + w2;
    vec2 t0 = (t1 - 1.0) / size;
    vec2 t3 = (t1 + 2.0) / size;
    vec2 t12 = (t1 + w2 / w12) / size;
    vec4 c = vec4(0.0);
    c += texture(image, vec2(t0.x, t0.y)) * w0.x * w0.y;
    c += texture(image, vec2(t12.x, t0.y)) * w12.x * w0.y;
    c += texture(image, vec2(t3.x, t0.y)) * w3.x * w0.y;
    c += texture(image, vec2(t0.x, t12.y)) * w0.x * w12.y;
    c += texture(image, vec2(t12.x, t12.y)) * w12.x * w12.y;
    c += texture(image, vec2(t3.x, t12.y)) * w3.x * w12.y;
    c += texture(image, vec2(t0.x, t3.y)) * w0.x * w3.y;
    c += texture(image, vec2(t12.x, t3.y)) * w12.x * w3.y;
    c += texture(image, vec2(t3.x, t3.y)) * w3.x * w3.y;
    color = clamp(c, 0.0, 1.0) * v_color;
}
