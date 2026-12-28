#version 400 core

#include "Common.glsl"

in vec2 v_TexCoord;
layout(location = 0) out vec4 o_Color;

uniform samplerCube u_Environment;

void main()
{
    vec2 ndc = v_TexCoord * 2.0 - 1.0;
    vec4 worldPosition = u_Frame.u_InverseViewProjection * vec4(ndc, 1.0, 1.0);
    vec3 direction = normalize(worldPosition.xyz / worldPosition.w - u_Frame.u_CameraPosition.xyz);
    vec3 color = textureLod(u_Environment, direction, 0.0).rgb * u_Frame.u_SkyParams.x;
    o_Color = vec4(color, 1.0);
}
