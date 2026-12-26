#version 460

layout(location = 0) in vec2 v_TexCoord;
layout(location = 0) out vec4 o_Color;

layout(set = 0, binding = 0, std140) uniform SSAOConstants
{
    mat4 u_Projection;
    mat4 u_InverseProjection;
    mat4 u_View;
    vec4 u_Params;     // x = radius, y = bias, z = intensity, w = unused
    vec4 u_ScreenSize; // width, height, 1/width, 1/height
} u_SSAO;

layout(set = 0, binding = 1) uniform texture2D u_Depth;
layout(set = 0, binding = 2) uniform texture2D u_Normal;
layout(set = 0, binding = 3) uniform sampler u_Sampler;

const int SAMPLE_COUNT = 16;
const vec3 KERNEL[SAMPLE_COUNT] = vec3[](
    vec3(0.2023, 0.1830, 0.1329), vec3(-0.2954, 0.1172, 0.2265), vec3(0.0891, -0.3148, 0.2836),
    vec3(-0.1219, -0.2004, 0.4462), vec3(0.4114, 0.2359, 0.3411), vec3(-0.4702, -0.0703, 0.4078),
    vec3(0.1830, 0.4012, 0.4603), vec3(0.0622, -0.1041, 0.6753), vec3(-0.3301, 0.4166, 0.5433),
    vec3(0.5137, -0.2905, 0.5084), vec3(-0.6047, 0.2136, 0.4915), vec3(0.2916, 0.6094, 0.6402),
    vec3(-0.1809, -0.5041, 0.7873), vec3(0.7094, 0.3135, 0.5867), vec3(-0.7371, -0.2404, 0.6047),
    vec3(0.1554, 0.7309, 0.7880)
);

float Hash(vec2 p)
{
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

vec3 ReconstructViewPosition(vec2 uv)
{
    float depth = texture(sampler2D(u_Depth, u_Sampler), uv).r;
    vec4 clip = vec4(uv * 2.0 - 1.0, depth, 1.0);
    vec4 viewPosition = u_SSAO.u_InverseProjection * clip;
    return viewPosition.xyz / viewPosition.w;
}

void main()
{
    vec2 uv = v_TexCoord;
    vec3 viewPosition = ReconstructViewPosition(uv);
    vec3 normal = normalize(texture(sampler2D(u_Normal, u_Sampler), uv).xyz * 2.0 - 1.0);

    vec3 randomVector = vec3(Hash(uv * u_SSAO.u_ScreenSize.xy), Hash(uv * u_SSAO.u_ScreenSize.xy + 17.0), 0.0);
    vec3 tangent = normalize(randomVector - normal * dot(randomVector, normal));
    vec3 bitangent = cross(normal, tangent);
    mat3 tbn = mat3(tangent, bitangent, normal);

    float radius = u_SSAO.u_Params.x;
    float bias = u_SSAO.u_Params.y;
    float occlusion = 0.0;

    for (int i = 0; i < SAMPLE_COUNT; ++i)
    {
        vec3 samplePosition = viewPosition + tbn * KERNEL[i] * radius;
        vec4 projected = u_SSAO.u_Projection * vec4(samplePosition, 1.0);
        vec2 sampleUV = projected.xy / projected.w * 0.5 + 0.5;

        if (sampleUV.x < 0.0 || sampleUV.x > 1.0 || sampleUV.y < 0.0 || sampleUV.y > 1.0)
            continue;

        float sampleDepth = ReconstructViewPosition(sampleUV).z;
        float rangeCheck = smoothstep(0.0, 1.0, radius / max(abs(viewPosition.z - sampleDepth), 1e-4));
        occlusion += (sampleDepth >= samplePosition.z + bias ? 1.0 : 0.0) * rangeCheck;
    }

    occlusion /= float(SAMPLE_COUNT);
    float ambientOcclusion = pow(clamp(1.0 - occlusion, 0.0, 1.0), u_SSAO.u_Params.z);
    o_Color = vec4(ambientOcclusion, ambientOcclusion, ambientOcclusion, 1.0);
}
