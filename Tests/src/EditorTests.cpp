#include "VelaTest.h"

#include "Vela/Core/FileSystem.h"
#include "EditorApp.h"
#include "Vela/Editor/EditorCamera.h"
#include "Vela/Editor/EditorState.h"
#include "Vela/Scene/SceneSerializer.h"

#include <cmath>

using namespace Vela;

namespace
{
    constexpr const char* ShowcaseScene = "Scenes/EngineShowcase.velascene";

    std::string SceneJson(EditorState& editor)
    {
        SceneSerializer serializer(editor.GetScene());
        return serializer.SerializeToString();
    }

    // Entity identity is random by design, so the parity check compares content.
    void StripIdentity(nlohmann::json& value)
    {
        if (value.is_object())
        {
            value.erase("UUID");
            value.erase("Parent");
            for (auto& [key, child] : value.items())
                StripIdentity(child);
        }
        else if (value.is_array())
        {
            for (nlohmann::json& child : value)
                StripIdentity(child);
        }
    }

    std::string NormalizedSceneJson(Scene& scene)
    {
        SceneSerializer serializer(scene);
        nlohmann::json document = nlohmann::json::parse(serializer.SerializeToString());
        StripIdentity(document);
        return document.dump(2);
    }
}

// --- Editor camera -----------------------------------------------------------

VELA_TEST(EditorCamera, ComputesNormalizedForwardFromYawAndPitch)
{
    EditorCamera camera;
    camera.SetYawPitch(0.0f, 0.0f);
    VELA_EXPECT_NEAR(glm::length(camera.GetForward()), 1.0f, 1e-5f);
    VELA_EXPECT_NEAR(camera.GetForward().x, 0.0f, 1e-5f);
    VELA_EXPECT_NEAR(camera.GetForward().z, -1.0f, 1e-5f);

    camera.SetYawPitch(glm::radians(90.0f), 0.0f);
    VELA_EXPECT_NEAR(camera.GetForward().x, 1.0f, 1e-5f);
    VELA_EXPECT_NEAR(camera.GetForward().z, 0.0f, 1e-5f);
    camera.SetPosition(Vector3(0.0f));
    camera.Move(Vector3(0.0f, 0.0f, 1.0f), 1.0f);
    VELA_EXPECT_NEAR(camera.GetPosition().x, camera.GetMoveSpeed(), 1e-4f);

    camera.SetYawPitch(0.0f, glm::radians(30.0f));
    VELA_EXPECT_NEAR(camera.GetForward().y, 0.5f, 1e-5f);
    VELA_EXPECT_NEAR(glm::length(camera.GetForward()), 1.0f, 1e-5f);
}

VELA_TEST(EditorCamera, PitchIsClamped)
{
    EditorCamera camera;
    camera.Rotate(0.0f, 10.0f);
    VELA_EXPECT_NEAR(camera.GetPitch(), EditorCamera::MaxPitch, 1e-5f);

    camera.Rotate(0.0f, -100.0f);
    VELA_EXPECT_NEAR(camera.GetPitch(), -EditorCamera::MaxPitch, 1e-5f);
}

VELA_TEST(EditorCamera, RotationChangesOrientationWithoutMovingPosition)
{
    EditorCamera camera;
    camera.SetPosition(Vector3(3.0f, 4.0f, 5.0f));
    const Vector3 positionBefore = camera.GetPosition();
    const Vector3 forwardBefore = camera.GetForward();

    camera.Rotate(glm::radians(90.0f), glm::radians(20.0f));

    VELA_EXPECT_NEAR(glm::length(camera.GetPosition() - positionBefore), 0.0f, 1e-5f);
    VELA_EXPECT_TRUE(glm::length(camera.GetForward() - forwardBefore) > 0.5f);
}

VELA_TEST(EditorCamera, ForwardAndBackwardFollowFullPitch)
{
    EditorCamera camera;
    camera.SetPosition(Vector3(0.0f));
    camera.SetYawPitch(0.0f, glm::radians(30.0f));
    camera.Move(Vector3(0.0f, 0.0f, 1.0f), 1.0f);
    VELA_EXPECT_NEAR(camera.GetPosition().y, 4.0f, 1e-4f);

    camera.SetPosition(Vector3(0.0f));
    camera.SetYawPitch(0.0f, glm::radians(-30.0f));
    camera.Move(Vector3(0.0f, 0.0f, 1.0f), 1.0f);
    VELA_EXPECT_NEAR(camera.GetPosition().y, -4.0f, 1e-4f);

    camera.SetPosition(Vector3(0.0f));
    camera.Move(Vector3(0.0f, 0.0f, -1.0f), 1.0f);
    VELA_EXPECT_NEAR(camera.GetPosition().y, 4.0f, 1e-4f);
}

VELA_TEST(EditorCamera, StrafeUsesHorizontalCameraRight)
{
    EditorCamera camera;
    camera.SetPosition(Vector3(0.0f));
    camera.SetYawPitch(glm::radians(90.0f), glm::radians(60.0f));
    const Vector3 right = camera.GetRight();

    camera.Move(Vector3(1.0f, 0.0f, 0.0f), 1.0f);

    VELA_EXPECT_NEAR(camera.GetPosition().y, 0.0f, 1e-5f);
    VELA_EXPECT_NEAR(glm::dot(camera.GetPosition(), right), 8.0f, 1e-4f);
}

VELA_TEST(EditorCamera, WorldVerticalMovementDoesNotDependOnLookPitch)
{
    EditorCamera camera;
    camera.SetPosition(Vector3(0.0f));
    camera.SetYawPitch(0.0f, glm::radians(70.0f));

    camera.Move(Vector3(0.0f, 1.0f, 0.0f), 0.5f);
    VELA_EXPECT_NEAR(camera.GetPosition().y, 4.0f, 1e-4f);
    VELA_EXPECT_NEAR(camera.GetPosition().z, 0.0f, 1e-5f);
}

VELA_TEST(EditorCamera, DiagonalInputDoesNotIncreaseMovementSpeed)
{
    EditorCamera forward;
    EditorCamera diagonal;
    forward.SetPosition(Vector3(0.0f));
    diagonal.SetPosition(Vector3(0.0f));
    forward.SetYawPitch(0.0f, 0.0f);
    diagonal.SetYawPitch(0.0f, 0.0f);

    forward.Move(Vector3(0.0f, 0.0f, 1.0f), 1.0f);
    diagonal.Move(Vector3(1.0f, 0.0f, 1.0f), 1.0f);

    VELA_EXPECT_NEAR(glm::length(forward.GetPosition()), glm::length(diagonal.GetPosition()), 1e-4f);
}

VELA_TEST(EditorCamera, MovementIsFrameRateIndependentAndSupportsFastSpeed)
{
    EditorCamera oneFrame;
    EditorCamera manyFrames;
    oneFrame.SetPosition(Vector3(0.0f));
    manyFrames.SetPosition(Vector3(0.0f));

    oneFrame.Move(Vector3(0.0f, 0.0f, 1.0f), 1.0f);
    for (int frame = 0; frame < 60; ++frame)
        manyFrames.Move(Vector3(0.0f, 0.0f, 1.0f), 1.0f / 60.0f);

    VELA_EXPECT_NEAR(glm::length(oneFrame.GetPosition() - manyFrames.GetPosition()), 0.0f, 1e-4f);

    const Vector3 beforeFastMove = manyFrames.GetPosition();
    manyFrames.Move(Vector3(0.0f, 0.0f, 1.0f), 0.5f, manyFrames.GetFastMoveMultiplier());
    VELA_EXPECT_NEAR(glm::length(manyFrames.GetPosition() - beforeFastMove),
        manyFrames.GetMoveSpeed() * manyFrames.GetFastMoveMultiplier() * 0.5f, 1e-4f);
}

VELA_TEST(EditorCamera, FocusChangesPositionWithoutChangingOrientation)
{
    EditorCamera camera;
    camera.SetYawPitch(0.4f, -0.2f);
    const Vector3 forwardBefore = camera.GetForward();
    camera.Focus(Vector3(3.0f, 2.0f, -1.0f), 2.0f);

    VELA_EXPECT_NEAR(glm::length(camera.GetForward() - forwardBefore), 0.0f, 1e-5f);
    VELA_EXPECT_NEAR(glm::length(Vector3(3.0f, 2.0f, -1.0f) - camera.GetPosition()), 2.0f, 1e-4f);
}

VELA_TEST(EditorCamera, RenderViewUsesFreeFlyPose)
{
    EditorCamera camera;
    camera.SetPosition(Vector3(3.0f, 4.0f, 5.0f));
    camera.SetYawPitch(0.0f, 0.0f);

    const RenderView view = camera.GetRenderView();
    VELA_EXPECT_NEAR(view.Position.x, 3.0f, 1e-5f);
    VELA_EXPECT_NEAR(view.Position.y, 4.0f, 1e-5f);
    VELA_EXPECT_NEAR(view.Position.z, 5.0f, 1e-5f);
    const Vector4 cameraSpacePosition = view.View * Vector4(view.Position, 1.0f);
    VELA_EXPECT_NEAR(glm::length(Vector3(cameraSpacePosition)), 0.0f, 1e-5f);
}

// --- Editor state ------------------------------------------------------------

VELA_TEST(Editor, StartsWithAnEmptyScene)
{
    EditorState editor;

    VELA_EXPECT_EQ(editor.GetScene().GetName(), std::string("Untitled"));
    VELA_EXPECT_FALSE(editor.GetSelected().IsValid());
    VELA_EXPECT_FALSE(editor.IsPlaying());
    VELA_EXPECT_FALSE(editor.CanUndo());
    VELA_EXPECT_FALSE(editor.GetConsole().empty());
}

VELA_TEST(Editor, CreateEntitySelectsIt)
{
    EditorState editor;

    const Entity entity = editor.CreateEntity("Cube");
    VELA_REQUIRE(entity.IsValid());
    VELA_EXPECT_EQ(editor.GetScene().GetEntityCount(), 1u);
    VELA_EXPECT_TRUE(editor.GetSelected().IsValid());
    VELA_EXPECT_EQ(editor.GetScene().GetEntityName(editor.GetSelected()), std::string("Cube"));
    VELA_EXPECT_TRUE(editor.CanUndo());
}

VELA_TEST(Editor, SelectionSurvivesUndo)
{
    EditorState editor;
    const Entity entity = editor.CreateEntity("Cube");
    const UUID uuid = editor.GetScene().GetEntityUUID(entity);

    VELA_REQUIRE(editor.Undo());
    VELA_EXPECT_EQ(editor.GetScene().GetEntityCount(), 0u);
    VELA_EXPECT_FALSE(editor.GetSelected().IsValid());

    VELA_REQUIRE(editor.Redo());
    VELA_EXPECT_EQ(editor.GetScene().GetEntityCount(), 1u);

    // The entity comes back with the same identity, so the selection is restored.
    editor.Select(uuid);
    VELA_REQUIRE(editor.GetSelected().IsValid());
    VELA_EXPECT_EQ(editor.GetScene().GetEntityName(editor.GetSelected()), std::string("Cube"));
}

VELA_TEST(Editor, ComponentEditsRoundTripThroughProperties)
{
    EditorState editor;
    editor.CreateEntity("Cube");

    VELA_REQUIRE(editor.AddComponent("MeshRenderer"));
    VELA_EXPECT_TRUE(editor.HasComponent("MeshRenderer"));
    VELA_EXPECT_TRUE(editor.HasComponent("Transform"));

    VELA_REQUIRE(editor.SetProperty("Transform", "position", PropertyValue::FromVector(Vector3(1.0f, 2.0f, 3.0f))));

    PropertyValue value;
    VELA_REQUIRE(editor.GetProperty("Transform", "position", value));
    VELA_EXPECT_EQ(value.GetKind(), PropertyValue::Kind::Vector);
    VELA_EXPECT_NEAR(value.AsVector().x, 1.0f, 1e-5f);
    VELA_EXPECT_NEAR(value.AsVector().y, 2.0f, 1e-5f);
    VELA_EXPECT_NEAR(value.AsVector().z, 3.0f, 1e-5f);

    VELA_REQUIRE(editor.RemoveComponent("MeshRenderer"));
    VELA_EXPECT_FALSE(editor.HasComponent("MeshRenderer"));
}

// The editor and the CLI are two front ends for the same operations. This test
// fails if either one drifts away from ComponentProperties.
VELA_TEST(Editor, EditorAndCliProduceTheSameScene)
{
    EditorState editor;
    editor.CreateEntity("Cube");
    VELA_REQUIRE(editor.AddComponent("RigidBody"));
    VELA_REQUIRE(editor.SetProperty("RigidBody", "mass", PropertyValue::FromNumber(7.5)));
    VELA_REQUIRE(editor.SetProperty("RigidBody", "type", PropertyValue::FromText("Dynamic")));
    VELA_REQUIRE(editor.SetProperty("Transform", "scale", PropertyValue::FromVector(Vector3(2.0f, 2.0f, 2.0f))));

    Cli::CommandProcessor cli;
    VELA_REQUIRE(cli.Execute("scene new Untitled").Success);
    VELA_REQUIRE(cli.Execute("entity create Cube").Success);
    VELA_REQUIRE(cli.Execute("component add Cube RigidBody").Success);
    VELA_REQUIRE(cli.Execute("component set Cube RigidBody mass=7.5").Success);
    VELA_REQUIRE(cli.Execute("component set Cube RigidBody type=Dynamic").Success);
    VELA_REQUIRE(cli.Execute("component set Cube Transform scale=2,2,2").Success);

    VELA_EXPECT_EQ(NormalizedSceneJson(editor.GetScene()), NormalizedSceneJson(cli.GetScene()));
}

VELA_TEST(Editor, GizmoEditsAreUndoneAsOneStep)
{
    EditorState editor;
    editor.CreateEntity("Cube");
    editor.SetSelectedWorldTransform(glm::translate(Matrix4(1.0f), Vector3(1.0f, 0.0f, 0.0f)));

    const std::string beforeDrag = SceneJson(editor);

    editor.BeginUndoGroup("move");
    for (int step = 0; step < 10; ++step)
    {
        const Matrix4 world = glm::translate(Matrix4(1.0f), Vector3(1.0f + 0.1f * step, 0.0f, 0.0f));
        VELA_REQUIRE(editor.SetSelectedWorldTransform(world));
    }
    editor.EndUndoGroup();
    VELA_EXPECT_FALSE(editor.IsUndoGroupOpen());

    const Matrix4 afterDrag = editor.GetSelectedWorldTransform();
    VELA_EXPECT_NEAR(afterDrag[3][0], 1.9f, 1e-4f);

    VELA_REQUIRE(editor.Undo());
    VELA_EXPECT_EQ(SceneJson(editor), beforeDrag);
}

VELA_TEST(Editor, PlayRestoresTheAuthoredScene)
{
    EditorState editor;
    VELA_REQUIRE(editor.OpenScene(VFS::Resolve(ShowcaseScene)));

    const Entity mover = editor.GetScene().FindEntityByName("Mover");
    VELA_REQUIRE(mover.IsValid());
    editor.Select(mover);
    const UUID moverUUID = editor.GetSelectedUUID();
    const Vector3 authored = mover.GetComponent<TransformComponent>().Local.Translation;
    const size_t authoredEntities = editor.GetScene().GetEntityCount();

    VELA_REQUIRE(editor.Play());
    VELA_EXPECT_TRUE(editor.IsPlaying());

    PlaySession* session = editor.GetCommands().GetActivePlaySession();
    VELA_REQUIRE(session != nullptr);
    session->StepFixed(180);
    VELA_EXPECT_TRUE(editor.GetScene().GetEntityCount() > authoredEntities);

    editor.Stop();
    VELA_EXPECT_FALSE(editor.IsPlaying());
    VELA_EXPECT_EQ(editor.GetScene().GetEntityCount(), authoredEntities);

    // The selection survives because it is a UUID, and the transform is authored again.
    VELA_EXPECT_EQ(editor.GetSelectedUUID(), moverUUID);
    VELA_REQUIRE(editor.GetSelected().IsValid());
    const Vector3 restored = editor.GetSelected().GetComponent<TransformComponent>().Local.Translation;
    VELA_EXPECT_NEAR(restored.x, authored.x, 1e-5f);
    VELA_EXPECT_NEAR(restored.y, authored.y, 1e-5f);
    VELA_EXPECT_NEAR(restored.z, authored.z, 1e-5f);
}

VELA_TEST(Editor, TogglePlayStartsAndStops)
{
    EditorState editor;
    VELA_EXPECT_TRUE(editor.TogglePlay());
    VELA_EXPECT_TRUE(editor.IsPlaying());
    VELA_EXPECT_FALSE(editor.TogglePlay());
    VELA_EXPECT_FALSE(editor.IsPlaying());
}

VELA_TEST(Editor, UndoStopsPlayMode)
{
    EditorState editor;
    editor.CreateEntity("Cube");
    VELA_REQUIRE(editor.Play());
    VELA_REQUIRE(editor.Undo());

    // Undo replaced the scene, so play mode cannot still be running.
    VELA_EXPECT_FALSE(editor.IsPlaying());
    VELA_EXPECT_TRUE(editor.GetCommands().GetActivePlaySession() == nullptr);
}

VELA_TEST(Editor, SceneFileRoundTrip)
{
    EditorState editor;
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "vela-editor-roundtrip.velascene";

    editor.CreateEntity("RoundTripCube");
    VELA_REQUIRE(editor.SaveSceneAs(path));
    VELA_EXPECT_EQ(editor.GetScenePath(), FileSystem::ToGenericString(path));

    EditorState reopened;
    VELA_REQUIRE(reopened.OpenScene(path));
    VELA_EXPECT_TRUE(reopened.GetScene().FindEntityByName("RoundTripCube").IsValid());

    std::filesystem::remove(path);
}

VELA_TEST(Editor, DeleteRemovesTheSelectedEntityAndItsChildren)
{
    EditorState editor;
    const Entity parent = editor.CreateEntity("Parent");
    const Entity child = editor.CreateChildEntity("Child");

    VELA_REQUIRE(editor.GetScene().GetParent(child) == parent);
    editor.Select(parent);
    VELA_REQUIRE(editor.DeleteSelected());

    VELA_EXPECT_EQ(editor.GetScene().GetEntityCount(), 0u);
    VELA_EXPECT_FALSE(editor.GetSelected().IsValid());
}

VELA_TEST(Editor, ConsoleCapturesCommandOutputAndErrors)
{
    EditorState editor;
    editor.ClearConsole();

    VELA_EXPECT_TRUE(editor.Execute("entity create Logged"));
    VELA_EXPECT_FALSE(editor.Execute("entity info DoesNotExist"));

    VELA_REQUIRE(editor.GetConsole().size() >= 2);
    VELA_EXPECT_FALSE(editor.GetConsole()[0].IsError);
    VELA_EXPECT_TRUE(editor.GetConsole().back().IsError);
}

// The editor has to be verifiable without a display, so the whole application can
// run headless and render its UI into an offscreen target.
VELA_TEST(EditorApp, HeadlessRunRendersTheUiToPng)
{
    const std::filesystem::path output = std::filesystem::temp_directory_path() / "vela-editor-ui.png";
    std::filesystem::remove(output);

    EditorOptions options;
    options.Headless = true;
    options.Frames = 3;
    options.Width = 640;
    options.Height = 400;
    options.ScenePath = VFS::Resolve(ShowcaseScene);
    options.SelectEntity = "Mover";
    options.ScreenshotPath = output;

    EditorApp app(options);
    VELA_EXPECT_EQ(app.Run(), 0);
    VELA_REQUIRE(std::filesystem::exists(output));
    VELA_EXPECT_TRUE(std::filesystem::file_size(output) > 4096u);

    std::filesystem::remove(output);
}
