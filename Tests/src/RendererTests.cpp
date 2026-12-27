#include "VelaTest.h"

#include "Vela/Core/FileSystem.h"
#include "Vela/Renderer/Camera.h"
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
