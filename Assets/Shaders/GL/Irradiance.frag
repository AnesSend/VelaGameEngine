#version 400 core

#include "Common.glsl"

in vec2 v_TexCoord;
out vec4 o_Color;

uniform samplerCube u_Environment;
uniform int u_Face;

const int SampleCount = 64;

vec3 TangentToWorld(vec3 tangent, vec3 normal)
{
    vec3 up = abs(normal.y) < 0.999 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    vec3 tangentAxis = normalize(cross(up, normal));
    vec3 bitangent = cross(normal, tangentAxis);
    return normalize(tangentAxis * tangent.x + bitangent * tangent.y + normal * tangent.z);
}

void main()
{
    vec3 normal = CubeDirection(u_Face, v_TexCoord);
    vec3 irradiance = vec3(0.0);

    for (int i = 0; i < SampleCount; ++i)
    {
        float phi = 2.0 * PI * (float(i) + 0.5) / float(SampleCount);
        float cosTheta = sqrt((float(i) + 0.5) / float(SampleCount));
        float sinTheta = sqrt(1.0 - cosTheta * cosTheta);
        vec3 sampleDirection = TangentToWorld(vec3(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta), normal);
        irradiance += texture(u_Environment, sampleDirection).rgb;
    }

    irradiance *= PI / float(SampleCount);
    o_Color = vec4(irradiance, 1.0);
}
