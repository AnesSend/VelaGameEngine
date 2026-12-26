---
name: vela-renderer-debug
description: Diagnose a wrong frame in the Vela renderer (black screen, magenta clear colour, missing geometry, NaN pixels, broken IBL or bloom). Use when a render test fails, when a scene renders black or unlit, or when shader output has to be traced.
triggers:
- vela renderer
- black frame
- render test failing
- shader debugging
---

# Debugging a Vela frame

Work from the outside in. Every step below is a real, cheap experiment; never guess twice in a row.

## 1. Find out which stage broke

The scene pass writes `SceneColor` (RGBA16F); bloom, tonemap and composite consume it.

```bash
cd build/bin && ./VelaTests --filter RendersSceneWithGeometryAndLighting --verbose
python3 -c "from PIL import Image; i=Image.open('TestOutput/SceneRender.png').convert('RGB'); print(i.getpixel((10,10)), i.getpixel((80,60)))"
```

- Uniform colour equal to the clear colour: nothing reached the framebuffer, or the post chain died.
- Uniform black while `SceneColor` had content: bloom/tonemap produced NaN or the composite never ran.
- Save `renderer.Instance.GetHDRTexture()` next to the LDR image to separate scene from post.

## 2. Bisect the scene features

Toggle one `SceneEnvironment` flag at a time (`EnableShadows`, `EnableSSAO`, `EnableBloom`) and re-run.
A feature that turns the frame black is producing NaN or inf that the bloom blur then spreads across
the whole image.

## 3. Locate NaN inside a shader

Inject a temporary tail in `Assets/Shaders/<Stage>.frag` before the real output and encode flags in
channels, so a single run answers several questions:

```glsl
o_Color = vec4(any(isnan(termA)) ? 1.0 : 0.0, any(isnan(termB)) ? 1.0 : 0.0, 0.0, 1.0);
return;
```

Then read pixels with PIL. `(231,0,0)` means channel 0 was 1.0 after ACES + gamma, so treat any
value above ~200 as "true". Print an ASCII map over the image when a region matters.

## 4. Check the usual suspects in this engine

| Symptom | Cause |
| --- | --- |
| Geometry collapses to a point / zero model matrix | push constants missing from the pipeline's binding layout |
| Flat surfaces NaN, curved surfaces fine | implicit-LOD `texture()` with zero derivatives; use `textureLod(..., 0.0)` |
| Everything black after enabling bloom | NaN or inf in `SceneColor`, spread by the blur |
| Sky renders but no geometry | depth prepass wrote nothing, or the opaque pass uses the wrong depth func |
| Object invisible at close range | projection built with the OpenGL depth convention while Vulkan clips z < 0 |

## 5. Confirm the fix

Restore the shader to a real output, re-run the renderer suite, and check the PNG visually:

```bash
python3 -c "from PIL import Image; Image.open('TestOutput/SceneRender.png').convert('RGB').resize((640,480), Image.NEAREST).save('/tmp/big.png')"
```

Delete every debug shader edit and `printf` before committing; the tests must pass with the shipping
shaders, and the render test asserts on pixels so a regression cannot slip through again.
