#pragma once

#include "Vela/Core/Base.h"
#include "Vela/Physics/PhysicsWorld.h"
#include "Vela/Scene/Scene.h"
#include "Vela/Scripting/ScriptEngine.h"

namespace Vela
{
    // Runs a scene the way a shipped game does: scripts first, then a fixed
    // physics step, repeated until the frame budget is spent. The runtime player,
    // the command line `simulate` command and the gameplay tests all drive this
    // class, so playing a scene in the editor and exporting it use one code path.
    class PlaySession
    {
    public:
        static constexpr float FixedTimeStep = PhysicsWorld::FixedTimeStep;
        static constexpr uint32_t MaxStepsPerUpdate = PhysicsWorld::MaxStepsPerAdvance;

        explicit PlaySession(Scene& scene);
        ~PlaySession();

        PlaySession(const PlaySession&) = delete;
        PlaySession& operator=(const PlaySession&) = delete;

        // Creates physics bodies and calls OnCreate on every script.
        bool Start();
        // Calls OnDestroy on every script and tears the systems down.
        void Stop();
        bool IsPlaying() const { return m_Playing; }

        // Consumes wall clock time in fixed steps. A stalled frame drops the
        // backlog instead of trying to catch up forever.
        uint32_t Update(float deltaTime);

        // Runs an exact number of fixed steps, which keeps tests and tooling
        // deterministic regardless of machine speed.
        uint32_t StepFixed(uint32_t stepCount);

        // Playing an authored scene must not destroy the author's work: the session
        // snapshots the scene on Start and restores it on Stop, so the editor gets
        // exactly what it had before Play. The runtime player turns this off.
        void SetRestoreOnStop(bool restore) { m_RestoreOnStop = restore; }
        bool GetRestoreOnStop() const { return m_RestoreOnStop; }
        bool HasSnapshot() const { return !m_Snapshot.empty(); }

        void SetTimeScale(float timeScale);
        float GetTimeScale() const { return m_TimeScale; }

        uint32_t GetTickCount() const { return m_TickCount; }
        float GetAccumulator() const { return m_Accumulator; }

        PhysicsWorld& GetPhysics() { return m_Physics; }
        const PhysicsWorld& GetPhysics() const { return m_Physics; }
        ScriptEngine& GetScripts() { return m_Scripts; }
        const ScriptEngine& GetScripts() const { return m_Scripts; }
        Scene& GetScene() { return m_Scene; }

    private:
        Scene& m_Scene;
        PhysicsWorld m_Physics;
        ScriptEngine m_Scripts;
        float m_Accumulator = 0.0f;
        float m_TimeScale = 1.0f;
        uint32_t m_TickCount = 0;
        bool m_Playing = false;
        bool m_RestoreOnStop = true;
        std::string m_Snapshot;
    };
}
