#version 460

layout(location = 0) in vec2 v_TexCoord;
layout(location = 0) out vec4 o_Color;

layout(set = 0, binding = 0) uniform textureCube u_Environment;
layout(set = 0, binding = 1) uniform sampler u_Sampler;

layout(push_constant) uniform PushConstants
{
    vec4 u_Params; // x = face index, y = size, z = roughness, w = unused
} u_Push;

const float PI = 3.14159265359;
const int SAMPLE_COUNT = 128;

vec3 CubeDirection(int face, vec2 uv)
{
    vec2 st = uv * 2.0 - 1.0;
    if (face == 0) return normalize(vec3(1.0, -st.y, -st.x));
    if (face == 1) return normalize(vec3(-1.0, -st.y, st.x));
    if (face == 2) return normalize(vec3(st.x, 1.0, st.y));
    if (face == 3) return normalize(vec3(st.x, -1.0, -st.y));
    if (face == 4) return normalize(vec3(st.x, -st.y, 1.0));
    return normalize(vec3(-st.x, -st.y, -1.0));
}

float RadicalInverseVanDerCorput(uint bits)
{
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
    bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
    bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
    bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
    return float(bits) * 2.3283064365386963e-10;
}

vec2 Hammersley(uint index, uint count)
{
    return vec2(float(index) / float(count), RadicalInverseVanDerCorput(index));
}

vec3 ImportanceSampleGGX(vec2 xi, vec3 normal, float roughness)
{
    float a = roughness * roughness;
    float phi = 2.0 * PI * xi.x;
    float cosTheta = sqrt((1.0 - xi.y) / (1.0 + (a * a - 1.0) * xi.y));
    float sinTheta = sqrt(1.0 - cosTheta * cosTheta);

    vec3 halfway = vec3(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta);

    vec3 up = abs(normal.z) < 0.999 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
    vec3 tangent = normalize(cross(up, normal));
    vec3 bitangent = cross(normal, tangent);

    return normalize(tangent * halfway.x + bitangent * halfway.y + normal * halfway.z);
}

void main()
{
    int face = int(u_Push.u_Params.x + 0.5);
    float roughness = u_Push.u_Params.z;
    vec2 faceUV = vec2(v_TexCoord.x, 1.0 - v_TexCoord.y);
    vec3 normal = CubeDirection(face, faceUV);
    vec3 viewDirection = normal;

    vec3 prefiltered = vec3(0.0);
    float totalWeight = 0.0;

    for (int i = 0; i < SAMPLE_COUNT; ++i)
    {
        vec2 xi = Hammersley(uint(i), uint(SAMPLE_COUNT));
        vec3 halfway = ImportanceSampleGGX(xi, normal, roughness);
        vec3 lightDirection = normalize(2.0 * dot(viewDirection, halfway) * halfway - viewDirection);

        float NdotL = max(dot(normal, lightDirection), 0.0);
        if (NdotL > 0.0)
        {
            prefiltered += texture(samplerCube(u_Environment, u_Sampler), lightDirection).rgb * NdotL;
            totalWeight += NdotL;
        }
    }

    prefiltered = totalWeight > 0.0 ? prefiltered / totalWeight : prefiltered;
    o_Color = vec4(prefiltered, 1.0);
}
