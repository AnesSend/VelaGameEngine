#version 460

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec3 a_Normal;

layout(location = 0) out vec3 v_WorldNormal;
layout(location = 1) out vec3 v_WorldPosition;

layout(set = 0, binding = 0, std140) uniform PrepassConstants
{
    mat4 u_View;
    mat4 u_ViewProjection;
} u_Prepass;

layout(push_constant) uniform PushConstants
{
    mat4 u_Model;
} u_Push;

void main()
{
    vec4 worldPosition = u_Push.u_Model * vec4(a_Position, 1.0);
    v_WorldPosition = worldPosition.xyz;
    v_WorldNormal = normalize(mat3(u_Push.u_Model) * a_Normal);
    gl_Position = u_Prepass.u_ViewProjection * worldPosition;
}
