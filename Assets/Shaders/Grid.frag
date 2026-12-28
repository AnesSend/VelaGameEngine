#version 460

layout(location = 0) in vec2 v_TexCoord;
layout(location = 0) out vec4 o_Color;

// Prefix of Vela::FrameConstants; only the camera position and the inverse view
// projection are read here. Keep the layout in sync with RendererTypes.h.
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
} u_Frame;

const float MinorSpacing = 1.0;
const float MajorSpacing = 10.0;
// The grid fades with distance so the horizon never turns into moire.
const float FadeStart = 60.0;
const float FadeEnd = 320.0;
const float HorizonSlope = 1e-4;

const vec3 MinorColor = vec3(0.075);
const vec3 MajorColor = vec3(0.17);
const vec3 AxisXColor = vec3(0.55, 0.11, 0.10);
const vec3 AxisZColor = vec3(0.10, 0.16, 0.55);

// Coverage of the lines of a grid of the given spacing. The distance is measured in
// screen space, so a line stays one pixel wide at any distance instead of aliasing.
float LineCoverage(vec2 position, float spacing)
{
    vec2 coord = position / spacing;
    // width is how much of a cell one pixel covers, so it grows as the grid recedes.
    vec2 width = max(fwidth(coord), vec2(1e-5));
    vec2 distanceToLine = abs(fract(coord - 0.5) - 0.5) / width;
    float coverage = 1.0 - min(min(distanceToLine.x, distanceToLine.y), 1.0);
    // A level whose cells are smaller than a couple of pixels would only smear into a
    // grey haze, so it fades out first and leaves the coarser level visible further.
    float levelFade = 1.0 - smoothstep(0.4, 1.6, max(width.x, width.y));
    return coverage * levelFade;
}

void main()
{
    // Unproject the fragment and hit that ray against the ground plane, so the grid
    // needs no geometry and has no visible edge.
    vec4 farPoint = u_Frame.u_InverseViewProjection * vec4(v_TexCoord * 2.0 - 1.0, 1.0, 1.0);
    vec3 camera = u_Frame.u_CameraPosition.xyz;
    vec3 direction = farPoint.xyz / farPoint.w - camera;

    // Screen space derivatives are only defined in uniform control flow, so the
    // slope is kept away from zero here and rays along the horizon are dropped at
    // the end instead.
    float slope = direction.y;
    if (abs(slope) < HorizonSlope)
        slope = slope < 0.0 ? -HorizonSlope : HorizonSlope;

    float travel = -camera.y / slope;
    vec2 ground = (camera + direction * travel).xz;
    vec2 width = max(fwidth(ground), vec2(1e-5));

    float minor = LineCoverage(ground, MinorSpacing);
    float major = LineCoverage(ground, MajorSpacing);

    // The world axes are drawn slightly thicker than the grid: red for X, blue for Z.
    vec2 axisDistance = abs(ground) / width;
    float axisX = 1.0 - min(axisDistance.y, 1.0);
    float axisZ = 1.0 - min(axisDistance.x, 1.0);

    float fade = 1.0 - smoothstep(FadeStart, FadeEnd, length(ground - camera.xz));

    vec3 color = MinorColor;
    color = mix(color, MajorColor, major);
    color = mix(color, AxisXColor, axisX);
    color = mix(color, AxisZColor, axisZ);

    // A small dot marks the world origin, sized in pixels so it never grows with the
    // distance to the camera.
    float originDistance = length(ground) / max(length(width), 1e-6);
    float origin = 1.0 - smoothstep(1.5, 3.0, originDistance);
    color = mix(color, vec3(0.85), origin);

    float alpha = max(max(max(minor * 0.85, major), max(axisX, axisZ)), origin * 0.9) * fade;
    if (travel <= 0.0 || alpha <= 0.002)
        discard;

    o_Color = vec4(color, alpha);
}
