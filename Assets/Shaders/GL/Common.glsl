// Shared declarations for the OpenGL 4.0 shaders.
//
// The uniform blocks mirror Vela::FrameConstants and Vela::MaterialConstants in
// Engine/src/Vela/Renderer/RendererTypes.h, so both backends describe a scene with
// the same std140 layout. Keep the field order in sync with that header.

const float PI = 3.14159265359;

const int MaxPointLights = 64;
const int ShadowCascadeCount = 3;

const int FlagAlbedoMap = 1;
const int FlagNormalMap = 2;
const int FlagMetallicRoughnessMap = 4;
const int FlagOcclusionMap = 8;
const int FlagEmissiveMap = 16;

// Fixed texture units, assigned once after the program is linked.
const int UnitAlbedo = 0;
const int UnitNormal = 1;
const int UnitMetallicRoughness = 2;
const int UnitOcclusion = 3;
const int UnitEmissive = 4;
const int UnitIrradiance = 5;
const int UnitPrefiltered = 6;
const int UnitBRDFLut = 7;
const int UnitEnvironment = 8;
const int UnitShadowMap = 9;

layout(std140) uniform FrameConstants
{
    mat4 u_View;
    mat4 u_Projection;
    mat4 u_ViewProjection;
    mat4 u_InverseViewProjection;
    mat4 u_ShadowMatrices[3];
    vec4 u_CameraPosition;
    vec4 u_DirectionalDirection;
    vec4 u_DirectionalColor;
    vec4 u_CascadeSplits;
    vec4 u_ShadowParams;
    vec4 u_SSAOParams;
    vec4 u_FogParams;
    vec4 u_SkyParams;
    vec4 u_ScreenParams;
    vec4 u_PointLightData[128];
} u_Frame;

layout(std140) uniform MaterialConstants
{
    vec4 u_Albedo;
    vec4 u_Emissive;
    vec4 u_Params;  // metallic, roughness, normal strength, opacity
    vec4 u_Tiling;  // tiling x, tiling y, texture flag mask, unused
} u_Material;

float DistributionGGX(vec3 N, vec3 H, float roughness)
{
    float a = roughness * roughness;
    float a2 = a * a;
    float NdotH = max(dot(N, H), 0.0);
    float denominator = NdotH * NdotH * (a2 - 1.0) + 1.0;
    return a2 / max(PI * denominator * denominator, 1e-6);
}

float GeometrySchlickGGX(float NdotV, float roughness)
{
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    return NdotV / (NdotV * (1.0 - k) + k);
}

float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness)
{
    return GeometrySchlickGGX(max(dot(N, V), 0.0), roughness) *
        GeometrySchlickGGX(max(dot(N, L), 0.0), roughness);
}

vec3 FresnelSchlick(float cosTheta, vec3 F0)
{
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

vec3 FresnelSchlickRoughness(float cosTheta, vec3 F0, float roughness)
{
    return F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

vec3 ACESFilm(vec3 color)
{
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((color * (a * color + b)) / (color * (c * color + d) + e), 0.0, 1.0);
}

vec3 ReinhardTonemap(vec3 color)
{
    return color / (color + vec3(1.0));
}

// Direction of a cube map texel, matching the order of GL_TEXTURE_CUBE_MAP_* faces.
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
