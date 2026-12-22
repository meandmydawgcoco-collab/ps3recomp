#version 450
// The overlay's pixels are premultiplied by their alpha; the pipeline blends them with ONE, ONE_MINUS_SRC_ALPHA.
layout(set = 0, binding = 0) uniform sampler2D picture;
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 colour;
void main() { colour = texture(picture, v_uv); }
