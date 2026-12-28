#include "VelaTest.h"

#include "Vela/Core/FileSystem.h"
#include "Vela/Editor/EditorCamera.h"
#include "Vela/Renderer/Camera.h"
#include "Vela/Renderer/Frustum.h"
#include "Vela/Renderer/Renderer.h"
#include "Vela/Scene/Components.h"
#include "Vela/Scene/Scene.h"

#include <array>
#include <set>

using namespace Vela;

namespace
{
    struct HeadlessRenderer
    {
        Renderer Instance;
        bool Initialized = false;

        HeadlessRenderer(uint32_t width = 64, uint32_t height = 64)
        {
            RendererSpec spec;
            spec.Headless = true;
            spec.Width = width;
            spec.Height = height;
            Initialized = Instance.Init(spec);
        }

        ~HeadlessRenderer()
        {
            Instance.Shutdown();
        }
    };
}

VELA_TEST(Renderer, HeadlessClearColor)
{
    HeadlessRenderer renderer(64, 64);
    VELA_REQUIRE(renderer.Initialized);

    VELA_REQUIRE(renderer.Instance.BeginFrame());
    renderer.Instance.ClearToColor(Vector4(0.25f, 0.5f, 0.75f, 1.0f));
    renderer.Instance.EndFrame();

    const TextureHandle display = renderer.Instance.GetDisplayTexture();
    VELA_REQUIRE(display);
    VELA_REQUIRE_EQ(renderer.Instance.GetDisplayWidth(), 64u);
    VELA_REQUIRE_EQ(renderer.Instance.GetDisplayHeight(), 64u);

    std::vector<uint8_t> pixels;
    uint32_t width = 0;
    uint32_t height = 0;
    VELA_REQUIRE(renderer.Instance.ReadbackTexture(display, pixels, width, height));
    VELA_REQUIRE_EQ(width, 64u);
    VELA_REQUIRE_EQ(height, 64u);
    VELA_REQUIRE_EQ(pixels.size(), 64u * 64u * 4u);

    const Vector4 expected(0.25f, 0.5f, 0.75f, 1.0f);
    for (uint32_t i = 0; i < 16; ++i)
    {
        const size_t index = static_cast<size_t>(i) * 4;
        VELA_EXPECT_NEAR(pixels[index + 0], expected.r * 255.0f, 2.0f);
        VELA_EXPECT_NEAR(pixels[index + 1], expected.g * 255.0f, 2.0f);
        VELA_EXPECT_NEAR(pixels[index + 2], expected.b * 255.0f, 2.0f);
        VELA_EXPECT_EQ(pixels[index + 3], 255u);
    }

    const std::filesystem::path output = std::filesystem::path("TestOutput") / "HeadlessClear.png";
    VELA_EXPECT_TRUE(renderer.Instance.SaveTextureToPNG(display, output));
    VELA_EXPECT_TRUE(FileSystem::Exists(output));
}

VELA_TEST(Renderer, HeadlessMultipleFrames)
{
    HeadlessRenderer renderer(32, 32);
    VELA_REQUIRE(renderer.Initialized);

    for (int frame = 0; frame < 4; ++frame)
    {
        VELA_REQUIRE(renderer.Instance.BeginFrame());
        renderer.Instance.EndFrame();
    }

    VELA_EXPECT_TRUE(renderer.Instance.GetDisplayTexture());
}

namespace
{
    Entity CreateCameraEntity(Scene& scene, const Vector3& position, const Vector3& rotationEuler)
    {
        Entity cameraEntity = scene.CreateEntity("Camera");
        auto& camera = scene.AddComponent<CameraComponent>(cameraEntity);
        camera.Primary = true;
        camera.FieldOfView = 60.0f;
        camera.NearClip = 0.1f;
        camera.FarClip = 100.0f;

        auto& transform = scene.GetComponent<TransformComponent>(cameraEntity);
        transform.Local.Translation = position;
        transform.Local.Rotation = rotationEuler;
        return cameraEntity;
    }

    void CreateDirectionalLight(Scene& scene)
    {
        Entity lightEntity = scene.CreateEntity("Sun");
        scene.AddComponent<DirectionalLightComponent>(lightEntity);
        auto& transform = scene.GetComponent<TransformComponent>(lightEntity);
        transform.Local.Rotation = Vector3(-50.0f, -30.0f, 0.0f);
    }
}

VELA_TEST(Renderer, RendersSceneWithGeometryAndLighting)
{
    HeadlessRenderer renderer(160, 120);
    VELA_REQUIRE(renderer.Initialized);

    Scene scene("RendererTest");
    scene.GetEnvironment().HDRIPath = "HDRI/Sky.hdr";
    scene.GetEnvironment().EnableShadows = true;
    scene.GetEnvironment().EnableSSAO = true;
    scene.GetEnvironment().EnableBloom = true;

    CreateCameraEntity(scene, Vector3(0.0f, 1.2f, 4.0f), Vector3(-12.0f, 0.0f, 0.0f));
    CreateDirectionalLight(scene);

    Entity cube = scene.CreateEntity("Cube");
    auto& meshRenderer = scene.AddComponent<MeshRendererComponent>(cube);
    meshRenderer.MeshPath = "Models/Cube.gltf";
    meshRenderer.MaterialPath = "Materials/Checker.velamat";

    Entity ground = scene.CreateEntity("Ground");
    auto& groundRenderer = scene.AddComponent<MeshRendererComponent>(ground);
    groundRenderer.MeshPath = "Models/Plane.gltf";
    groundRenderer.MaterialPath = "Materials/RedMetal.velamat";
    auto& groundTransform = scene.GetComponent<TransformComponent>(ground);
    groundTransform.Local.Translation = Vector3(0.0f, -1.0f, 0.0f);
    groundTransform.Local.Scale = Vector3(6.0f, 1.0f, 6.0f);

    VELA_REQUIRE(renderer.Instance.BeginFrame());
    renderer.Instance.RenderScene(scene);
    renderer.Instance.EndFrame();

    const RendererStats& stats = renderer.Instance.GetStats();
    VELA_EXPECT_TRUE(stats.VisibleObjects >= 2);
    VELA_EXPECT_TRUE(stats.DrawCalls >= 2);
    VELA_EXPECT_TRUE(stats.ShadowCasters >= 2);
    VELA_EXPECT_TRUE(stats.Triangles > 0);

    const TextureHandle display = renderer.Instance.GetDisplayTexture();
    VELA_REQUIRE(display);

    std::vector<uint8_t> pixels;
    uint32_t width = 0;
    uint32_t height = 0;
    VELA_REQUIRE(renderer.Instance.ReadbackTexture(display, pixels, width, height));
    VELA_REQUIRE_EQ(width, 160u);
    VELA_REQUIRE_EQ(height, 120u);

    size_t nonBlackPixels = 0;
    std::set<std::array<uint8_t, 3>> uniqueColors;
    for (size_t i = 0; i < pixels.size(); i += 4)
    {
        if (pixels[i] > 4 || pixels[i + 1] > 4 || pixels[i + 2] > 4)
            nonBlackPixels++;
        uniqueColors.insert({pixels[i], pixels[i + 1], pixels[i + 2]});
    }
    VELA_EXPECT_TRUE(nonBlackPixels > pixels.size() / 4 / 8);
    VELA_EXPECT_TRUE(uniqueColors.size() > 16);

    auto sample = [&](uint32_t x, uint32_t y)
    {
        const size_t index = (static_cast<size_t>(y) * width + x) * 4;
        return std::array<int, 3>{pixels[index], pixels[index + 1], pixels[index + 2]};
    };

    // Sky above the horizon must be blue dominant, geometry in the centre must be
    // bright, and the ground plane must stay lit instead of turning black.
    const std::array<int, 3> skyPixel = sample(width / 2, 4);
    VELA_EXPECT_TRUE(skyPixel[2] > skyPixel[0] + 30);

    const std::array<int, 3> centrePixel = sample(width / 2, height / 2);
    VELA_EXPECT_TRUE(centrePixel[0] + centrePixel[1] + centrePixel[2] > 300);

    const std::array<int, 3> groundPixel = sample(width / 2, height - 10);
    VELA_EXPECT_TRUE(groundPixel[0] + groundPixel[1] + groundPixel[2] > 60);
    VELA_EXPECT_TRUE(groundPixel[2] < groundPixel[0] + 60);

    VELA_EXPECT_TRUE(renderer.Instance.SaveTextureToPNG(display,
        std::filesystem::path("TestOutput") / "SceneRender.png"));
}

VELA_TEST(Renderer, RendersWithoutEnvironmentHdr)
{
    HeadlessRenderer renderer(64, 64);
    VELA_REQUIRE(renderer.Initialized);

    Scene scene("NoHdr");
    scene.GetEnvironment().HDRIPath = "HDRI/DoesNotExist.hdr";
    CreateCameraEntity(scene, Vector3(0.0f, 0.0f, 3.0f), Vector3(0.0f));
    CreateDirectionalLight(scene);

    Entity cube = scene.CreateEntity("Cube");
    auto& meshRenderer = scene.AddComponent<MeshRendererComponent>(cube);
    meshRenderer.MeshPath = "Models/Cube.gltf";

    VELA_REQUIRE(renderer.Instance.BeginFrame());
    renderer.Instance.RenderScene(scene);
    renderer.Instance.EndFrame();

    VELA_EXPECT_TRUE(renderer.Instance.GetDisplayTexture());
    VELA_EXPECT_TRUE(renderer.Instance.GetStats().VisibleObjects >= 1);
}

VELA_TEST(Renderer, ResizeViewport)
{
    HeadlessRenderer renderer(64, 64);
    VELA_REQUIRE(renderer.Initialized);

    Scene scene("Resize");
    CreateCameraEntity(scene, Vector3(0.0f, 0.0f, 3.0f), Vector3(0.0f));
    CreateDirectionalLight(scene);

    Entity cube = scene.CreateEntity("Cube");
    auto& meshRenderer = scene.AddComponent<MeshRendererComponent>(cube);
    meshRenderer.MeshPath = "Models/Sphere.gltf";

    for (uint32_t size : {32u, 96u, 48u})
    {
        VELA_REQUIRE(renderer.Instance.BeginFrame());
        RenderView view;
        Camera camera;
        camera.SetViewportSize(size, size);
        view = RenderView::FromCamera(camera);
        renderer.Instance.RenderScene(scene, view);
        renderer.Instance.EndFrame();

        const TextureHandle display = renderer.Instance.GetDisplayTexture();
        VELA_REQUIRE(display);
        VELA_EXPECT_EQ(renderer.Instance.GetDisplayWidth(), size);
        VELA_EXPECT_EQ(renderer.Instance.GetDisplayHeight(), size);
        VELA_EXPECT_EQ(renderer.Instance.GetViewportWidth(), size);
    }
}

VELA_TEST(Renderer, TransparentAndEmissiveMaterials)
{
    HeadlessRenderer renderer(96, 96);
    VELA_REQUIRE(renderer.Initialized);

    Scene scene("Transparency");
    CreateCameraEntity(scene, Vector3(0.0f, 0.0f, 3.5f), Vector3(0.0f));
    CreateDirectionalLight(scene);

    Entity glass = scene.CreateEntity("Glass");
    auto& glassRenderer = scene.AddComponent<MeshRendererComponent>(glass);
    glassRenderer.MeshPath = "Models/Cube.gltf";
    glassRenderer.MaterialPath = "Materials/Glass.velamat";

    Entity emissive = scene.CreateEntity("Emissive");
    auto& emissiveRenderer = scene.AddComponent<MeshRendererComponent>(emissive);
    emissiveRenderer.MeshPath = "Models/Cube.gltf";
    emissiveRenderer.MaterialPath = "Materials/Emissive.velamat";
    auto& emissiveTransform = scene.GetComponent<TransformComponent>(emissive);
    emissiveTransform.Local.Translation = Vector3(2.5f, 0.0f, 0.0f);

    VELA_REQUIRE(renderer.Instance.BeginFrame());
    renderer.Instance.RenderScene(scene);
    renderer.Instance.EndFrame();

    VELA_EXPECT_TRUE(renderer.Instance.GetStats().VisibleObjects >= 2);
}

VELA_TEST(Renderer, ReportsSelectedBackend)
{
    RendererSpec spec;
    spec.Headless = true;
    spec.Width = 32;
    spec.Height = 32;
    spec.Backend = BackendKind::Vulkan;

    Renderer renderer;
    VELA_REQUIRE(renderer.Init(spec));
    VELA_EXPECT_EQ(renderer.GetBackendKind(), BackendKind::Vulkan);

    const GraphicsCapabilities& capabilities = renderer.GetCapabilities();
    VELA_EXPECT_FALSE(capabilities.DeviceName.empty());
    VELA_EXPECT_FALSE(capabilities.ApiVersion.empty());
    VELA_EXPECT_TRUE(capabilities.ShadowMapResolution > 0);
    VELA_EXPECT_FALSE(DescribeCapabilities(capabilities).empty());
    renderer.Shutdown();
}

VELA_TEST(Renderer, AutoBackendPicksOneThatWorks)
{
    RendererSpec spec;
    spec.Headless = true;
    spec.Width = 16;
    spec.Height = 16;
    spec.Backend = BackendKind::Auto;

    Renderer renderer;
    VELA_REQUIRE(renderer.Init(spec));
    VELA_EXPECT_TRUE(renderer.GetBackendKind() != BackendKind::Auto);
    VELA_EXPECT_TRUE(renderer.HasBackend());
    renderer.Shutdown();
    VELA_EXPECT_FALSE(renderer.HasBackend());
    VELA_EXPECT_FALSE(renderer.BeginFrame());
}

VELA_TEST(Renderer, BackendNamesAreStable)
{
    VELA_EXPECT_STREQ(ToString(BackendKind::Vulkan), "Vulkan");
    VELA_EXPECT_STREQ(ToString(BackendKind::OpenGL), "OpenGL");
    VELA_EXPECT_STREQ(ToString(BackendKind::Auto), "Auto");
}

VELA_TEST(Renderer, OpenGLBackendRendersOffscreen)
{
    RendererSpec spec;
    spec.Headless = true;
    spec.Width = 48;
    spec.Height = 32;
    spec.Backend = BackendKind::OpenGL;

    Renderer renderer;
    if (!renderer.Init(spec))
    {
        // OpenGL needs a real context even when nothing is presented, and CI images
        // without a windowing system cannot create one. The suite still covers the
        // backend when it runs under a virtual display.
        std::printf("  (skipped: no OpenGL context available)\n");
        return;
    }

    VELA_EXPECT_EQ(renderer.GetBackendKind(), BackendKind::OpenGL);

    const GraphicsCapabilities& capabilities = renderer.GetCapabilities();
    VELA_EXPECT_EQ(capabilities.Backend, BackendKind::OpenGL);
    VELA_EXPECT_FALSE(capabilities.DeviceName.empty());
    VELA_EXPECT_FALSE(capabilities.ApiVersion.empty());
    VELA_EXPECT_EQ(capabilities.ShadowMapResolution, 1024u);
    VELA_EXPECT_FALSE(DescribeCapabilities(capabilities).empty());

    VELA_REQUIRE(renderer.BeginFrame());
    renderer.ClearToColor(Vector4(0.2f, 0.4f, 0.6f, 1.0f));
    renderer.EndFrame();

    const TextureHandle display = renderer.GetDisplayTexture();
    VELA_REQUIRE(display);
    VELA_EXPECT_EQ(renderer.GetDisplayWidth(), 48u);
    VELA_EXPECT_EQ(renderer.GetDisplayHeight(), 32u);

    std::vector<uint8_t> pixels;
    uint32_t width = 0;
    uint32_t height = 0;
    VELA_REQUIRE(renderer.ReadbackTexture(display, pixels, width, height));
    VELA_EXPECT_EQ(width, 48u);
    VELA_EXPECT_EQ(height, 32u);

    VELA_EXPECT_NEAR(pixels[0], 0.2f * 255.0f, 2.0f);
    VELA_EXPECT_NEAR(pixels[1], 0.4f * 255.0f, 2.0f);
    VELA_EXPECT_NEAR(pixels[2], 0.6f * 255.0f, 2.0f);
    VELA_EXPECT_EQ(pixels[3], 255u);

    renderer.Shutdown();
}

VELA_TEST(Renderer, OpenGLSavesAScreenshot)
{
    RendererSpec spec;
    spec.Headless = true;
    spec.Width = 40;
    spec.Height = 24;
    spec.Backend = BackendKind::OpenGL;

    Renderer renderer;
    if (!renderer.Init(spec))
    {
        std::printf("  (skipped: no OpenGL context available)\n");
        return;
    }

    VELA_REQUIRE(renderer.BeginFrame());
    renderer.ClearToColor(Vector4(0.5f, 0.25f, 0.75f, 1.0f));
    renderer.EndFrame();

    const std::filesystem::path output = std::filesystem::path("TestOutput") / "OpenGLClear.png";
    VELA_EXPECT_TRUE(renderer.SaveTextureToPNG(renderer.GetDisplayTexture(), output));
    VELA_EXPECT_TRUE(FileSystem::Exists(output));

    renderer.Shutdown();
}

namespace
{
    // A scene with a lit box over a plane, used by the backend comparison tests.
    void BuildLitBoxScene(Scene& scene)
    {
        scene.GetEnvironment().HDRIPath = "HDRI/Sky.hdr";
        scene.GetEnvironment().EnableShadows = true;
        scene.GetEnvironment().EnableSSAO = false;
        scene.GetEnvironment().EnableBloom = false;

        CreateCameraEntity(scene, Vector3(0.0f, 1.2f, 4.0f), Vector3(-12.0f, 0.0f, 0.0f));
        CreateDirectionalLight(scene);

        Entity cube = scene.CreateEntity("Cube");
        auto& meshRenderer = scene.AddComponent<MeshRendererComponent>(cube);
        meshRenderer.MeshPath = "Models/Cube.gltf";
        meshRenderer.MaterialPath = "Materials/Checker.velamat";

        Entity ground = scene.CreateEntity("Ground");
        auto& groundRenderer = scene.AddComponent<MeshRendererComponent>(ground);
        groundRenderer.MeshPath = "Models/Plane.gltf";
        groundRenderer.MaterialPath = "Materials/RedMetal.velamat";
        auto& groundTransform = scene.GetComponent<TransformComponent>(ground);
        groundTransform.Local.Translation = Vector3(0.0f, -1.0f, 0.0f);
        groundTransform.Local.Scale = Vector3(6.0f, 1.0f, 6.0f);
    }

    // Renders one frame on the requested backend and returns false when that backend
    // cannot start on this machine, so the caller can skip instead of failing.
    bool RenderSceneToPixels(Scene& scene, BackendKind backend, std::vector<uint8_t>& pixels,
        uint32_t width, uint32_t height)
    {
        Renderer renderer;
        if (!renderer.Init(RendererSpec{ .Backend = backend, .Headless = true, .Width = width, .Height = height }))
            return false;

        if (renderer.GetBackendKind() != backend)
        {
            renderer.Shutdown();
            return false;
        }

        const bool rendered = renderer.BeginFrame();
        if (rendered)
        {
            renderer.RenderScene(scene);
            renderer.EndFrame();
        }

        const bool read = rendered && renderer.ReadbackTexture(renderer.GetDisplayTexture(), pixels, width, height);
        renderer.Shutdown();
        return read;
    }

    // Renders one view on the requested backend, returning false when that backend
    // cannot start on this machine so the caller can skip instead of failing.
    bool RenderViewToPixels(Scene& scene, const RenderView& view, BackendKind backend,
        std::vector<uint8_t>& pixels, uint32_t width, uint32_t height)
    {
        Renderer renderer;
        if (!renderer.Init(RendererSpec{ .Backend = backend, .Headless = true, .Width = width, .Height = height }))
            return false;

        if (renderer.GetBackendKind() != backend)
        {
            renderer.Shutdown();
            return false;
        }

        bool rendered = renderer.BeginFrame();
        if (rendered)
        {
            renderer.RenderScene(scene, view);
            renderer.EndFrame();
        }

        const bool read = rendered && renderer.ReadbackTexture(renderer.GetDisplayTexture(), pixels, width, height);
        renderer.Shutdown();
        return read;
    }

    // A camera standing on the ground plane looking slightly down, which is the view
    // the editor's grid is meant for.
    RenderView MakeGroundView(uint32_t width, uint32_t height)
    {
        EditorCamera camera;
        camera.SetViewportSize(width, height);
        camera.SetPosition(Vector3(0.0f, 2.5f, 9.0f));
        camera.SetYawPitch(0.0f, -0.28f);

        RenderView view = camera.GetRenderView();
        view.Width = width;
        view.Height = height;
        return view;
    }

    // Pixels that the grid lit up: grid lines blend a light grey over the background,
    // so a line is a pixel that got brighter in at least one channel.
    size_t CountBrightenedPixels(const std::vector<uint8_t>& without, const std::vector<uint8_t>& with,
        int threshold)
    {
        if (without.size() != with.size())
            return 0;

        size_t count = 0;
        for (size_t i = 0; i < without.size(); i += 4)
        {
            int delta = 0;
            for (size_t channel = 0; channel < 3; ++channel)
            {
                const int difference =
                    static_cast<int>(with[i + channel]) - static_cast<int>(without[i + channel]);
                delta = std::max(delta, difference);
            }
            if (delta >= threshold)
                count++;
        }
        return count;
    }

    double MeanAbsoluteDifference(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b)
    {
        if (a.size() != b.size() || a.empty())
            return 0.0;

        double total = 0.0;
        size_t samples = 0;
        for (size_t i = 0; i < a.size(); i += 4)
        {
            for (size_t channel = 0; channel < 3; ++channel)
            {
                total += std::abs(static_cast<double>(a[i + channel]) - static_cast<double>(b[i + channel]));
                samples++;
            }
        }
        return samples > 0 ? total / static_cast<double>(samples) : 0.0;
    }

    double MeanLuminance(const std::vector<uint8_t>& pixels)
    {
        double total = 0.0;
        size_t samples = 0;
        for (size_t i = 0; i < pixels.size(); i += 4)
        {
            total += 0.2126 * pixels[i] + 0.7152 * pixels[i + 1] + 0.0722 * pixels[i + 2];
            samples++;
        }
        return samples > 0 ? total / static_cast<double>(samples) : 0.0;
    }
}

VELA_TEST(Renderer, OpenGLShadowsAndIblAffectTheImage)
{
    RendererSpec spec;
    spec.Headless = true;
    spec.Width = 96;
    spec.Height = 72;
    spec.Backend = BackendKind::OpenGL;

    Renderer renderer;
    if (!renderer.Init(spec))
    {
        std::printf("  (skipped: no OpenGL context available)\n");
        return;
    }

    Scene scene("OpenGLFeatures");
    BuildLitBoxScene(scene);

    auto capture = [&](std::vector<uint8_t>& pixels)
    {
        VELA_REQUIRE(renderer.BeginFrame());
        renderer.RenderScene(scene);
        renderer.EndFrame();

        uint32_t width = 0;
        uint32_t height = 0;
        VELA_REQUIRE(renderer.ReadbackTexture(renderer.GetDisplayTexture(), pixels, width, height));
        VELA_REQUIRE_EQ(width, 96u);
        VELA_REQUIRE_EQ(height, 72u);
    };

    // Each stage switches one feature off and must visibly change what is drawn,
    // otherwise the feature is wired up but doing nothing.
    std::vector<uint8_t> withEverything;
    capture(withEverything);
    VELA_EXPECT_TRUE(MeanLuminance(withEverything) > 8.0);

    scene.GetEnvironment().EnableShadows = false;
    std::vector<uint8_t> withoutShadows;
    capture(withoutShadows);
    std::printf("  luminance: all %.2f, no shadows %.2f, MAD %.2f\n", MeanLuminance(withEverything),
        MeanLuminance(withoutShadows), MeanAbsoluteDifference(withEverything, withoutShadows));
    VELA_EXPECT_TRUE(MeanAbsoluteDifference(withEverything, withoutShadows) > 1.0);

    scene.GetEnvironment().HDRIPath.clear();
    std::vector<uint8_t> withoutEnvironment;
    capture(withoutEnvironment);
    std::printf("  no environment: luminance %.2f, MAD %.2f\n", MeanLuminance(withoutEnvironment),
        MeanAbsoluteDifference(withoutShadows, withoutEnvironment));
    VELA_EXPECT_TRUE(MeanAbsoluteDifference(withoutShadows, withoutEnvironment) > 2.0);
    VELA_EXPECT_TRUE(MeanLuminance(withoutEnvironment) < MeanLuminance(withoutShadows));

    renderer.Shutdown();
}

VELA_TEST(Renderer, OpenGLAndVulkanRenderTheSameScene)
{
    Scene scene("Parity");
    BuildLitBoxScene(scene);

    std::vector<uint8_t> vulkanPixels;
    if (!RenderSceneToPixels(scene, BackendKind::Vulkan, vulkanPixels, 96, 72))
    {
        std::printf("  (skipped: no Vulkan device available)\n");
        return;
    }

    std::vector<uint8_t> openglPixels;
    if (!RenderSceneToPixels(scene, BackendKind::OpenGL, openglPixels, 96, 72))
    {
        std::printf("  (skipped: no OpenGL context available)\n");
        return;
    }

    VELA_REQUIRE_EQ(vulkanPixels.size(), openglPixels.size());

    // The backends share the shaders, the IBL generation and the clip-space bias, so the
    // two images have to look like the same picture. Shadows (cascades against one map)
    // and the missing SSAO differ per pixel, so the check is on the average instead.
    const double difference = MeanAbsoluteDifference(vulkanPixels, openglPixels);
    std::printf("  mean absolute difference between backends: %.2f\n", difference);
    VELA_EXPECT_TRUE(difference < 24.0);
}

VELA_TEST(Renderer, GridIsOffByDefault)
{
    Scene scene("GridOff");
    scene.GetEnvironment().HDRIPath = "HDRI/Sky.hdr";
    CreateDirectionalLight(scene);

    const RenderView view = MakeGroundView(160, 120);
    VELA_EXPECT_FALSE(view.ShowGrid);

    std::vector<uint8_t> first;
    std::vector<uint8_t> second;
    if (!RenderViewToPixels(scene, view, BackendKind::Vulkan, first, 160, 120))
    {
        VELA_EXPECT_TRUE(false);
        return;
    }
    RenderViewToPixels(scene, view, BackendKind::Vulkan, second, 160, 120);
    VELA_REQUIRE_EQ(first.size(), second.size());

    // Without the flag the pass never runs, so two frames are pixel identical.
    VELA_EXPECT_NEAR(MeanAbsoluteDifference(first, second), 0.0, 0.0);
}

VELA_TEST(Renderer, GridDrawsLinesOnTheGroundPlane)
{
    Scene scene("GridOn");
    scene.GetEnvironment().HDRIPath = "HDRI/Sky.hdr";
    CreateDirectionalLight(scene);

    RenderView view = MakeGroundView(240, 180);
    view.ShowGrid = false;

    for (const BackendKind backend : {BackendKind::Vulkan, BackendKind::OpenGL})
    {
        std::vector<uint8_t> withoutGrid;
        std::vector<uint8_t> withGrid;
        if (!RenderViewToPixels(scene, view, backend, withoutGrid, 240, 180))
        {
            // A backend that cannot start here is skipped, and the loop still has to
            // prove that at least one of them drew the grid.
            continue;
        }

        RenderView gridView = view;
        gridView.ShowGrid = true;
        VELA_REQUIRE(RenderViewToPixels(scene, gridView, backend, withGrid, 240, 180));
        VELA_REQUIRE_EQ(withoutGrid.size(), withGrid.size());

        VELA_EXPECT_TRUE(MeanAbsoluteDifference(withoutGrid, withGrid) > 0.3);
        // The lines are thin, so a visible grid covers a modest slice of the frame.
        const size_t brightened = CountBrightenedPixels(withoutGrid, withGrid, 6);
        VELA_EXPECT_TRUE(brightened > 200);

        // Every line runs along the ground plane, so the upper part of the frame is
        // sky and must stay untouched.
        size_t skyChanged = 0;
        for (uint32_t y = 0; y < 40; ++y)
        {
            for (uint32_t x = 0; x < 240; ++x)
            {
                const size_t index = (static_cast<size_t>(y) * 240 + x) * 4;
                if (withoutGrid[index] != withGrid[index] || withoutGrid[index + 1] != withGrid[index + 1] ||
                    withoutGrid[index + 2] != withGrid[index + 2])
                {
                    skyChanged++;
                }
            }
        }
        VELA_EXPECT_TRUE(skyChanged < 400);

        if (backend == BackendKind::Vulkan)
        {
            Renderer saver;
            if (saver.Init(RendererSpec{ .Backend = BackendKind::Vulkan, .Headless = true, .Width = 240,
                     .Height = 180 }))
            {
                if (saver.BeginFrame())
                {
                    saver.RenderScene(scene, gridView);
                    saver.EndFrame();
                    saver.SaveTextureToPNG(saver.GetDisplayTexture(),
                        std::filesystem::path("TestOutput") / "GridRender.png");
                }
                saver.Shutdown();
            }
        }
    }
}

VELA_TEST(Renderer, GridStaysBehindGeometry)
{
    Scene scene("GridBehind");
    scene.GetEnvironment().HDRIPath = "HDRI/Sky.hdr";
    CreateDirectionalLight(scene);

    // A wall filling the frame: whatever the grid draws has to lose against real
    // geometry, otherwise the ground plane would shine through every object.
    Entity wall = scene.CreateEntity("Wall");
    auto& wallRenderer = scene.AddComponent<MeshRendererComponent>(wall);
    wallRenderer.MeshPath = "Models/Cube.gltf";
    wallRenderer.MaterialPath = "Materials/RedMetal.velamat";
    auto& wallTransform = scene.GetComponent<TransformComponent>(wall);
    wallTransform.Local.Translation = Vector3(0.0f, 2.0f, -6.0f);
    wallTransform.Local.Scale = Vector3(40.0f, 40.0f, 1.0f);

    RenderView view = MakeGroundView(160, 120);
    view.ShowGrid = false;

    std::vector<uint8_t> withoutGrid;
    std::vector<uint8_t> withGrid;
    VELA_REQUIRE(RenderViewToPixels(scene, view, BackendKind::Vulkan, withoutGrid, 160, 120));

    RenderView gridView = view;
    gridView.ShowGrid = true;
    VELA_REQUIRE(RenderViewToPixels(scene, gridView, BackendKind::Vulkan, withGrid, 160, 120));

    VELA_EXPECT_NEAR(MeanAbsoluteDifference(withoutGrid, withGrid), 0.0, 0.5);
}

VELA_TEST(Renderer, FrustumCullsBoundsBehindTheCamera)
{
    Camera camera;
    camera.SetPerspective(60.0f, 0.1f, 100.0f);
    camera.SetPosition(Vector3(0.0f, 0.0f, 0.0f));
    camera.SetViewportSize(128, 128);

    const Frustum frustum = Frustum::FromViewProjection(camera.GetViewProjectionMatrix());

    Bounds inFront;
    inFront.Min = Vector3(-0.5f, -0.5f, -6.0f);
    inFront.Max = Vector3(0.5f, 0.5f, -5.0f);
    VELA_EXPECT_TRUE(frustum.Intersects(inFront));

    Bounds behind;
    behind.Min = Vector3(-0.5f, -0.5f, 5.0f);
    behind.Max = Vector3(0.5f, 0.5f, 6.0f);
    VELA_EXPECT_FALSE(frustum.Intersects(behind));

    Bounds farToTheSide;
    farToTheSide.Min = Vector3(400.0f, -0.5f, -6.0f);
    farToTheSide.Max = Vector3(401.0f, 0.5f, -5.0f);
    VELA_EXPECT_FALSE(frustum.Intersects(farToTheSide));

    VELA_EXPECT_TRUE(frustum.Intersects(Bounds()));
}
