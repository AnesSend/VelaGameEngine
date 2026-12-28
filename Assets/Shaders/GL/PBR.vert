#version 400 core

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec3 a_Normal;
layout(location = 2) in vec2 a_TexCoord;
layout(location = 3) in vec4 a_Tangent;

out vec3 v_WorldPosition;
out vec3 v_Normal;
out vec2 v_TexCoord;
out vec4 v_Tangent;

uniform mat4 u_Model;
uniform mat4 u_ViewProjection;
uniform mat3 u_NormalMatrix;

void main()
{
    vec4 worldPosition = u_Model * vec4(a_Position, 1.0);
    v_WorldPosition = worldPosition.xyz;
    v_Normal = normalize(u_NormalMatrix * a_Normal);
    v_Tangent = vec4(normalize(u_NormalMatrix * a_Tangent.xyz), a_Tangent.w);
    v_TexCoord = a_TexCoord;
    gl_Position = u_ViewProjection * worldPosition;
}
