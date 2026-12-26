#version 460

layout(location = 0) in vec2 v_TexCoord;
layout(location = 0) out vec4 o_Color;

layout(set = 0, binding = 0) uniform texture2D u_Source;
layout(set = 0, binding = 1) uniform sampler u_Sampler;

layout(push_constant) uniform PushConstants
{
    vec4 u_Params; // x = texel width, y = texel height, z = radius, w = unused
} u_Push;

void main()
{
    vec2 texel = u_Push.u_Params.xy * u_Push.u_Params.z;
    vec2 uv = v_TexCoord;

    vec3 color = texture(sampler2D(u_Source, u_Sampler), uv).rgb * 4.0;
    color += (texture(sampler2D(u_Source, u_Sampler), uv + vec2(-1.0, 0.0) * texel).rgb +
        texture(sampler2D(u_Source, u_Sampler), uv + vec2(1.0, 0.0) * texel).rgb +
        texture(sampler2D(u_Source, u_Sampler), uv + vec2(0.0, -1.0) * texel).rgb +
        texture(sampler2D(u_Source, u_Sampler), uv + vec2(0.0, 1.0) * texel).rgb) * 2.0;
    color += texture(sampler2D(u_Source, u_Sampler), uv + vec2(-1.0, -1.0) * texel).rgb +
        texture(sampler2D(u_Source, u_Sampler), uv + vec2(1.0, -1.0) * texel).rgb +
        texture(sampler2D(u_Source, u_Sampler), uv + vec2(-1.0, 1.0) * texel).rgb +
        texture(sampler2D(u_Source, u_Sampler), uv + vec2(1.0, 1.0) * texel).rgb;

    o_Color = vec4(color / 16.0, 1.0);
}
