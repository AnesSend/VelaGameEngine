#version 460

layout(location = 0) in vec2 v_TexCoord;
layout(location = 0) out vec4 o_Color;

layout(set = 0, binding = 0) uniform texture2D u_Source;
layout(set = 0, binding = 1) uniform sampler u_Sampler;

layout(push_constant) uniform PushConstants
{
    vec4 u_Params; // x = texel width, y = texel height, z = threshold, w = threshold enabled
} u_Push;

vec3 Sample(vec2 uv)
{
    return texture(sampler2D(u_Source, u_Sampler), uv).rgb;
}

void main()
{
    vec2 texel = u_Push.u_Params.xy;
    vec2 uv = v_TexCoord;

    vec3 sum = Sample(uv) * 4.0;
    sum += (Sample(uv + texel * vec2(-1.0, -1.0)) + Sample(uv + texel * vec2(1.0, -1.0)) +
        Sample(uv + texel * vec2(-1.0, 1.0)) + Sample(uv + texel * vec2(1.0, 1.0))) * 2.0;
    sum += Sample(uv + texel * vec2(-2.0, 0.0)) + Sample(uv + texel * vec2(2.0, 0.0)) +
        Sample(uv + texel * vec2(0.0, -2.0)) + Sample(uv + texel * vec2(0.0, 2.0));
    sum += Sample(uv + texel * vec2(-1.0, -2.0)) + Sample(uv + texel * vec2(1.0, -2.0)) +
        Sample(uv + texel * vec2(-1.0, 2.0)) + Sample(uv + texel * vec2(1.0, 2.0));
    vec3 color = sum / 24.0;

    if (u_Push.u_Params.w > 0.5)
    {
        float brightness = max(color.r, max(color.g, color.b));
        float contribution = max(brightness - u_Push.u_Params.z, 0.0) / max(brightness, 1e-4);
        color *= contribution;
    }

    o_Color = vec4(color, 1.0);
}
