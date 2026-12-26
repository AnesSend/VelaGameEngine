#version 460

layout(location = 0) out vec2 v_TexCoord;

void main()
{
    // Oversized triangle covering the viewport, no vertex buffer required.
    vec2 uv = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    v_TexCoord = vec2(uv.x, 1.0 - uv.y);
    gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
}
