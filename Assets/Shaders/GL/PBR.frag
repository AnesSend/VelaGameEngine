#version 400 core

#include "Common.glsl"

in vec3 v_WorldPosition;
in vec3 v_Normal;
in vec2 v_TexCoord;
in vec4 v_Tangent;

layout(location = 0) out vec4 o_Color;

// Samplers are declared in texture-unit order, all 2D samplers before the cubes.
// u_Reserved sits last on purpose: llvmpipe drops the unit assignment of the last
// declared sampler, so the sacrificial one is only read on a path that never runs.
uniform sampler2D u_AlbedoMap;
uniform sampler2D u_NormalMap;
uniform sampler2D u_MetallicRoughnessMap;
uniform sampler2D u_OcclusionMap;
uniform sampler2D u_EmissiveMap;
uniform sampler2D u_BRDFLut;
uniform sampler2D u_ShadowMap;
uniform samplerCube u_Irradiance;
uniform samplerCube u_Prefiltered;
uniform sampler2D u_Reserved;

// Single cascade: the shadow map covers the first u_ShadowParams.z metres of view.
float SampleShadow(vec3 worldPosition, vec3 normal, float viewDepth)
{
    if (u_Frame.u_ShadowParams.z <= 0.0 || viewDepth > u_Frame.u_ShadowParams.z)
        return 1.0;

    vec3 offsetPosition = worldPosition + normal * u_Frame.u_ShadowParams.w;
    vec4 shadowPosition = u_Frame.u_ShadowMatrices[0] * vec4(offsetPosition, 1.0);
    vec3 projected = shadowPosition.xyz / shadowPosition.w;
    vec2 uv = projected.xy * 0.5 + 0.5;

    if (projected.z < -1.0 || projected.z > 1.0 || uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0)
        return 1.0;

    float compareDepth = projected.z * 0.5 + 0.5;
    float bias = u_Frame.u_ShadowParams.y;
    float texel = u_Frame.u_ShadowParams.x;

    float shadow = 0.0;
    for (int x = -1; x <= 1; ++x)
    {
        for (int y = -1; y <= 1; ++y)
        {
            float casterDepth = texture(u_ShadowMap, uv + vec2(float(x), float(y)) * texel).r;
            shadow += compareDepth - bias > casterDepth ? 0.0 : 1.0;
        }
    }

    return shadow / 9.0;
}

void main()
{
    int flags = int(u_Material.u_Tiling.z + 0.5);
    vec2 uv = v_TexCoord * u_Material.u_Tiling.xy;

    vec4 albedo = u_Material.u_Albedo;
    if ((flags & FlagAlbedoMap) != 0)
        albedo *= texture(u_AlbedoMap, uv);
    if (albedo.a < 0.02)
        discard;

    vec3 N = normalize(v_Normal);
    if ((flags & FlagNormalMap) != 0)
    {
        vec3 T = normalize(v_Tangent.xyz);
        T = normalize(T - N * dot(N, T));
        vec3 B = cross(N, T) * v_Tangent.w;
        vec3 tangentNormal = texture(u_NormalMap, uv).rgb * 2.0 - 1.0;
        tangentNormal.xy *= u_Material.u_Params.z;
        N = normalize(T * tangentNormal.x + B * tangentNormal.y + N * tangentNormal.z);
    }

    float metallic = u_Material.u_Params.x;
    float roughness = max(u_Material.u_Params.y, 0.045);
    if ((flags & FlagMetallicRoughnessMap) != 0)
    {
        vec4 metallicRoughness = texture(u_MetallicRoughnessMap, uv);
        roughness = clamp(roughness * metallicRoughness.g, 0.045, 1.0);
        metallic = clamp(metallic * metallicRoughness.b, 0.0, 1.0);
    }

    float ao = 1.0;
    if ((flags & FlagOcclusionMap) != 0)
        ao = texture(u_OcclusionMap, uv).r;

    vec3 emissive = u_Material.u_Emissive.rgb;
    if ((flags & FlagEmissiveMap) != 0)
        emissive *= texture(u_EmissiveMap, uv).rgb;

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
    vec3 irradiance = texture(u_Irradiance, N).rgb;
    vec3 diffuseIBL = irradiance * albedo.rgb;
    vec3 R = reflect(-V, N);
    vec3 prefiltered = textureLod(u_Prefiltered, R, roughness * 4.0).rgb;
    vec2 brdf = texture(u_BRDFLut, vec2(max(dot(N, V), 0.0), roughness)).rg;
    vec3 specularIBL = prefiltered * (F * brdf.x + brdf.y);

    color += (kD * diffuseIBL + specularIBL) * ao;
    color += emissive;

    if (u_Frame.u_FogParams.w > 0.0)
    {
        float fogDistance = length(u_Frame.u_CameraPosition.xyz - v_WorldPosition);
        float fogFactor = clamp(1.0 - exp(-u_Frame.u_FogParams.w * fogDistance), 0.0, 1.0);
        color = mix(color, u_Frame.u_FogParams.rgb, fogFactor);
    }

    if (u_Frame.u_SkyParams.w < 0.0)
        color += texture(u_Reserved, v_TexCoord).rgb;

    float alpha = clamp(albedo.a * u_Material.u_Params.w, 0.0, 1.0);
    o_Color = vec4(color, alpha);
}
