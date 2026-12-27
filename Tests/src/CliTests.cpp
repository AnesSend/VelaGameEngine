#include "VelaTest.h"

#include "Vela/Cli/CommandProcessor.h"
#include "Vela/Core/FileSystem.h"
#include "Vela/Core/Json.h"
#include "Vela/Scene/Scene.h"

#include <array>

using namespace Vela;
using namespace Vela::Cli;

namespace
{
    std::filesystem::path OutputPath(const char* fileName)
    {
        return FileSystem::GetCurrentWorkingDirectory() / "TestOutput" / fileName;
    }

    // Runs a command and reports the failure message as the test failure so a
    // broken command never passes silently.
    bool Run(CommandProcessor& processor, std::string_view command, std::string* outOutput = nullptr)
    {
        const CommandResult result = processor.Execute(command);
        if (outOutput)
            *outOutput = result.Output;
        return result.Success;
    }

    json ParseOutput(const std::string& text)
    {
        json value;
        Json::Parse(text, value);
        return value;
    }
}

VELA_TEST(Cli, CreatesAndInspectsEntities)
{
    CommandProcessor processor;

    VELA_EXPECT_TRUE(Run(processor, "scene new CliTest"));

    std::string output;
    VELA_REQUIRE(Run(processor, "entity create Player position=1,2,3", &output));

    const json created = ParseOutput(output);
    VELA_EXPECT_EQ(created["name"].get<std::string>(), std::string("Player"));
    VELA_EXPECT_TRUE(!created["uuid"].get<std::string>().empty());

    VELA_REQUIRE(Run(processor, "component add Player MeshRenderer mesh=Models/Cube.gltf "
                                "material=Materials/Gold.velamat"));
    VELA_REQUIRE(Run(processor, "component add Player Script script=Scripts/Spin.lua enabled=false"));

    Scene& scene = processor.GetScene();
    Entity player = scene.FindEntityByName("Player");
    VELA_REQUIRE(player.IsValid());

    VELA_EXPECT_NEAR(scene.GetComponent<TransformComponent>(player).Local.Translation.x, 1.0f, 1e-4f);
    VELA_EXPECT_NEAR(scene.GetComponent<TransformComponent>(player).Local.Translation.z, 3.0f, 1e-4f);

    const auto& mesh = scene.GetComponent<MeshRendererComponent>(player);
    VELA_EXPECT_EQ(mesh.MeshPath, std::string("Models/Cube.gltf"));
    VELA_EXPECT_EQ(mesh.MaterialPath, std::string("Materials/Gold.velamat"));

    const auto& script = scene.GetComponent<ScriptComponent>(player);
    VELA_EXPECT_EQ(script.ScriptPath, std::string("Scripts/Spin.lua"));
    VELA_EXPECT_TRUE(!script.Enabled);

    VELA_REQUIRE(Run(processor, "entity list", &output));
    const json list = ParseOutput(output);
    VELA_EXPECT_EQ(list["count"].get<int>(), 1);
    const json& components = list["entities"][0]["components"];
    VELA_EXPECT_EQ(components.size(), static_cast<size_t>(4));
    VELA_EXPECT_TRUE(components[0].get<std::string>() == "Transform");
    VELA_EXPECT_TRUE(components[2].get<std::string>() == "MeshRenderer");
    VELA_EXPECT_TRUE(components[3].get<std::string>() == "Script");

    VELA_REQUIRE(Run(processor, "entity info Player", &output));
    const json info = ParseOutput(output);
    VELA_EXPECT_EQ(info["mesh"].get<std::string>(), std::string("Models/Cube.gltf"));

    VELA_EXPECT_TRUE(processor.IsDirty());
}

VELA_TEST(Cli, SetsComponentProperties)
{
    CommandProcessor processor;
    VELA_REQUIRE(Run(processor, "entity create Actor"));
    VELA_REQUIRE(Run(processor, "component add Actor Transform"));
    VELA_REQUIRE(Run(processor, "component add Actor Camera primary=false fov=75 near=0.5 far=250"));
    VELA_REQUIRE(Run(processor, "component add Actor PointLight color=1,0.5,0.25 intensity=8 radius=12"));
    VELA_REQUIRE(Run(processor, "component add Actor RigidBody type=static mass=2.5 gravity=false"));
    VELA_REQUIRE(Run(processor, "component add Actor BoxCollider halfExtents=1,2,3 trigger=true"));
    VELA_REQUIRE(Run(processor, "component add Actor AudioSource clip=Audio/Chirp.wav volume=0.5 loop=true"));

    VELA_REQUIRE(Run(processor, "component set Actor Transform position=4,5,6 rotation=0,90,0 scale=2,2,2"));
    VELA_REQUIRE(Run(processor, "component set Actor Camera primary=true"));

    Scene& scene = processor.GetScene();
    Entity actor = scene.FindEntityByName("Actor");
    VELA_REQUIRE(actor.IsValid());

    const auto& transform = scene.GetComponent<TransformComponent>(actor).Local;
    VELA_EXPECT_NEAR(transform.Translation.y, 5.0f, 1e-4f);
    VELA_EXPECT_NEAR(transform.Rotation.y, 90.0f, 1e-4f);
    VELA_EXPECT_NEAR(transform.Scale.z, 2.0f, 1e-4f);

    const auto& camera = scene.GetComponent<CameraComponent>(actor);
    VELA_EXPECT_TRUE(camera.Primary);
    VELA_EXPECT_NEAR(camera.FieldOfView, 75.0f, 1e-4f);
    VELA_EXPECT_NEAR(camera.NearClip, 0.5f, 1e-4f);
    VELA_EXPECT_NEAR(camera.FarClip, 250.0f, 1e-4f);

    const auto& light = scene.GetComponent<PointLightComponent>(actor);
    VELA_EXPECT_NEAR(light.Color.y, 0.5f, 1e-4f);
    VELA_EXPECT_NEAR(light.Intensity, 8.0f, 1e-4f);
    VELA_EXPECT_NEAR(light.Radius, 12.0f, 1e-4f);

    const auto& body = scene.GetComponent<RigidBodyComponent>(actor);
    VELA_EXPECT_TRUE(body.Type == BodyType::Static);
    VELA_EXPECT_NEAR(body.Mass, 2.5f, 1e-4f);
    VELA_EXPECT_TRUE(!body.UseGravity);

    const auto& collider = scene.GetComponent<BoxColliderComponent>(actor);
    VELA_EXPECT_NEAR(collider.HalfExtents.z, 3.0f, 1e-4f);
    VELA_EXPECT_TRUE(collider.IsTrigger);

    const auto& audio = scene.GetComponent<AudioSourceComponent>(actor);
    VELA_EXPECT_EQ(audio.ClipPath, std::string("Audio/Chirp.wav"));
    VELA_EXPECT_NEAR(audio.Volume, 0.5f, 1e-4f);
    VELA_EXPECT_TRUE(audio.Loop);

    VELA_EXPECT_TRUE(scene.GetPrimaryCamera() == actor);
}

VELA_TEST(Cli, RejectsInvalidInput)
{
    CommandProcessor processor;

    VELA_EXPECT_TRUE(!Run(processor, "nonsense command"));
    VELA_EXPECT_TRUE(!Run(processor, "entity info Missing"));

    // An entity without a name still gets a default one, matching CreateEntity.
    VELA_EXPECT_TRUE(Run(processor, "entity create"));
    VELA_EXPECT_TRUE(Run(processor, "entity create Ok"));

    VELA_EXPECT_TRUE(!Run(processor, "component add Ok NotAComponent"));
    VELA_EXPECT_TRUE(!Run(processor, "component set Ok Camera fov=45"));
    VELA_EXPECT_TRUE(Run(processor, "component add Ok Camera"));
    VELA_EXPECT_TRUE(!Run(processor, "component set Ok Camera fov=notanumber"));
    VELA_EXPECT_TRUE(!Run(processor, "component set Ok Transform position=1,2"));
    VELA_EXPECT_TRUE(!Run(processor, "component set Ok Camera unknown=1"));
    VELA_EXPECT_TRUE(!Run(processor, "component remove Ok NotAComponent"));
    VELA_EXPECT_TRUE(!Run(processor, "entity parent Ok Missing"));
    VELA_EXPECT_TRUE(!Run(processor, "prefab instantiate TestOutput/DoesNotExist.velaprefab"));
    VELA_EXPECT_TRUE(!Run(processor, "scene open TestOutput/DoesNotExist.velascene"));
    VELA_EXPECT_TRUE(!Run(processor, "scene env exposure notanumber"));
    VELA_EXPECT_TRUE(!Run(processor, "scene env unknownkey 1"));
    VELA_EXPECT_TRUE(!Run(processor, "render screenshot"));

    // Blank lines and comments are no-ops so generated scripts can be formatted.
    VELA_EXPECT_TRUE(Run(processor, "   "));
    VELA_EXPECT_TRUE(Run(processor, "# a comment"));
}

VELA_TEST(Cli, MaintainsHierarchy)
{
    CommandProcessor processor;
    VELA_REQUIRE(Run(processor, "entity create Root"));
    VELA_REQUIRE(Run(processor, "entity create Child parent=Root"));
    VELA_REQUIRE(Run(processor, "entity create GrandChild parent=Child"));

    Scene& scene = processor.GetScene();
    Entity root = scene.FindEntityByName("Root");
    Entity child = scene.FindEntityByName("Child");
    Entity grandChild = scene.FindEntityByName("GrandChild");
    VELA_REQUIRE(root.IsValid() && child.IsValid() && grandChild.IsValid());

    VELA_EXPECT_TRUE(scene.GetParent(child) == root);
    VELA_EXPECT_TRUE(scene.GetParent(grandChild) == child);

    // Cycles must be rejected rather than corrupting the hierarchy.
    VELA_EXPECT_TRUE(!Run(processor, "entity parent Root GrandChild"));
    VELA_EXPECT_TRUE(scene.GetParent(root) == Entity::Null);

    std::string output;
    VELA_REQUIRE(Run(processor, "entity info Root", &output));
    const json info = ParseOutput(output);
    VELA_REQUIRE_EQ(info["children"].size(), static_cast<size_t>(1));
    VELA_EXPECT_EQ(info["children"][0].get<std::string>(), std::string("Child"));

    // Destroying a parent also destroys its children.
    VELA_REQUIRE(Run(processor, "entity destroy Child"));
    VELA_EXPECT_EQ(scene.GetEntityCount(), static_cast<size_t>(1));
    VELA_EXPECT_TRUE(!scene.FindEntityByName("Child").IsValid());
    VELA_EXPECT_TRUE(!scene.FindEntityByName("GrandChild").IsValid());
    VELA_EXPECT_TRUE(scene.FindEntityByName("Root").IsValid());
}

VELA_TEST(Cli, SavesAndReloadsScene)
{
    CommandProcessor processor;
    VELA_REQUIRE(Run(processor, "scene new RoundTrip"));
    VELA_REQUIRE(Run(processor, "entity create Camera"));
    VELA_REQUIRE(Run(processor, "component add Camera Camera primary=true"));
    VELA_REQUIRE(Run(processor, "entity create Crate position=0,1,0"));
    VELA_REQUIRE(Run(processor, "component add Crate MeshRenderer mesh=Models/Cube.gltf "
                                "material=Materials/RedMetal.velamat"));
    VELA_REQUIRE(Run(processor, "entity create Lamp parent=Crate"));
    VELA_REQUIRE(Run(processor, "component add Lamp PointLight intensity=5"));
    VELA_REQUIRE(Run(processor, "scene env exposure 1.5"));
    VELA_REQUIRE(Run(processor, "scene env bloom false"));

    const std::filesystem::path path = OutputPath("CliScene.velascene");
    VELA_REQUIRE(Run(processor, "scene save \"" + path.string() + "\""));
    VELA_EXPECT_TRUE(FileSystem::Exists(path));
    VELA_EXPECT_TRUE(!processor.IsDirty());

    CommandProcessor reloaded;
    VELA_REQUIRE(Run(reloaded, "scene open \"" + path.string() + "\""));
    Scene& scene = reloaded.GetScene();
    VELA_EXPECT_EQ(scene.GetName(), std::string("RoundTrip"));
    VELA_EXPECT_EQ(scene.GetEntityCount(), static_cast<size_t>(3));
    VELA_EXPECT_NEAR(scene.GetEnvironment().Exposure, 1.5f, 1e-4f);
    VELA_EXPECT_TRUE(!scene.GetEnvironment().EnableBloom);

    Entity crate = scene.FindEntityByName("Crate");
    VELA_REQUIRE(crate.IsValid());
    VELA_EXPECT_EQ(scene.GetComponent<MeshRendererComponent>(crate).MeshPath, std::string("Models/Cube.gltf"));
    VELA_EXPECT_NEAR(scene.GetComponent<TransformComponent>(crate).Local.Translation.y, 1.0f, 1e-4f);
    VELA_EXPECT_TRUE(scene.GetParent(scene.FindEntityByName("Lamp")) == crate);
}

VELA_TEST(Cli, ValidatesAssets)
{
    CommandProcessor processor;
    VELA_REQUIRE(Run(processor, "entity create Camera"));
    VELA_REQUIRE(Run(processor, "component add Camera Camera primary=true"));
    VELA_REQUIRE(Run(processor, "entity create Good"));
    VELA_REQUIRE(Run(processor, "component add Good MeshRenderer mesh=Models/Cube.gltf"));

    std::string output;
    VELA_REQUIRE(Run(processor, "scene validate", &output));
    json report = ParseOutput(output);
    VELA_EXPECT_TRUE(report["ok"].get<bool>());
    VELA_EXPECT_EQ(report["errors"].size(), static_cast<size_t>(0));

    VELA_REQUIRE(Run(processor, "entity create Broken"));
    VELA_REQUIRE(Run(processor, "component add Broken MeshRenderer mesh=Models/Missing.gltf"));

    VELA_EXPECT_TRUE(!Run(processor, "scene validate", &output));
    report = ParseOutput(output);
    VELA_EXPECT_TRUE(!report["ok"].get<bool>());
    VELA_EXPECT_EQ(report["errors"].size(), static_cast<size_t>(1));
}

VELA_TEST(Cli, InstantiatesPrefabs)
{
    CommandProcessor processor;
    VELA_REQUIRE(Run(processor, "entity create Turret"));
    VELA_REQUIRE(Run(processor, "component add Turret MeshRenderer mesh=Models/Cylinder.gltf"));
    VELA_REQUIRE(Run(processor, "entity create Barrel parent=Turret"));
    VELA_REQUIRE(Run(processor, "component add Barrel PointLight intensity=2"));

    const std::filesystem::path prefabPath = OutputPath("CliPrefab.velaprefab");
    VELA_REQUIRE(Run(processor, "prefab save Turret \"" + prefabPath.string() + "\""));
    VELA_EXPECT_TRUE(FileSystem::Exists(prefabPath));

    VELA_REQUIRE(Run(processor, "scene new Placement"));
    std::string output;
    VELA_REQUIRE(Run(processor, "prefab instantiate \"" + prefabPath.string() + "\" position=5,0,0", &output));

    Scene& scene = processor.GetScene();
    const json created = ParseOutput(output);
    Entity instance = scene.FindEntityByName(created["name"].get<std::string>());
    VELA_REQUIRE(instance.IsValid());
    VELA_EXPECT_NEAR(scene.GetWorldTranslation(instance).x, 5.0f, 1e-4f);
    VELA_EXPECT_EQ(scene.GetEntityCount(), static_cast<size_t>(2));
}

VELA_TEST(Cli, RendersScreenshot)
{
    CommandProcessor processor;
    VELA_REQUIRE(Run(processor, "scene new Screenshot"));
    VELA_REQUIRE(Run(processor, "entity create Camera"));
    VELA_REQUIRE(Run(processor, "component add Camera Camera primary=true fov=60"));
    VELA_REQUIRE(Run(processor, "component set Camera Transform position=0,1,4 rotation=-12,0,0"));
    VELA_REQUIRE(Run(processor, "entity create Sun"));
    VELA_REQUIRE(Run(processor, "component add Sun DirectionalLight intensity=3"));
    VELA_REQUIRE(Run(processor, "component set Sun Transform rotation=-50,-30,0"));
    VELA_REQUIRE(Run(processor, "entity create Box"));
    VELA_REQUIRE(Run(processor, "component add Box MeshRenderer mesh=Models/Cube.gltf "
                                "material=Materials/Checker.velamat"));
    VELA_REQUIRE(Run(processor, "entity create Floor"));
    VELA_REQUIRE(Run(processor, "component add Floor MeshRenderer mesh=Models/Plane.gltf "
                                "material=Materials/RedMetal.velamat"));
    VELA_REQUIRE(Run(processor, "component set Floor Transform position=0,-1,0 scale=6,1,6"));

    const std::filesystem::path outputPath = OutputPath("CliScreenshot.png");
    std::string output;
    VELA_REQUIRE(Run(processor, "render screenshot \"" + outputPath.string() + "\" width=96 height=72", &output));
    VELA_EXPECT_TRUE(FileSystem::Exists(outputPath));

    const json result = ParseOutput(output);
    VELA_EXPECT_EQ(result["width"].get<int>(), 96);
    VELA_EXPECT_EQ(result["height"].get<int>(), 72);
}

VELA_TEST(Cli, RunsScriptsAndStopsOnError)
{
    CommandProcessor processor;

    const CommandResult success = processor.ExecuteScript(
        "# comment line\n"
        "scene new Scripted\n"
        "entity create Camera\n"
        "component add Camera Camera primary=true\n");
    VELA_EXPECT_TRUE(success.Success);
    VELA_EXPECT_EQ(processor.GetScene().GetEntityCount(), static_cast<size_t>(1));

    const CommandResult failure = processor.ExecuteScript(
        "entity create Fine\n"
        "component add Fine Camera\n"
        "this is not a command\n"
        "entity create NeverCreated\n");
    VELA_EXPECT_TRUE(!failure.Success);
    VELA_EXPECT_TRUE(failure.Output.find("line 3") != std::string::npos);
    VELA_EXPECT_TRUE(!processor.GetScene().FindEntityByName("NeverCreated").IsValid());
}

VELA_TEST(Cli, SimulatesPlayMode)
{
    CommandProcessor processor;
    std::string output;

    VELA_REQUIRE(Run(processor, "scene new Play", &output));
    VELA_REQUIRE(Run(processor, "entity create Ground", &output));
    VELA_REQUIRE(Run(processor, "component add Ground BoxCollider halfExtents=10,0.5,10", &output));
    VELA_REQUIRE(Run(processor, "component set Ground Transform position=0,-0.5,0", &output));
    VELA_REQUIRE(Run(processor, "entity create Ball", &output));
    VELA_REQUIRE(Run(processor, "component add Ball RigidBody type=dynamic", &output));
    VELA_REQUIRE(Run(processor, "component add Ball SphereCollider radius=0.5", &output));
    VELA_REQUIRE(Run(processor, "component set Ball Transform position=0,4,0", &output));

    VELA_REQUIRE(Run(processor, "simulate 2", &output));
    json result = ParseOutput(output);
    VELA_EXPECT_EQ(result["steps"].get<int>(), 120);
    VELA_EXPECT_EQ(result["ticks"].get<int>(), 120);
    VELA_EXPECT_EQ(result["bodies"].get<int>(), 2);
    VELA_EXPECT_EQ(result["failedScripts"].get<int>(), 0);

    // The ball fell onto the ground and stopped there.
    const Entity ball = processor.GetScene().FindEntityByName("Ball");
    VELA_REQUIRE(ball.IsValid());
    VELA_EXPECT_NEAR(ball.GetComponent<TransformComponent>().Local.Translation.y, 0.5f, 0.1f);

    VELA_REQUIRE(Run(processor, "physics info", &output));
    result = ParseOutput(output);
    VELA_EXPECT_TRUE(result["steps"].get<int>() >= 120);

    VELA_REQUIRE(Run(processor, "physics raycast 0,10,0 0,-1,0 100", &output));
    result = ParseOutput(output);
    VELA_EXPECT_TRUE(result["hit"].get<bool>());
    VELA_EXPECT_EQ(result["entity"].get<std::string>(), std::string("Ball"));

    VELA_REQUIRE(Run(processor, "physics gravity 0,-4,0", &output));
    result = ParseOutput(output);
    VELA_EXPECT_NEAR(result["gravity"][1].get<float>(), -4.0f, 1e-4f);

    // Replacing the scene drops play mode and its physics bodies.
    VELA_REQUIRE(Run(processor, "scene new Fresh", &output));
    VELA_REQUIRE(Run(processor, "physics info", &output));
    result = ParseOutput(output);
    VELA_EXPECT_EQ(result["bodies"].get<int>(), 0);
    VELA_EXPECT_EQ(result["scripts"].get<int>(), 0);
}

VELA_TEST(Cli, ReportsScriptCommands)
{
    CommandProcessor processor;
    std::string output;

    VELA_REQUIRE(Run(processor, "scene new Scripts", &output));
    VELA_REQUIRE(Run(processor, "entity create Actor", &output));
    VELA_REQUIRE(Run(processor, "component add Actor Script script=Scripts/Spinner.lua", &output));

    VELA_REQUIRE(Run(processor, "script list", &output));
    json result = ParseOutput(output);
    VELA_EXPECT_EQ(result["count"].get<int>(), 1);
    VELA_EXPECT_EQ(result["scripts"][0]["path"].get<std::string>(), std::string("Scripts/Spinner.lua"));
    VELA_EXPECT_FALSE(result["scripts"][0]["failed"].get<bool>());

    // A broken command reports the engine error instead of crashing.
    std::string errorOutput;
    VELA_EXPECT_FALSE(Run(processor, "script start Missing", &errorOutput));
    VELA_EXPECT_TRUE(errorOutput.find("not found") != std::string::npos);

    VELA_REQUIRE(Run(processor, "script stop Actor", &output));
    VELA_REQUIRE(Run(processor, "script list", &output));
    result = ParseOutput(output);
    VELA_EXPECT_EQ(result["count"].get<int>(), 0);
}

VELA_TEST(Cli, ExposesHelp)
{
    const std::string help = CommandProcessor::GetHelpText();
    for (const char* command : {"scene new", "entity create", "component add", "prefab instantiate",
             "render screenshot", "scene validate", "simulate", "physics raycast", "script list"})
    {
        VELA_EXPECT_TRUE(help.find(command) != std::string::npos);
    }
}
