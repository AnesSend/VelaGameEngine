#version 460

layout(location = 0) in vec2 v_TexCoord;
layout(location = 0) out vec4 o_Color;

layout(set = 0, binding = 0) uniform texture2D u_Source;
layout(set = 0, binding = 1) uniform sampler u_Sampler;

layout(push_constant) uniform PushConstants
{
    vec4 u_Params; // w = 1 when the swapchain is an sRGB format
} u_Push;

void main()
{
    vec3 color = texture(sampler2D(u_Source, u_Sampler), v_TexCoord).rgb;
    if (u_Push.u_Params.w > 0.5)
        color = pow(color, vec3(2.2));
    o_Color = vec4(color, 1.0);
}
