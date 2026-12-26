#version 460

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec3 a_Normal;
layout(location = 2) in vec2 a_TexCoord;
layout(location = 3) in vec4 a_Tangent;

layout(location = 0) out vec3 v_WorldPosition;
layout(location = 1) out vec3 v_Normal;
layout(location = 2) out vec2 v_TexCoord;
layout(location = 3) out vec4 v_Tangent;

layout(set = 0, binding = 0, std140) uniform FrameConstants
{
    mat4 u_View;
    mat4 u_Projection;
    mat4 u_ViewProjection;
} u_Frame;

layout(push_constant) uniform PushConstants
{
    mat4 u_Model;
} u_Push;

void main()
{
    vec4 worldPosition = u_Push.u_Model * vec4(a_Position, 1.0);
    v_WorldPosition = worldPosition.xyz;
    v_Normal = normalize(mat3(u_Push.u_Model) * a_Normal);
    v_TexCoord = a_TexCoord;
    v_Tangent = vec4(normalize(mat3(u_Push.u_Model) * a_Tangent.xyz), a_Tangent.w);
    gl_Position = u_Frame.u_ViewProjection * worldPosition;
}
