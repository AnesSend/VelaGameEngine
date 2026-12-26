#version 460

layout(location = 0) in vec2 v_TexCoord;
layout(location = 0) out vec4 o_Color;

layout(set = 0, binding = 0) uniform textureCube u_Environment;
layout(set = 0, binding = 1) uniform sampler u_Sampler;

layout(push_constant) uniform PushConstants
{
    vec4 u_Params; // x = face index, y = size, z = unused, w = unused
} u_Push;

const float PI = 3.14159265359;
const int SAMPLE_COUNT = 256;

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

vec3 TangentToWorld(vec3 tangent, vec3 normal)
{
    vec3 up = abs(normal.y) < 0.999 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    vec3 tangentAxis = normalize(cross(up, normal));
    vec3 bitangent = cross(normal, tangentAxis);
    return normalize(tangentAxis * tangent.x + bitangent * tangent.y + normal * tangent.z);
}

void main()
{
    int face = int(u_Push.u_Params.x + 0.5);
    vec2 faceUV = vec2(v_TexCoord.x, 1.0 - v_TexCoord.y);
    vec3 normal = CubeDirection(face, faceUV);
    vec3 irradiance = vec3(0.0);

    for (int i = 0; i < SAMPLE_COUNT; ++i)
    {
        float phi = 2.0 * PI * (float(i) + 0.5) / float(SAMPLE_COUNT);
        float cosTheta = sqrt((float(i) + 0.5) / float(SAMPLE_COUNT));
        float sinTheta = sqrt(1.0 - cosTheta * cosTheta);
        vec3 sampleDirection = TangentToWorld(vec3(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta), normal);
        irradiance += texture(samplerCube(u_Environment, u_Sampler), sampleDirection).rgb;
    }

    irradiance *= PI / float(SAMPLE_COUNT);
    o_Color = vec4(irradiance, 1.0);
}
