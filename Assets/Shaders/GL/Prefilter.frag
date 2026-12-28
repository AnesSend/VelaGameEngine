#version 400 core

#include "Common.glsl"

in vec2 v_TexCoord;
out vec4 o_Color;

uniform samplerCube u_Environment;
uniform int u_Face;
uniform float u_Roughness;

const int SampleCount = 32;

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
    vec3 normal = CubeDirection(u_Face, v_TexCoord);
    vec3 viewDirection = normal;

    vec3 prefiltered = vec3(0.0);
    float totalWeight = 0.0;

    for (int i = 0; i < SampleCount; ++i)
    {
        vec2 xi = Hammersley(uint(i), uint(SampleCount));
        vec3 halfway = ImportanceSampleGGX(xi, normal, u_Roughness);
        vec3 lightDirection = normalize(2.0 * dot(viewDirection, halfway) * halfway - viewDirection);

        float NdotL = max(dot(normal, lightDirection), 0.0);
        if (NdotL > 0.0)
        {
            prefiltered += textureLod(u_Environment, lightDirection, 0.0).rgb * NdotL;
            totalWeight += NdotL;
        }
    }

    prefiltered = totalWeight > 0.0 ? prefiltered / totalWeight : prefiltered;
    o_Color = vec4(prefiltered, 1.0);
}
