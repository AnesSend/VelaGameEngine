#version 460

layout(location = 0) in vec2 v_TexCoord;
layout(location = 0) out vec4 o_Color;

layout(set = 0, binding = 0) uniform texture2D u_Source;
layout(set = 0, binding = 1) uniform sampler u_Sampler;

layout(push_constant) uniform PushConstants
{
    vec4 u_Params; // x = texel width, y = texel height
} u_Push;

void main()
{
    vec2 texel = u_Push.u_Params.xy;
    float result = 0.0;
    for (int x = -2; x < 2; ++x)
    {
        for (int y = -2; y < 2; ++y)
        {
            result += texture(sampler2D(u_Source, u_Sampler), v_TexCoord + vec2(float(x), float(y)) * texel).r;
        }
    }
    result /= 16.0;
    o_Color = vec4(result, result, result, 1.0);
}
