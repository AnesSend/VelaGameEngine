#include "VelaTest.h"

#include "Vela/Cli/CommandProcessor.h"
#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Json.h"
#include "Vela/Editor/EditorState.h"
#include "Vela/Game/GameConfig.h"
#include "Vela/Game/GameExporter.h"
#include "Vela/Scene/Scene.h"
#include "Vela/Scene/ScenePicking.h"
#include "Vela/Scene/SceneSerializer.h"

#include <algorithm>

using namespace Vela;

namespace
{
    constexpr const char* ShowcaseScene = "Scenes/EngineShowcase.velascene";

    std::filesystem::path FreshDirectory(std::string_view name)
    {
        const std::filesystem::path directory = std::filesystem::temp_directory_path() / "vela-tests" / name;
        FileSystem::Remove(directory);
        FileSystem::CreateDirectories(directory);
        return directory;
    }

    bool Contains(const std::vector<std::string>& paths, std::string_view path)
    {
        return std::find(paths.begin(), paths.end(), path) != paths.end();
    }

    // Stands in for VelaPlayer so the folder tests do not need a built runtime; the
    // editor test below uses the real one that Tests/CMakeLists.txt depends on.
    std::filesystem::path WriteFakeRuntime(const std::filesystem::path& directory)
    {
        const std::filesystem::path runtime = directory / "VelaPlayer";
        FileSystem::WriteTextFile(runtime, "#!/bin/sh\nexit 0\n");
        return runtime;
    }

    Entity CreateMeshEntity(Scene& scene, std::string_view name, const Vector3& position)
    {
        const Entity entity = scene.CreateEntity(name);
        auto& transform = scene.GetComponent<TransformComponent>(entity);
        transform.Local.Translation = position;
        scene.AddComponent<MeshRendererComponent>(entity);
        scene.GetComponent<MeshRendererComponent>(entity).MeshPath = "Models/Cube.gltf";
        return entity;
    }
}

// --- Game config -------------------------------------------------------------

VELA_TEST(GameConfig, RoundTripsThroughJson)
{
    GameConfig config;
    config.Name = "Tetris";
    config.ScenePath = "Scenes/EngineShowcase.velascene";
    config.WindowWidth = 1600;
    config.WindowHeight = 900;

    GameConfig parsed;
    std::string error;
    VELA_REQUIRE(GameConfig::Parse(config.ToJson(), parsed, &error));
    VELA_EXPECT_TRUE(error.empty());
    VELA_EXPECT_EQ(parsed.Name, config.Name);
    VELA_EXPECT_EQ(parsed.ScenePath, config.ScenePath);
    VELA_EXPECT_EQ(parsed.WindowWidth, config.WindowWidth);
    VELA_EXPECT_EQ(parsed.WindowHeight, config.WindowHeight);
}

VELA_TEST(GameConfig, RejectsMissingScene)
{
    GameConfig parsed;
    std::string error;
    VELA_EXPECT_FALSE(GameConfig::Parse(R"({"name":"Empty"})", parsed, &error));
    VELA_EXPECT_TRUE(error.find("scene") != std::string::npos);
}

VELA_TEST(GameConfig, RejectsInvalidWindowAndMalformedJson)
{
    GameConfig parsed;
    std::string error;
    VELA_EXPECT_FALSE(GameConfig::Parse(R"({"scene":"Scenes/A.velascene","window":{"width":0}})", parsed, &error));
    VELA_EXPECT_FALSE(error.empty());

    VELA_EXPECT_FALSE(GameConfig::Parse("{ not json", parsed, &error));
    VELA_EXPECT_FALSE(error.empty());
}

VELA_TEST(GameConfig, LoadsFromDiskAndReportsMissingFiles)
{
    const std::filesystem::path directory = FreshDirectory("config-load");

    GameConfig written;
    written.Name = "Loaded";
    written.ScenePath = "Scenes/EngineShowcase.velascene";
    VELA_REQUIRE(FileSystem::WriteTextFile(directory / "game.velaconfig", written.ToJson()));

    GameConfig loaded;
    VELA_REQUIRE(GameConfig::Load(directory / "game.velaconfig", loaded));
    VELA_EXPECT_EQ(loaded.Name, std::string("Loaded"));

    std::string error;
    VELA_EXPECT_FALSE(GameConfig::Load(directory / "absent.velaconfig", loaded, &error));
    VELA_EXPECT_TRUE(error.find("absent.velaconfig") != std::string::npos);
}

// --- Dependency walk ---------------------------------------------------------

VELA_TEST(Export, CollectsEveryAssetTheShowcaseReaches)
{
    const std::vector<std::string> assets = GameExporter::CollectDependencies(VFS::Resolve(ShowcaseScene));

    VELA_REQUIRE(!assets.empty());
    VELA_EXPECT_TRUE(std::is_sorted(assets.begin(), assets.end()));

    VELA_EXPECT_TRUE(Contains(assets, ShowcaseScene));
    VELA_EXPECT_TRUE(Contains(assets, "Models/Cube.gltf"));
    VELA_EXPECT_TRUE(Contains(assets, "Models/Sphere.gltf"));
    VELA_EXPECT_TRUE(Contains(assets, "Prefabs/Crate.velaprefab"));
    VELA_EXPECT_TRUE(Contains(assets, "Scripts/Spinner.lua"));
    VELA_EXPECT_TRUE(Contains(assets, "Scripts/Spawner.lua"));
    VELA_EXPECT_TRUE(Contains(assets, "Materials/Checker.velamat"));
    VELA_EXPECT_TRUE(Contains(assets, "Textures/Checker.png"));
    VELA_EXPECT_TRUE(Contains(assets, "HDRI/Sky.hdr"));

    // Shader bytecode is loaded through the asset root, so it ships with the game.
    VELA_EXPECT_TRUE(Contains(assets, "Shaders/PBR.vert.spv"));
    VELA_EXPECT_TRUE(Contains(assets, "Shaders/SSAO.frag.spv"));
}

VELA_TEST(Export, LeavesUnusedAssetsOut)
{
    const std::vector<std::string> assets = GameExporter::CollectDependencies(VFS::Resolve(ShowcaseScene));

    // The showcase never touches these, so a package must not carry them.
    VELA_EXPECT_FALSE(Contains(assets, "Models/Cylinder.gltf"));
    VELA_EXPECT_FALSE(Contains(assets, "Models/Plane.gltf"));
    VELA_EXPECT_FALSE(Contains(assets, "Materials/Glass.velamat"));
}

VELA_TEST(Export, FollowsMaterialsTexturesAndScripts)
{
    const std::filesystem::path scenePath = VFS::Resolve("Scenes/ExportFixture.velascene");

    {
        Scene scene("ExportFixture");
        const Entity entity = CreateMeshEntity(scene, "Fixture", Vector3(0.0f));
        scene.GetComponent<MeshRendererComponent>(entity).MaterialPath = "Materials/Checker.velamat";
        scene.AddComponent<ScriptComponent>(entity);
        scene.GetComponent<ScriptComponent>(entity).ScriptPath = "Scripts/Spinner.lua";

        SceneSerializer serializer(scene);
        VELA_REQUIRE(serializer.Serialize(scenePath));
    }

    const std::vector<std::string> assets = GameExporter::CollectDependencies(scenePath);
    FileSystem::Remove(scenePath);

    // The material pulls in its textures and the script its own asset paths.
    VELA_EXPECT_TRUE(Contains(assets, "Scenes/ExportFixture.velascene"));
    VELA_EXPECT_TRUE(Contains(assets, "Models/Cube.gltf"));
    VELA_EXPECT_TRUE(Contains(assets, "Materials/Checker.velamat"));
    VELA_EXPECT_TRUE(Contains(assets, "Textures/Checker.png"));
    VELA_EXPECT_TRUE(Contains(assets, "Textures/CheckerNormal.png"));
    VELA_EXPECT_TRUE(Contains(assets, "Textures/MetalRough.png"));
    VELA_EXPECT_TRUE(Contains(assets, "Scripts/Spinner.lua"));
    VELA_EXPECT_FALSE(Contains(assets, "Prefabs/Crate.velaprefab"));
}

// --- Export ------------------------------------------------------------------

VELA_TEST(Export, WritesAFolderThatRunsOnItsOwn)
{
    const std::filesystem::path directory = FreshDirectory("export-package");
    const std::filesystem::path runtime = WriteFakeRuntime(directory);
    const std::filesystem::path output = directory / "Game";

    GameExportOptions options;
    options.ScenePath = ShowcaseScene;
    options.OutputDirectory = output;
    options.GameName = "Showcase";
    options.WindowWidth = 1920;
    options.WindowHeight = 1080;
    options.RuntimeExecutable = runtime;

    const GameExporter exporter;
    const GameExportResult result = exporter.Export(options);
    VELA_REQUIRE(result.Success);
    VELA_EXPECT_FALSE(result.Assets.empty());

    // Every reported asset landed in the package.
    for (const std::string& logicalPath : result.Assets)
    {
        const std::filesystem::path copied = output / GameExporter::AssetsDirectory / logicalPath;
        VELA_EXPECT_TRUE(FileSystem::Exists(copied));
    }

    // The package executable is named after the game, not after the runtime.
    VELA_EXPECT_TRUE(FileSystem::Exists(result.ExecutablePath));
    VELA_EXPECT_EQ(result.ExecutablePath.filename().string(), std::string("Showcase"));

    GameConfig config;
    VELA_REQUIRE(GameConfig::Load(result.ConfigPath, config));
    VELA_EXPECT_EQ(config.Name, std::string("Showcase"));
    VELA_EXPECT_EQ(config.ScenePath, std::string(ShowcaseScene));
    VELA_EXPECT_EQ(config.WindowWidth, 1920u);
    VELA_EXPECT_EQ(config.WindowHeight, 1080u);

    // The packaged scene loads from its own folder, which is what the runtime does.
    const std::filesystem::path packagedScene =
        output / GameExporter::AssetsDirectory / config.ScenePath;
    Scene scene("Packaged");
    SceneSerializer serializer(scene);
    VELA_EXPECT_TRUE(serializer.Deserialize(packagedScene));
    VELA_EXPECT_EQ(scene.GetName(), std::string("EngineShowcase"));
}

VELA_TEST(Export, NamesTheExecutableAfterTheGame)
{
    const std::filesystem::path directory = FreshDirectory("export-name");
    const std::filesystem::path runtime = WriteFakeRuntime(directory);

    GameExporter exporter;
    GameExportOptions options;
    options.ScenePath = ShowcaseScene;
    options.OutputDirectory = directory / "Game";
    options.RuntimeExecutable = runtime;
    options.GameName = "My Game: v2/3";

    const GameExportResult result = exporter.Export(options);
    VELA_REQUIRE(result.Success);
    VELA_EXPECT_EQ(result.ExecutablePath.filename().string(), std::string("My_Game__v2_3"));
    VELA_EXPECT_TRUE(FileSystem::Exists(directory / "Game" / "My_Game__v2_3"));
    VELA_EXPECT_TRUE(FileSystem::Exists(result.ConfigPath));
}

VELA_TEST(Export, ReplacesStaleAssetsOnReexport)
{
    const std::filesystem::path directory = FreshDirectory("export-reexport");
    const std::filesystem::path runtime = WriteFakeRuntime(directory);
    const std::filesystem::path output = directory / "Game";

    GameExportOptions options;
    options.ScenePath = ShowcaseScene;
    options.OutputDirectory = output;
    options.RuntimeExecutable = runtime;

    const GameExporter exporter;
    VELA_REQUIRE(exporter.Export(options).Success);

    const std::filesystem::path stale = output / GameExporter::AssetsDirectory / "Stale.txt";
    VELA_REQUIRE(FileSystem::WriteTextFile(stale, "left over"));
    VELA_REQUIRE(exporter.Export(options).Success);
    VELA_EXPECT_FALSE(FileSystem::Exists(stale));
}

VELA_TEST(Export, RejectsMissingSceneAndMissingRuntime)
{
    const std::filesystem::path directory = FreshDirectory("export-rejects");
    const std::filesystem::path runtime = WriteFakeRuntime(directory);

    GameExporter exporter;
    GameExportOptions options;
    options.ScenePath = "Scenes/DoesNotExist.velascene";
    options.OutputDirectory = directory / "Missing";
    options.RuntimeExecutable = runtime;

    GameExportResult result = exporter.Export(options);
    VELA_EXPECT_FALSE(result.Success);
    VELA_EXPECT_TRUE(result.Message.find("not found") != std::string::npos);

    options.ScenePath = ShowcaseScene;
    options.RuntimeExecutable = directory / "NoPlayer";
    result = exporter.Export(options);
    VELA_EXPECT_FALSE(result.Success);
    VELA_EXPECT_TRUE(result.Message.find("runtime executable") != std::string::npos);
}

VELA_TEST(Export, EditorExportsOnlySavedScenes)
{
    const std::filesystem::path directory = FreshDirectory("editor-export");

    EditorState unsaved;
    unsaved.CreateEntity("Entity");
    VELA_EXPECT_FALSE(unsaved.ExportGame(directory / "Unsaved"));
    VELA_REQUIRE(!unsaved.GetConsole().empty());
    VELA_EXPECT_TRUE(unsaved.GetConsole().back().IsError);

    const std::filesystem::path scenePath = VFS::Resolve("Scenes/EditorExportFixture.velascene");
    EditorState editor;
    const Entity cube = editor.CreateEntity("Cube");
    editor.GetScene().AddComponent<MeshRendererComponent>(cube);
    editor.GetScene().GetComponent<MeshRendererComponent>(cube).MeshPath = "Models/Cube.gltf";
    VELA_REQUIRE(editor.SaveSceneAs(scenePath));

    const bool exported = editor.ExportGame(directory / "Game");
    FileSystem::Remove(scenePath);
    VELA_REQUIRE(exported);
    VELA_EXPECT_TRUE(FileSystem::Exists(directory / "Game" / GameExporter::ConfigFileName));
    VELA_EXPECT_TRUE(
        FileSystem::Exists(directory / "Game" / GameExporter::AssetsDirectory / "Scenes" / scenePath.filename()));
    VELA_EXPECT_FALSE(editor.GetConsole().back().IsError);
}

VELA_TEST(Export, RejectsScenesOutsideTheAssetRoot)
{
    const std::filesystem::path directory = FreshDirectory("export-outside");

    Scene scene("Outside");
    scene.CreateEntity("Entity");
    SceneSerializer serializer(scene);
    const std::filesystem::path scenePath = directory / "Outside.velascene";
    VELA_REQUIRE(serializer.Serialize(scenePath));

    GameExportOptions options;
    options.ScenePath = scenePath;
    options.OutputDirectory = directory / "Game";
    options.RuntimeExecutable = WriteFakeRuntime(directory);

    const GameExporter exporter;
    const GameExportResult result = exporter.Export(options);
    VELA_EXPECT_FALSE(result.Success);
    VELA_EXPECT_TRUE(result.Message.find("asset root") != std::string::npos);
}

// --- Command line ------------------------------------------------------------

VELA_TEST(Export, CommandPackagesTheOpenScene)
{
    const std::filesystem::path directory = FreshDirectory("export-command");

    Cli::CommandProcessor processor;
    VELA_REQUIRE(processor.Execute("scene open Scenes/EngineShowcase.velascene").Success);

    const std::string command = "export output=\"" + FileSystem::ToGenericString(directory / "Game") + "\" name=Tetris";
    const Cli::CommandResult result = processor.Execute(command);
    VELA_REQUIRE(result.Success);
    VELA_EXPECT_TRUE(result.Output.find("Tetris") != std::string::npos);
    VELA_EXPECT_TRUE(FileSystem::Exists(directory / "Game" / GameExporter::ConfigFileName));
}

VELA_TEST(Export, CommandNeedsASavedScene)
{
    Cli::CommandProcessor processor;
    VELA_REQUIRE(processor.Execute("scene new Unsaved").Success);

    const Cli::CommandResult result = processor.Execute("export output=Exports/Unsaved");
    VELA_EXPECT_FALSE(result.Success);
    VELA_EXPECT_TRUE(result.Output.find("save the scene") != std::string::npos);
}

// --- Picking -----------------------------------------------------------------

VELA_TEST(Picking, HitsTheMeshUnderTheRay)
{
    Scene scene("Picking");
    const Entity cube = CreateMeshEntity(scene, "Cube", Vector3(0.0f, 0.0f, 0.0f));

    Ray ray;
    ray.Origin = Vector3(0.0f, 0.0f, 10.0f);
    ray.Direction = Vector3(0.0f, 0.0f, -1.0f);

    const std::optional<Picking::Hit> hit = Picking::RaycastScene(scene, ray);
    VELA_REQUIRE(hit.has_value());
    VELA_EXPECT_TRUE(hit->Entity == cube);
    VELA_EXPECT_TRUE(hit->Distance > 0.0f && hit->Distance < 11.0f);
    VELA_EXPECT_NEAR(hit->Position.z, 10.0f - hit->Distance, 1e-4f);
}

VELA_TEST(Picking, MissesEmptySpace)
{
    Scene scene("Picking");
    CreateMeshEntity(scene, "Cube", Vector3(0.0f));

    Ray ray;
    ray.Origin = Vector3(0.0f, 100.0f, 10.0f);
    ray.Direction = Vector3(0.0f, 0.0f, -1.0f);

    VELA_EXPECT_FALSE(Picking::RaycastScene(scene, ray).has_value());
}

VELA_TEST(Picking, ReturnsTheNearestMesh)
{
    Scene scene("Picking");
    const Entity far = CreateMeshEntity(scene, "Far", Vector3(0.0f, 0.0f, -8.0f));
    const Entity near = CreateMeshEntity(scene, "Near", Vector3(0.0f, 0.0f, 0.0f));

    Ray ray;
    ray.Origin = Vector3(0.0f, 0.0f, 10.0f);
    ray.Direction = Vector3(0.0f, 0.0f, -1.0f);

    const std::optional<Picking::Hit> hit = Picking::RaycastScene(scene, ray);
    VELA_REQUIRE(hit.has_value());
    VELA_EXPECT_TRUE(hit->Entity == near);
    VELA_EXPECT_FALSE(hit->Entity == far);
}

VELA_TEST(Picking, FollowsTheWorldTransformAndSkipsHiddenMeshes)
{
    Scene scene("Picking");
    const Entity cube = CreateMeshEntity(scene, "Cube", Vector3(0.0f));

    Ray ray;
    ray.Origin = Vector3(6.0f, 0.0f, 10.0f);
    ray.Direction = Vector3(0.0f, 0.0f, -1.0f);

    VELA_EXPECT_FALSE(Picking::RaycastScene(scene, ray).has_value());

    auto& transform = scene.GetComponent<TransformComponent>(cube);
    transform.Local.Translation = Vector3(6.0f, 0.0f, 0.0f);
    VELA_REQUIRE(Picking::RaycastScene(scene, ray).has_value());

    scene.GetComponent<MeshRendererComponent>(cube).Visible = false;
    VELA_EXPECT_FALSE(Picking::RaycastScene(scene, ray).has_value());
}

VELA_TEST(Picking, CommandPicksAndReportsJson)
{
    Cli::CommandProcessor processor;
    VELA_REQUIRE(processor.Execute("scene new Picking").Success);
    VELA_REQUIRE(processor.Execute("entity create Cube position=0,0,0").Success);
    VELA_REQUIRE(processor.Execute("component add Cube MeshRenderer mesh=Models/Cube.gltf").Success);

    const Cli::CommandResult hit = processor.Execute("scene pick 0,0.5,10 0,0,-1");
    VELA_REQUIRE(hit.Success);
    const json hitDocument = json::parse(hit.Output);
    VELA_EXPECT_TRUE(hitDocument["hit"].get<bool>());
    VELA_EXPECT_EQ(hitDocument["entity"].get<std::string>(), std::string("Cube"));
    VELA_EXPECT_TRUE(hitDocument["distance"].get<float>() > 0.0f);

    const Cli::CommandResult miss = processor.Execute("scene pick 0,100,10 0,0,-1");
    VELA_REQUIRE(miss.Success);
    VELA_EXPECT_FALSE(json::parse(miss.Output)["hit"].get<bool>());

    VELA_EXPECT_FALSE(processor.Execute("scene pick 0,0,0 0,0,0").Success);
    VELA_EXPECT_FALSE(processor.Execute("scene pick 1,2").Success);
}

VELA_TEST(Picking, EditorClickSelectsAndClears)
{
    EditorState editor;
    const Entity cube = editor.CreateEntity("Cube");
    editor.GetScene().AddComponent<MeshRendererComponent>(cube);
    editor.GetScene().GetComponent<MeshRendererComponent>(cube).MeshPath = "Models/Cube.gltf";

    Ray ray;
    ray.Origin = Vector3(0.0f, 0.0f, 10.0f);
    ray.Direction = Vector3(0.0f, 0.0f, -1.0f);

    VELA_EXPECT_TRUE(editor.PickEntity(ray) == cube);
    VELA_EXPECT_TRUE(editor.GetSelected() == cube);

    ray.Origin = Vector3(0.0f, 50.0f, 10.0f);
    VELA_EXPECT_FALSE(editor.PickEntity(ray).IsValid());
    VELA_EXPECT_FALSE(editor.GetSelected().IsValid());
}
