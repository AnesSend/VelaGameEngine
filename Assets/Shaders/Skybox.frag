#version 460

layout(location = 0) in vec2 v_TexCoord;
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

layout(set = 1, binding = 3) uniform textureCube u_Environment;
layout(set = 1, binding = 4) uniform sampler u_IBLSampler;

void main()
{
    vec2 uv = gl_FragCoord.xy * u_Frame.u_ScreenParams.zw;
    vec2 ndc = vec2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    vec4 worldPosition = u_Frame.u_InverseViewProjection * vec4(ndc, 1.0, 1.0);
    vec3 direction = normalize(worldPosition.xyz / worldPosition.w - u_Frame.u_CameraPosition.xyz);
    vec3 color = textureLod(samplerCube(u_Environment, u_IBLSampler), direction, 0.0).rgb * u_Frame.u_SkyParams.x;
    o_Color = vec4(color, 1.0);
    gl_FragDepth = 1.0;
}
