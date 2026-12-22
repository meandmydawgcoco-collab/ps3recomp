#version 450
// A rectangle of the screen (rect, in clip space: x0, y0, x1, y1) showing the top-left uv.xy of the overlay picture.
layout(push_constant) uniform Place { vec4 rect; vec4 uv; } place;
layout(location = 0) out vec2 v_uv;
void main()
{
    vec2 corner = vec2(float(gl_VertexIndex & 1), float(gl_VertexIndex >> 1));
    v_uv = corner * place.uv.xy;
    gl_Position = vec4(mix(place.rect.xy, place.rect.zw, corner), 0.0, 1.0);
}
