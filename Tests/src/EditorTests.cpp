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

VELA_TEST(EditorCamera, StartsFramedOnTheOrigin)
{
    EditorCamera camera;
    const Vector3 target = camera.GetTarget();

    VELA_EXPECT_NEAR(target.x, 0.0f, 1e-4f);
    VELA_EXPECT_NEAR(target.y, 1.0f, 1e-4f);
    VELA_EXPECT_NEAR(target.z, 0.0f, 1e-4f);
    // Framed means behind the target, above the ground plane, looking down at it.
    VELA_EXPECT_TRUE(camera.GetPosition().y > 1.0f);
    VELA_EXPECT_TRUE(camera.GetForward().y < 0.0f);
}

VELA_TEST(EditorCamera, MouseLookTurnsWithoutMoving)
{
    EditorCamera camera;
    camera.SetPosition(Vector3(2.0f, 3.0f, 4.0f));
    camera.SetYawPitch(0.0f, 0.0f);

    const Vector3 before = camera.GetPosition();
    camera.Look(0.5f, 0.25f);

    VELA_EXPECT_NEAR(camera.GetYaw(), 0.5f, 1e-5f);
    VELA_EXPECT_NEAR(camera.GetPitch(), 0.25f, 1e-5f);
    VELA_EXPECT_NEAR(glm::length(camera.GetPosition() - before), 0.0f, 0.0f);

    // Positive yaw turns right and positive pitch looks up.
    const Vector3 forward = camera.GetForward();
    VELA_EXPECT_TRUE(forward.x < 0.0f);
    VELA_EXPECT_TRUE(forward.y > 0.0f);
}

VELA_TEST(EditorCamera, PitchIsClampedAndNeverMovesTheCamera)
{
    EditorCamera camera;
    camera.SetPosition(Vector3(1.0f, 2.0f, 3.0f));

    camera.Look(0.0f, 10.0f);
    VELA_EXPECT_NEAR(camera.GetPitch(), EditorCamera::MaxPitch, 1e-5f);

    camera.Look(0.0f, -100.0f);
    VELA_EXPECT_NEAR(camera.GetPitch(), -EditorCamera::MaxPitch, 1e-5f);

    VELA_EXPECT_NEAR(camera.GetPosition().x, 1.0f, 0.0f);
    VELA_EXPECT_NEAR(camera.GetPosition().y, 2.0f, 0.0f);
    VELA_EXPECT_NEAR(camera.GetPosition().z, 3.0f, 0.0f);

    // Looking straight down still leaves a usable basis for the renderer and for
    // horizontal flight.
    camera.Look(0.0f, -100.0f);
    VELA_EXPECT_TRUE(camera.GetForward().y < -0.99f);
    VELA_EXPECT_TRUE(std::isfinite(camera.GetRight().x));
}

VELA_TEST(EditorCamera, ForwardFollowsTheFullViewDirection)
{
    EditorCamera camera;
    camera.SetPosition(Vector3(0.0f));

    // Yaw 90 degrees turns the view onto -X, so forward has to travel along -X.
    camera.SetYawPitch(glm::radians(90.0f), 0.0f);
    const Vector3 forward = camera.GetForward();
    VELA_EXPECT_NEAR(forward.x, -1.0f, 1e-4f);
    VELA_EXPECT_NEAR(forward.z, 0.0f, 1e-4f);

    camera.Fly(Vector3(0.0f, 0.0f, 1.0f), 1.0f);
    VELA_EXPECT_NEAR(camera.GetPosition().x, -EditorCamera::DefaultMoveSpeed, 1e-3f);
    VELA_EXPECT_NEAR(camera.GetPosition().y, 0.0f, 1e-5f);
    VELA_EXPECT_NEAR(camera.GetPosition().z, 0.0f, 1e-3f);

    // Backwards is the exact opposite of forward.
    camera.SetPosition(Vector3(0.0f));
    camera.Fly(Vector3(0.0f, 0.0f, -1.0f), 1.0f);
    VELA_EXPECT_NEAR(camera.GetPosition().x, EditorCamera::DefaultMoveSpeed, 1e-3f);
}

VELA_TEST(EditorCamera, LookingDownAndUpMovesForwardDownAndUp)
{
    const float pitch = glm::radians(45.0f);
    const float step = EditorCamera::DefaultMoveSpeed * std::cos(pitch);
    const float climb = EditorCamera::DefaultMoveSpeed * std::sin(pitch);

    EditorCamera diving;
    diving.SetPosition(Vector3(0.0f, 10.0f, 0.0f));
    diving.SetYawPitch(0.0f, -pitch);
    diving.Fly(Vector3(0.0f, 0.0f, 1.0f), 1.0f);

    VELA_EXPECT_TRUE(diving.GetPosition().y < 10.0f);
    VELA_EXPECT_NEAR(diving.GetPosition().y, 10.0f - climb, 1e-3f);
    VELA_EXPECT_NEAR(diving.GetPosition().z, -step, 1e-3f);

    EditorCamera climbing;
    climbing.SetPosition(Vector3(0.0f, 10.0f, 0.0f));
    climbing.SetYawPitch(0.0f, pitch);
    climbing.Fly(Vector3(0.0f, 0.0f, 1.0f), 1.0f);

    VELA_EXPECT_NEAR(climbing.GetPosition().y, 10.0f + climb, 1e-3f);
    VELA_EXPECT_NEAR(climbing.GetPosition().z, -step, 1e-3f);

    // Looking as far down as the pitch clamp allows is (almost) a pure dive: the
    // remaining horizontal step is the 1 degree the clamp holds back.
    EditorCamera straightDown;
    straightDown.SetPosition(Vector3(0.0f, 10.0f, 0.0f));
    straightDown.SetYawPitch(0.0f, -EditorCamera::MaxPitch);
    straightDown.Fly(Vector3(0.0f, 0.0f, 1.0f), 1.0f);
    VELA_EXPECT_NEAR(straightDown.GetPosition().y,
        10.0f - EditorCamera::DefaultMoveSpeed * std::sin(EditorCamera::MaxPitch), 1e-3f);
    VELA_EXPECT_NEAR(straightDown.GetPosition().z,
        -EditorCamera::DefaultMoveSpeed * std::cos(EditorCamera::MaxPitch), 1e-3f);
}

VELA_TEST(EditorCamera, StrafeFollowsTheCameraOrientation)
{
    EditorCamera camera;
    camera.SetPosition(Vector3(0.0f));
    camera.SetYawPitch(glm::radians(90.0f), 0.0f);

    camera.Fly(Vector3(1.0f, 0.0f, 0.0f), 1.0f);
    const Vector3 right = camera.GetRight();
    VELA_EXPECT_NEAR(camera.GetPosition().x, right.x * EditorCamera::DefaultMoveSpeed, 1e-3f);
    VELA_EXPECT_NEAR(camera.GetPosition().z, right.z * EditorCamera::DefaultMoveSpeed, 1e-3f);
    VELA_EXPECT_NEAR(camera.GetPosition().y, 0.0f, 1e-5f);

    camera.SetPosition(Vector3(0.0f));
    camera.Fly(Vector3(-1.0f, 0.0f, 0.0f), 1.0f);
    VELA_EXPECT_NEAR(camera.GetPosition().x, -right.x * EditorCamera::DefaultMoveSpeed, 1e-3f);
    VELA_EXPECT_NEAR(camera.GetPosition().z, -right.z * EditorCamera::DefaultMoveSpeed, 1e-3f);
}

VELA_TEST(EditorCamera, FlightNeverChangesTheOrientation)
{
    EditorCamera camera;
    camera.SetPosition(Vector3(2.0f, 5.0f, -3.0f));
    camera.SetYawPitch(0.9f, -0.6f);

    const Vector3 forward = camera.GetForward();
    const Vector3 right = camera.GetRight();

    camera.Fly(Vector3(0.0f, 0.0f, 1.0f), 0.5f, true);
    camera.Fly(Vector3(1.0f, 1.0f, -1.0f), 0.5f);

    VELA_EXPECT_NEAR(camera.GetYaw(), 0.9f, 1e-6f);
    VELA_EXPECT_NEAR(camera.GetPitch(), -0.6f, 1e-6f);
    VELA_EXPECT_NEAR(glm::length(camera.GetForward() - forward), 0.0f, 1e-6f);
    VELA_EXPECT_NEAR(glm::length(camera.GetRight() - right), 0.0f, 1e-6f);
    // And the travelled distance is now genuinely three dimensional.
    VELA_EXPECT_TRUE(std::abs(camera.GetPosition().y - 5.0f) > 0.1f);
}

VELA_TEST(EditorCamera, QAndEAreTheVerticalFlightKeys)
{
    EditorCamera camera;
    camera.SetPosition(Vector3(0.0f));
    camera.SetYawPitch(0.4f, glm::radians(60.0f));

    camera.Fly(Vector3(0.0f, 1.0f, 0.0f), 0.5f);
    VELA_EXPECT_TRUE(camera.GetPosition().y > 1.0f);
    VELA_EXPECT_NEAR(camera.GetPosition().x, 0.0f, 1e-5f);
    VELA_EXPECT_NEAR(camera.GetPosition().z, 0.0f, 1e-5f);

    camera.SetPosition(Vector3(0.0f));
    camera.Fly(Vector3(0.0f, -1.0f, 0.0f), 0.5f);
    VELA_EXPECT_TRUE(camera.GetPosition().y < -1.0f);
}

VELA_TEST(EditorCamera, DiagonalFlightIsNotFasterThanStraightFlight)
{
    EditorCamera straight;
    straight.SetPosition(Vector3(0.0f));
    straight.SetYawPitch(0.0f, 0.0f);
    straight.Fly(Vector3(0.0f, 0.0f, 1.0f), 0.25f);

    EditorCamera diagonal;
    diagonal.SetPosition(Vector3(0.0f));
    diagonal.SetYawPitch(0.0f, 0.0f);
    diagonal.Fly(Vector3(1.0f, 0.0f, 1.0f), 0.25f);

    VELA_EXPECT_NEAR(glm::length(diagonal.GetPosition()), glm::length(straight.GetPosition()), 1e-4f);
}

VELA_TEST(EditorCamera, FlightIsFrameRateIndependent)
{
    EditorCamera fastFrames;
    fastFrames.SetPosition(Vector3(0.0f));
    fastFrames.SetYawPitch(0.3f, -0.2f);
    for (int frame = 0; frame < 120; ++frame)
        fastFrames.Fly(Vector3(0.0f, 0.0f, 1.0f), 1.0f / 120.0f);

    EditorCamera slowFrames;
    slowFrames.SetPosition(Vector3(0.0f));
    slowFrames.SetYawPitch(0.3f, -0.2f);
    for (int frame = 0; frame < 10; ++frame)
        slowFrames.Fly(Vector3(0.0f, 0.0f, 1.0f), 1.0f / 10.0f);

    VELA_EXPECT_NEAR(glm::length(fastFrames.GetPosition()), glm::length(slowFrames.GetPosition()), 1e-3f);
    VELA_EXPECT_NEAR(glm::length(fastFrames.GetPosition()), EditorCamera::DefaultMoveSpeed, 1e-3f);
}

VELA_TEST(EditorCamera, ShiftMultipliesTheFlightSpeed)
{
    EditorCamera normal;
    normal.SetPosition(Vector3(0.0f));
    normal.SetYawPitch(0.0f, 0.0f);
    normal.Fly(Vector3(0.0f, 0.0f, 1.0f), 0.5f, false);

    EditorCamera boost;
    boost.SetPosition(Vector3(0.0f));
    boost.SetYawPitch(0.0f, 0.0f);
    boost.Fly(Vector3(0.0f, 0.0f, 1.0f), 0.5f, true);

    VELA_EXPECT_NEAR(glm::length(boost.GetPosition()),
        glm::length(normal.GetPosition()) * EditorCamera::FastMoveMultiplier, 1e-3f);
}

VELA_TEST(EditorCamera, DollyMovesAlongTheViewDirection)
{
    EditorCamera camera;
    camera.SetPosition(Vector3(0.0f));
    camera.SetYawPitch(0.0f, 0.0f);

    camera.Dolly(2.0f);
    VELA_EXPECT_NEAR(camera.GetPosition().z, -2.0f, 1e-4f);
    VELA_EXPECT_NEAR(camera.GetPosition().x, 0.0f, 1e-4f);
    VELA_EXPECT_NEAR(camera.GetPosition().y, 0.0f, 1e-4f);
}

VELA_TEST(EditorCamera, PanSlidesTheCameraSideways)
{
    EditorCamera camera;
    camera.SetPosition(Vector3(0.0f));
    camera.SetYawPitch(0.0f, 0.0f);

    camera.Pan(2.0f, 1.0f);
    VELA_EXPECT_NEAR(camera.GetPosition().x, 2.0f, 1e-4f);
    VELA_EXPECT_NEAR(camera.GetPosition().y, 1.0f, 1e-4f);
    VELA_EXPECT_NEAR(camera.GetPosition().z, 0.0f, 1e-4f);
}

VELA_TEST(EditorCamera, FocusFramesThePointAndKeepsTheOrientation)
{
    EditorCamera camera;
    camera.SetYawPitch(0.9f, -0.4f);
    const float yaw = camera.GetYaw();
    const float pitch = camera.GetPitch();

    const Vector3 point(3.0f, 2.0f, -1.0f);
    camera.Focus(point, 1.0f);

    VELA_EXPECT_NEAR(camera.GetYaw(), yaw, 1e-6f);
    VELA_EXPECT_NEAR(camera.GetPitch(), pitch, 1e-6f);

    // The focused point lands in the middle of the frame, in front of the camera.
    const RenderView view = camera.GetRenderView();
    const Vector4 clip = view.GetViewProjection() * Vector4(point, 1.0f);
    VELA_REQUIRE(std::abs(clip.w) > 1e-4f);
    VELA_EXPECT_NEAR(clip.x / clip.w, 0.0f, 1e-3f);
    VELA_EXPECT_NEAR(clip.y / clip.w, 0.0f, 1e-3f);
    VELA_EXPECT_TRUE(clip.w > 0.0f);

    // A bigger radius frames from further away, so the object still fits.
    camera.Focus(point, 4.0f);
    VELA_EXPECT_TRUE(glm::length(camera.GetTarget() - point) < 1e-3f);
    VELA_EXPECT_TRUE(glm::length(camera.GetPosition() - point) > 4.0f);
}

VELA_TEST(EditorCamera, MoveSpeedIsClamped)
{
    EditorCamera camera;
    camera.SetMoveSpeed(1e9f);
    VELA_EXPECT_NEAR(camera.GetMoveSpeed(), EditorCamera::MaxMoveSpeed, 1e-4f);

    camera.SetMoveSpeed(-5.0f);
    VELA_EXPECT_NEAR(camera.GetMoveSpeed(), EditorCamera::MinMoveSpeed, 1e-4f);
}

VELA_TEST(EditorCamera, RenderViewMatchesTheCameraState)
{
    EditorCamera camera;
    camera.SetViewportSize(1600, 900);
    camera.SetPosition(Vector3(1.0f, 2.0f, 3.0f));
    camera.SetYawPitch(0.5f, -0.3f);

    const RenderView view = camera.GetRenderView();
    VELA_EXPECT_NEAR(view.Position.x, 1.0f, 1e-4f);
    VELA_EXPECT_NEAR(view.Position.y, 2.0f, 1e-4f);
    VELA_EXPECT_NEAR(view.Position.z, 3.0f, 1e-4f);
    VELA_EXPECT_EQ(view.Width, 1600u);
    VELA_EXPECT_EQ(view.Height, 900u);

    // A point one unit along the forward direction sits in the middle of the frame.
    const Vector3 ahead = camera.GetPosition() + camera.GetForward() * 5.0f;
    const Vector4 clip = view.GetViewProjection() * Vector4(ahead, 1.0f);
    VELA_REQUIRE(clip.w > 1e-4f);
    VELA_EXPECT_NEAR(clip.x / clip.w, 0.0f, 1e-3f);
    VELA_EXPECT_NEAR(clip.y / clip.w, 0.0f, 1e-3f);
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
