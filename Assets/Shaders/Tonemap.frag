#version 460

layout(location = 0) in vec2 v_TexCoord;
layout(location = 0) out vec4 o_Color;

layout(set = 0, binding = 0) uniform texture2D u_HDR;
layout(set = 0, binding = 1) uniform texture2D u_Bloom;
layout(set = 0, binding = 2) uniform sampler u_Sampler;

layout(push_constant) uniform PushConstants
{
    vec4 u_Params; // x = exposure, y = bloom intensity, z = tone mapping mode, w = gamma
} u_Push;

vec3 ACESFilm(vec3 color)
{
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((color * (a * color + b)) / (color * (c * color + d) + e), 0.0, 1.0);
}

vec3 Reinhard(vec3 color)
{
    return color / (color + vec3(1.0));
}

void main()
{
    vec3 color = texture(sampler2D(u_HDR, u_Sampler), v_TexCoord).rgb;
    vec3 bloom = texture(sampler2D(u_Bloom, u_Sampler), v_TexCoord).rgb;
    color += bloom * u_Push.u_Params.y;
    color *= u_Push.u_Params.x;

    int mode = int(u_Push.u_Params.z + 0.5);
    if (mode == 0)
        color = ACESFilm(color);
    else if (mode == 1)
        color = Reinhard(color);
    else
        color = clamp(color, 0.0, 1.0);

    color = pow(color, vec3(1.0 / max(u_Push.u_Params.w, 1.0)));
    o_Color = vec4(color, 1.0);
}
