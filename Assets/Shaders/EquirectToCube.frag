#version 460

layout(location = 0) in vec2 v_TexCoord;
layout(location = 0) out vec4 o_Color;

layout(set = 0, binding = 0) uniform texture2D u_Equirect;
layout(set = 0, binding = 1) uniform sampler u_Sampler;

layout(push_constant) uniform PushConstants
{
    vec4 u_Params; // x = face index, y = size, z = roughness, w = unused
} u_Push;

const float PI = 3.14159265359;

vec3 CubeDirection(int face, vec2 uv)
{
    vec2 st = uv * 2.0 - 1.0;
    if (face == 0) return normalize(vec3(1.0, -st.y, -st.x));
    if (face == 1) return normalize(vec3(-1.0, -st.y, st.x));
    if (face == 2) return normalize(vec3(st.x, 1.0, st.y));
    if (face == 3) return normalize(vec3(st.x, -1.0, -st.y));
    if (face == 4) return normalize(vec3(st.x, -st.y, 1.0));
    return normalize(vec3(-st.x, -st.y, -1.0));
}

vec2 DirectionToEquirect(vec3 direction)
{
    float phi = atan(direction.x, direction.z);
    float theta = acos(clamp(direction.y, -1.0, 1.0));
    return vec2(phi / (2.0 * PI) + 0.5, theta / PI);
}

void main()
{
    vec2 faceUV = vec2(v_TexCoord.x, 1.0 - v_TexCoord.y);
    vec3 direction = CubeDirection(int(u_Push.u_Params.x + 0.5), faceUV);
    o_Color = vec4(texture(sampler2D(u_Equirect, u_Sampler), DirectionToEquirect(direction)).rgb, 1.0);
}
