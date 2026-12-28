#version 400 core

layout(location = 0) out vec4 o_Depth;

// Depth only: the shadow pass stores the window-space depth so the PBR pass can
// compare against it without sampling a depth attachment.
void main()
{
    o_Depth = vec4(gl_FragCoord.z);
}
