#version 400 core

out vec2 v_TexCoord;

void main()
{
    // Oversized triangle covering the viewport, no vertex buffer required.
    vec2 uv = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    v_TexCoord = uv;
    gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
}
