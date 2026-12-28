#version 400 core

#include "Common.glsl"

in vec2 v_TexCoord;
layout(location = 0) out vec4 o_Color;

uniform sampler2D u_HDR;

uniform vec4 u_Params; // x = exposure, y = bloom intensity, z = tone mapping mode, w = gamma

void main()
{
    // The HDR target is stored bottom-up like every GL target. Sampling it flipped
    // stores the LDR image top-down, which is what Dear ImGui and PNG rows expect.
    vec2 uv = vec2(v_TexCoord.x, 1.0 - v_TexCoord.y);
    vec3 color = texture(u_HDR, uv).rgb * u_Params.x;

    int mode = int(u_Params.z + 0.5);
    if (mode == 0)
        color = ACESFilm(color);
    else if (mode == 1)
        color = ReinhardTonemap(color);
    else
        color = clamp(color, 0.0, 1.0);

    color = pow(color, vec3(1.0 / max(u_Params.w, 1.0)));
    o_Color = vec4(color, 1.0);
}
