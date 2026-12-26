#version 460

layout(location = 0) in vec3 v_WorldNormal;
layout(location = 1) in vec3 v_WorldPosition;

layout(location = 0) out vec4 o_Normal;

layout(set = 0, binding = 0, std140) uniform PrepassConstants
{
    mat4 u_View;
    mat4 u_ViewProjection;
} u_Prepass;

void main()
{
    vec3 viewNormal = normalize(mat3(u_Prepass.u_View) * normalize(v_WorldNormal));
    o_Normal = vec4(viewNormal * 0.5 + 0.5, 1.0);
}
