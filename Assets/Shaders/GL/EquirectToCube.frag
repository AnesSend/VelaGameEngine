#version 400 core

#include "Common.glsl"

in vec2 v_TexCoord;
out vec4 o_Color;

uniform sampler2D u_Equirect;
uniform int u_Face;

vec2 DirectionToEquirect(vec3 direction)
{
    float phi = atan(direction.x, direction.z);
    float theta = acos(clamp(direction.y, -1.0, 1.0));
    return vec2(phi / (2.0 * PI) + 0.5, theta / PI);
}

void main()
{
    vec3 direction = CubeDirection(u_Face, v_TexCoord);
    o_Color = vec4(texture(u_Equirect, DirectionToEquirect(direction)).rgb, 1.0);
}
