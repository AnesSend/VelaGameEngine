#version 460

layout(location = 0) in vec3 a_Position;

layout(push_constant) uniform PushConstants
{
    mat4 u_Model;
    mat4 u_LightViewProjection;
} u_Push;

void main()
{
    gl_Position = u_Push.u_LightViewProjection * u_Push.u_Model * vec4(a_Position, 1.0);
}
