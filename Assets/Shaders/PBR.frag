#version 460

layout(location = 0) in vec3 v_WorldPosition;
layout(location = 1) in vec3 v_Normal;
layout(location = 2) in vec2 v_TexCoord;
layout(location = 3) in vec4 v_Tangent;

layout(location = 0) out vec4 o_Color;

layout(set = 0, binding = 0, std140) uniform FrameConstants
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

layout(set = 0, binding = 1) uniform texture2DArray u_ShadowMaps;
layout(set = 0, binding = 2) uniform texture2D u_AOTexture;
layout(set = 0, binding = 3) uniform sampler u_ClampSampler;

layout(set = 1, binding = 0) uniform textureCube u_Irradiance;
layout(set = 1, binding = 1) uniform textureCube u_Prefiltered;
layout(set = 1, binding = 2) uniform texture2D u_BRDFLut;
layout(set = 1, binding = 3) uniform textureCube u_Environment;
layout(set = 1, binding = 4) uniform sampler u_IBLSampler;

layout(set = 2, binding = 0, std140) uniform MaterialConstants
{
    vec4 Albedo;
    vec4 Emissive;
    vec4 Params;
    vec4 Tiling;
} u_Material;

layout(set = 2, binding = 1) uniform texture2D u_AlbedoMap;
layout(set = 2, binding = 2) uniform texture2D u_NormalMap;
layout(set = 2, binding = 3) uniform texture2D u_MetallicRoughnessMap;
layout(set = 2, binding = 4) uniform texture2D u_OcclusionMap;
layout(set = 2, binding = 5) uniform texture2D u_EmissiveMap;
layout(set = 2, binding = 6) uniform sampler u_MaterialSampler;

layout(push_constant) uniform PushConstants
{
    mat4 u_Model;
} u_Push;

const float PI = 3.14159265359;
const int FLAG_ALBEDO_MAP = 1;
const int FLAG_NORMAL_MAP = 2;
const int FLAG_METALLIC_ROUGHNESS_MAP = 4;
const int FLAG_OCCLUSION_MAP = 8;
const int FLAG_EMISSIVE_MAP = 16;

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

float SampleShadow(vec3 worldPosition, vec3 normal, float viewDepth)
{
    float cascadeCount = u_Frame.u_CascadeSplits.w;
    int cascade = -1;
    for (int i = 0; i < 3; ++i)
    {
        if (float(i) < cascadeCount && viewDepth <= u_Frame.u_CascadeSplits[i])
        {
            cascade = i;
            break;
        }
    }

    if (cascade < 0)
        return 1.0;

    vec3 offsetPosition = worldPosition + normal * u_Frame.u_ShadowParams.w;
    vec4 shadowPosition = u_Frame.u_ShadowMatrices[cascade] * vec4(offsetPosition, 1.0);
    vec3 projected = shadowPosition.xyz / shadowPosition.w;
    vec2 uv = projected.xy * 0.5 + 0.5;

    if (projected.z < 0.0 || projected.z > 1.0 || uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0)
        return 1.0;

    float bias = u_Frame.u_ShadowParams.y;
    float texel = u_Frame.u_ShadowParams.x;
    float shadow = 0.0;
    for (int x = -1; x <= 1; ++x)
    {
        for (int y = -1; y <= 1; ++y)
        {
            float depth = textureLod(sampler2DArray(u_ShadowMaps, u_ClampSampler),
                vec3(uv + vec2(float(x), float(y)) * texel, float(cascade)), 0.0).r;
            shadow += projected.z - bias > depth ? 0.0 : 1.0;
        }
    }
    return shadow / 9.0;
}

void main()
{
    int flags = int(u_Material.Tiling.z + 0.5);
    vec2 uv = v_TexCoord * u_Material.Tiling.xy;

    vec4 albedo = u_Material.Albedo;
    if ((flags & FLAG_ALBEDO_MAP) != 0)
        albedo *= texture(sampler2D(u_AlbedoMap, u_MaterialSampler), uv);
    if (albedo.a < 0.02)
        discard;

    vec3 N = normalize(v_Normal);
    if ((flags & FLAG_NORMAL_MAP) != 0)
    {
        vec3 T = normalize(v_Tangent.xyz);
        T = normalize(T - N * dot(N, T));
        vec3 B = cross(N, T) * v_Tangent.w;
        vec3 tangentNormal = texture(sampler2D(u_NormalMap, u_MaterialSampler), uv).rgb * 2.0 - 1.0;
        tangentNormal.xy *= u_Material.Params.z;
        N = normalize(T * tangentNormal.x + B * tangentNormal.y + N * tangentNormal.z);
    }

    float metallic = u_Material.Params.x;
    float roughness = max(u_Material.Params.y, 0.045);
    if ((flags & FLAG_METALLIC_ROUGHNESS_MAP) != 0)
    {
        vec4 metallicRoughness = texture(sampler2D(u_MetallicRoughnessMap, u_MaterialSampler), uv);
        roughness = clamp(roughness * metallicRoughness.g, 0.045, 1.0);
        metallic = clamp(metallic * metallicRoughness.b, 0.0, 1.0);
    }

    float ao = 1.0;
    if ((flags & FLAG_OCCLUSION_MAP) != 0)
        ao = texture(sampler2D(u_OcclusionMap, u_MaterialSampler), uv).r;

    if (u_Frame.u_SSAOParams.w > 0.5)
    {
        vec2 screenUV = gl_FragCoord.xy * u_Frame.u_ScreenParams.zw;
        ao *= textureLod(sampler2D(u_AOTexture, u_ClampSampler), screenUV, 0.0).r;
    }

    vec3 emissive = u_Material.Emissive.rgb;
    if ((flags & FLAG_EMISSIVE_MAP) != 0)
        emissive *= texture(sampler2D(u_EmissiveMap, u_MaterialSampler), uv).rgb;

    vec3 V = normalize(u_Frame.u_CameraPosition.xyz - v_WorldPosition);
    vec3 F0 = mix(vec3(0.04), albedo.rgb, metallic);
    vec3 color = vec3(0.0);

    float viewDepth = -(u_Frame.u_View * vec4(v_WorldPosition, 1.0)).z;

    vec3 L = normalize(-u_Frame.u_DirectionalDirection.xyz);
    float NdotL = max(dot(N, L), 0.0);
    if (NdotL > 0.0 && u_Frame.u_DirectionalColor.w > 0.5)
    {
        vec3 H = normalize(V + L);
        float NdotV = max(dot(N, V), 0.0);
        float ndf = DistributionGGX(N, H, roughness);
        float g = GeometrySmith(N, V, L, roughness);
        vec3 f = FresnelSchlick(max(dot(H, V), 0.0), F0);
        vec3 specular = (ndf * g * f) / max(4.0 * NdotV * NdotL, 0.001);
        vec3 kD = (vec3(1.0) - f) * (1.0 - metallic);
        float shadow = SampleShadow(v_WorldPosition, N, viewDepth);
        color += (kD * albedo.rgb / PI + specular) * u_Frame.u_DirectionalColor.rgb * NdotL * shadow;
    }

    int pointLightCount = int(u_Frame.u_SkyParams.z + 0.5);
    for (int i = 0; i < pointLightCount; ++i)
    {
        vec4 positionRadius = u_Frame.u_PointLightData[i * 2];
        vec4 colorIntensity = u_Frame.u_PointLightData[i * 2 + 1];
        vec3 toLight = positionRadius.xyz - v_WorldPosition;
        float distance = length(toLight);
        if (distance > positionRadius.w)
            continue;

        vec3 lightDirection = toLight / max(distance, 1e-4);
        float attenuation = clamp(1.0 - pow(distance / max(positionRadius.w, 1e-4), 4.0), 0.0, 1.0);
        attenuation = (attenuation * attenuation) / (distance * distance + 1.0);

        float pointNdotL = max(dot(N, lightDirection), 0.0);
        vec3 H = normalize(V + lightDirection);
        float NdotV = max(dot(N, V), 0.0);
        float ndf = DistributionGGX(N, H, roughness);
        float g = GeometrySmith(N, V, lightDirection, roughness);
        vec3 f = FresnelSchlick(max(dot(H, V), 0.0), F0);
        vec3 specular = (ndf * g * f) / max(4.0 * NdotV * pointNdotL, 0.001);
        vec3 kD = (vec3(1.0) - f) * (1.0 - metallic);
        color += (kD * albedo.rgb / PI + specular) * colorIntensity.rgb * attenuation * pointNdotL;
    }

    vec3 F = FresnelSchlickRoughness(max(dot(N, V), 0.0), F0, roughness);
    vec3 kD = (vec3(1.0) - F) * (1.0 - metallic);
    vec3 irradiance = textureLod(samplerCube(u_Irradiance, u_IBLSampler), N, 0.0).rgb;
    vec3 diffuseIBL = irradiance * albedo.rgb;
    vec3 R = reflect(-V, N);
    vec3 prefiltered = textureLod(samplerCube(u_Prefiltered, u_IBLSampler), R, roughness * 4.0).rgb;
    vec2 brdf = textureLod(sampler2D(u_BRDFLut, u_IBLSampler),
        vec2(max(dot(N, V), 0.0), roughness), 0.0).rg;
    vec3 specularIBL = prefiltered * (F * brdf.x + brdf.y);

    color += (kD * diffuseIBL + specularIBL) * ao;
    color += emissive;

    if (u_Frame.u_FogParams.w > 0.0)
    {
        float fogDistance = length(u_Frame.u_CameraPosition.xyz - v_WorldPosition);
        float fogFactor = clamp(1.0 - exp(-u_Frame.u_FogParams.w * fogDistance), 0.0, 1.0);
        color = mix(color, u_Frame.u_FogParams.rgb, fogFactor);
    }

    float alpha = clamp(albedo.a * u_Material.Params.w, 0.0, 1.0);
    o_Color = vec4(color, alpha);
}
