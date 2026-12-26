---
name: vela-testing
description: Add, run and extend the Vela unit test suite. Use when writing tests for engine code, when a test must cover a new component or scripting API, or when deciding what the scene test must exercise.
triggers:
- vela tests
- add unit test
- VelaTests
---

# Testing Vela

## Run

```bash
cmake --build build -j 16
cd build/bin && ./VelaTests                     # everything
cd build/bin && ./VelaTests --filter Renderer   # one subsystem
cd build/bin && ./VelaTests --filter Renderer --verbose
```

Exit code is non-zero on failure, so CI can call it directly.

## Write

Tests live in `Tests/src/<Subsystem>Tests.cpp` and use the tiny framework in `Tests/Framework`.

```cpp
#include "VelaTest.h"

VELA_TEST(Renderer, SomethingSpecific)
{
    VELA_REQUIRE(condition);          // aborts the test
    VELA_EXPECT_TRUE(flag);           // records a failure, keeps going
    VELA_EXPECT_EQ(actual, expected);
    VELA_EXPECT_NEAR(actual, expected, tolerance);
}
```

Rules:

- One file per subsystem; every new engine feature lands with tests in the same commit.
- Assert on behaviour and data, not on "a file exists". Renderer tests read pixels back with
  `ReadbackTexture` and check regions (sky blue, geometry lit, ground not black).
- Rendering tests use the `HeadlessRenderer` helper (headless Vulkan on lavapipe, no display needed).
- Write artefacts to `TestOutput/` inside the working directory; tests must not depend on the
  developer's machine.
- No mocks of engine internals: create real scenes, real assets from `Assets/`, real GPU work.

## Coverage target

The renderer scene test (`Renderer.RendersSceneWithGeometryAndLighting`) is the integration gate. It
must exercise every component and every renderer feature that exists: glTF meshes, PBR materials with
textures, directional and point lights, shadows, SSAO, bloom, tonemapping, HDRI IBL. When a feature
is added, extend this scene so the feature is covered, and keep the pixel assertions strict enough
that a black frame fails.
