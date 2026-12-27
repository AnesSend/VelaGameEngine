#include "VelaPch.h"

#include "Vela/Game/PlaySession.h"

#include "Vela/Scene/SceneSerializer.h"

namespace Vela
{
    PlaySession::PlaySession(Scene& scene)
        : m_Scene(scene), m_Physics(scene), m_Scripts(scene, &m_Physics)
    {
    }

    PlaySession::~PlaySession()
    {
        Stop();
    }

    bool PlaySession::Start()
    {
        if (m_Playing)
            return true;

        m_Accumulator = 0.0f;
        m_TickCount = 0;

        if (m_RestoreOnStop)
        {
            SceneSerializer serializer(m_Scene);
            m_Snapshot = serializer.SerializeToString();
        }

        m_Physics.Initialize();
        m_Playing = m_Scripts.Initialize();
        return m_Playing;
    }

    void PlaySession::Stop()
    {
        if (!m_Playing)
            return;

        // Scripts first: OnDestroy may still query physics bodies.
        m_Scripts.Shutdown();
        m_Physics.Shutdown();
        m_Accumulator = 0.0f;
        m_Playing = false;

        if (!m_Snapshot.empty())
        {
            SceneSerializer serializer(m_Scene);
            if (!serializer.DeserializeFromString(m_Snapshot))
                VELA_CORE_ERROR("Failed to restore the scene after play; the scene is left as played");
            m_Snapshot.clear();
        }
    }

    uint32_t PlaySession::Update(float deltaTime)
    {
        if (!m_Playing || deltaTime <= 0.0f)
            return 0;

        m_Accumulator += deltaTime * m_TimeScale;

        uint32_t steps = 0;
        while (m_Accumulator >= FixedTimeStep && steps < MaxStepsPerUpdate)
        {
            StepFixed(1);
            m_Accumulator -= FixedTimeStep;
            ++steps;
        }

        if (steps == MaxStepsPerUpdate)
            m_Accumulator = 0.0f;

        return steps;
    }

    uint32_t PlaySession::StepFixed(uint32_t stepCount)
    {
        if (!m_Playing)
            return 0;

        for (uint32_t step = 0; step < stepCount; ++step)
        {
            m_Scripts.Update(FixedTimeStep);
            m_Physics.Step();
            ++m_TickCount;
        }

        return stepCount;
    }

    void PlaySession::SetTimeScale(float timeScale)
    {
        m_TimeScale = std::clamp(timeScale, 0.0f, 16.0f);
    }
}
