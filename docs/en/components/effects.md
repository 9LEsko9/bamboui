---
title: "Effects (effects)"
group: components
order: 90
summary: "Background and surface effects: blur (backdrop-filter), vibrancy/material (blur + saturation, brightness, contrast and tint), and liquid glass (refraction, mirror, rim, shadow) read what was painted behind; grain textures and dithers already painted content; border beam draws an animated gradient border with glow. They respect radii, clip and mask, and transition on hover."
---

<!--
  Copyright 2026 BamboUI Contributors

  Licensed under the Apache License, Version 2.0 (the "License");
  you may not use this file except in compliance with the License.
  You may obtain a copy of the License at

      http://www.apache.org/licenses/LICENSE-2.0

  Unless required by applicable law or agreed to in writing, software
  distributed under the License is distributed on an "AS IS" BASIS,
  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
  See the License for the specific language governing permissions and
  limitations under the License.

  SPDX-License-Identifier: Apache-2.0
-->

> 🌐 [Leer en español](../../es/components/effects.md)

# Effects — `effects`

**Background** effects: they read what is already painted behind the node and
composite it before the node's own content. They are a property of `Style`,
so any `Element` can carry them (containers, shapes, buttons,
inputs, panels) without the component knowing anything about the effect.

- Manifest: `components/effects/data/component.json` (id `effects`, version `0.1.0`)
- Typed API: `bamboo::effects::blur(...)`, `bamboo::effects::liquid_glass(...)`, `bamboo::effects::grain(...)`, `bamboo::effects::border_beam(...)`, `bamboo::effects::vibrancy(...)`
- Fluent shortcuts: `Element::blur(sigma)`, `Element::blur_mask(top, bottom)`, `Element::liquid_glass(glass)`, `Element::grain(params)`, `Element::border_beam(params)`, `Element::vibrancy(sigma, params)`
- Headers: `include/bamboo/components/effects/EffectsApi.hpp`, `include/bamboo/ui/style.hpp` (`Effect`, `LiquidGlass`)

## Blur

```cpp
Element panel = div().rounded(16.0f).blur(10.0f);
// o con máscara vertical:
effects::blur(panel, /*sigma=*/10.0f, /*mask_top=*/0.0f, /*mask_bottom=*/1.0f);
```

Gaussian blur of the backdrop with an optional vertical mask, the equivalent of
`backdrop-filter: blur()` + `mask-image` in CSS.

## Vibrancy / materials

```cpp
Vibrancy v;
v.saturation = 1.8f;      // 1 = sin cambios; 1.6-2.0 = material de iOS
v.brightness = 1.0f;
v.contrast = 1.0f;
v.tint = rgb(0x6D5BFF);   // transparente = sin tinte
v.tint_opacity = 0.28f;
panel.vibrancy(18.0f, v); // blur 18 + grade + tinte
```

Turns blur into a real material: it blurs the backdrop just like
`blur` and **then** applies saturation, brightness, contrast, and tint before
blending. It is the look of iOS/macOS/visionOS materials and Windows
Acrylic/Mica; there are no presets or hardcoded colors, everything comes from the API.

Same semantics as blur: it reads what is painted behind the node, so the
element's background must be transparent or translucent for the material to
show. It respects radii, clip, and the vertical mask. Blur is cached as usual;
changing only the grade or tint does not blur the backdrop again.

### Parameters (`Vibrancy`)

| Field | Default | What it does |
| --- | --- | --- |
| `saturation` | `1.8` | Backdrop saturation; 1 = original. |
| `brightness` | `1.0` | Brightness (0.8 = dark material, 1.05 = light). |
| `contrast` | `1.0` | Contrast around 0.5. |
| `tint` | transparent | Tint color; transparent = no tint. |
| `tint_opacity` | `0.0` | How much the tint covers the graded backdrop (0..1). |

The first argument of `vibrancy(sigma, params)` is the blur radius in logical px,
same as `blur(sigma)`.

The **Vibrancy** card in `bamboo_text_example` has Thin / Regular / Tinted /
Dark over a photo, to see the four materials.

## Grain

```cpp
// Grano de película sobre el contenido ya pintado del panel.
Grain g;
g.intensity = 0.10f;   // amplitud del ruido
g.scale = 1.0f;        // tamaño de celda en px lógicos
g.dither = 0.0f;       // 0 = apagado; > 0 = dithering ordenado
g.speed = 0.0f;        // animación en ciclos/s; 0 = quieto
panel.grain(g);

// Atajo:
div().grain(0.08f /*intensity*/, 1.0f /*scale*/, 0.35f /*dither*/, 2.0f /*speed*/);
```

Unlike blur and liquid glass (which **replace the backdrop behind** the node),
grain is a **post-content** pass: when the node has already painted its
background, text, and children, the backdrop service captures that
region and writes it back with noise and, if requested, ordered dithering.
That allows dithering a gradient of the node itself or texturing a whole
card. It respects radii and clip; later siblings and scrollbars stay sharp
because the barrier comes before them. Children on separate `index()`
layers are not included in the capture.

### Parameters (`Grain`)

| Field | Default | What it does |
| --- | --- | --- |
| `intensity` | `0.06` | Noise amplitude (0..1). 0.10 is visible grain; 0.02 is fine texture. |
| `scale` | `1.0` | Noise cell size in logical px (1 = one logical pixel per cell). |
| `dither` | `0.0` | 0 = off. Above that, quantizes to fewer color levels with a 4×4 Bayer matrix: that is what removes gradient banding. 0.3–0.5 is subtle; 1 is strong. |
| `speed` | `0.0` | Noise animation in cycles/s (0 = still). The host repaints at 30 Hz while animated grain is on screen. |

The noise color is neutral (monochrome); the shader adds the same variation to
RGB, so it does not tint the scene. The capture uses the shared backdrop service, limited to 2048×2048 device px per region.

The **Grain** card in `bamboo_text_example` has Off / Film /
Dither / Animate presets over a gradient with text, to see the four
behaviors.

## Border beam / gradient border

```cpp
BorderBeam beam;
beam.width = 1.5f;         // grosor del anillo (px lógicos)
beam.glow = 8.0f;          // radio del glow exterior
beam.glow_strength = 0.55f;
beam.speed = 0.45f;        // vueltas por segundo (0 = quieto)
beam.softness = 0.35f;     // ancho angular del arco brillante
beam.beam = 0.9f;          // 0 = solo gradiente cónico, 1 = arco
beam.from = rgb(0x8B5CF6);
beam.to = rgb(0x22D3EE);
panel.border_beam(beam);
```

A **conic gradient** travels around the node's rounded outline. With
`beam > 0` a brighter arc travels along the border at `speed` revolutions per
second, and `glow` adds a soft falloff **outside** the silhouette. It is the
pattern of AI composers (ChatGPT/Claude/Copilot) and Linear/Resend landings.

It is a **post-content, capture-free** pass: it is drawn over the node's already
painted content, but reads neither the backdrop nor copies anything; the glow and ring
are shader geometry. That is why its cost is low and independent of scene
size. It respects radii and clip, and rotation/speed are animatable; with
`speed > 0` the host repaints at 60 Hz.

Transparent colors resolve from the theme (`primary` → a mix of
`primary` and `fg`); the example picks explicit violet/cyan, which is what an
app would do. A node can carry **one** effect: to combine border beam
with blur/glass/grain, use an overlaid child node (border beam paints over
the previous content within its own pass).

### Parameters (`BorderBeam`)

| Field | Default | What it does |
| --- | --- | --- |
| `width` | `1.5` | Ring thickness; 0 with glow 0 turns the effect off. |
| `glow` | `8.0` | Outer glow falloff radius (logical px). |
| `glow_strength` | `0.5` | Glow alpha. |
| `speed` | `0.35` | Arc revolutions per second (0 = static). |
| `angle` | `0` | Base rotation in degrees. |
| `softness` | `0.35` | Arc angular width; 1.5 is very wide, 0.1 a thin stroke. |
| `beam` | `0.8` | 0 = conic gradient only; 1 = bright arc. |
| `from` / `to` | transparent | Gradient stops; empty = automatic from the theme. |

## Liquid glass

```cpp
Element button = ui.components().create("button", ui, Props{}
    .set("value", "Play").set("background", "transparent").set("radius", 999.0));
button.liquid_glass();                // valores del kit: cristal claro con tinte 0.6

LiquidGlass card;                     // como GlassCard
card.blur = 3.0f;
card.tint = 0.85f;
card.shadow = 0.0f;
div().rounded(22.0f).p(16.0f).liquid_glass(card);
```

It is a port of the **single-lens** path of
[bilalgursen/liquid-glass](https://github.com/bilalgursen/liquid-glass) (MIT):
same design units (every glass is 120 units tall, so a button and a panel bend,
shadow, and light proportionally), same height field and bevel normal, refraction,
top reflection, tint, inner shading, rim light, fresnel, **environment mirror**
(the border reflects what is around it), caustic, and shadow. What the reference reads
from canvases is provided here by the
[backdrop service](../architecture/renderer.md#backdrop-service-mipmaps):
a copy with mipmaps of everything painted before the node, read with
trilinear `textureSampleLevel`.

The node must have a transparent background for the glass to show; its
content (text, icons, children) is painted on top.

### Parameters (`LiquidGlass`)

| Field | Default | What it does |
| --- | --- | --- |
| `refraction` | `1.0` | × the reference border bend (44 units). |
| `magnify` | `0.0` | Center magnification. |
| `dispersion` | `0.12` | Color separation at the border. |
| `bend_curve` | `1.6` | How close to the border the bend falls. |
| `bevel` | `0.0` | Bevel width in logical px; 0 = kit's (0.42 × height, clipped in square corners). |
| `blur` | `0.0` | Frost in logical px, like CSS `blur()`. |
| `tint` | `0.6` | How much the tint covers what is seen through (0 = invisible, 1 = solid). |
| `tint_color` | transparent | Tint color. Transparent = kit's: white on a light page, black on dark (decided from the node's `surface`). |
| `saturation` | `1.0` | Saturation of what is seen through. |
| `rim` / `fresnel` | `1.0` | × rim light and × fresnel brightness. |
| `light` | `1.0` | × all glass lighting. |
| `light_angle` | `270` | Where the rim tilts without a pointer (270 = up). |
| `cursor_light` | `true` | The rim tilts toward the pointer when it is in the window. |
| `mirror` | `1.0` | × what the border reflects from the environment (0 = none). Only clear glass reflects: high `tint` turns it off, as in the kit. |
| `shadow` | `1.0` | × the shadow it casts (0 = none, e.g., if the node already uses `Style::shadow`). |

Kit values per component: `GlassButton` = defaults (or `tint 0` for
totally clear glass); `GlassCard` = `blur 3`, `tint 0.85` (0.62 on a dark
page), no shadow of its own; `GlassInput` = `tint 0.74`, `blur 3.5`.

### Mask

The vertical mask (`mask_top`, `mask_bottom`) works the same as in blur,
with one difference: in glass, the full `0..1` range (the default)
means **no mask**. A glass fading over its whole height is
never what you want.

### Hover and transitions

`hover_style` also blends the `Effect` (`mix(Effect, Effect, t)` in
`style.hpp`): a button can swell under the pointer by changing `magnify`,
`tint`, or `light` in its hover style.

```cpp
Style hover = button.style();
LiquidGlass swollen;
swollen.magnify = 0.08f;
swollen.tint = 0.48f;
hover.effect.glass = swollen;
button.hover_style(hover);
```

### Cost and limits

- It compiles its pipeline on first use; an app with no glass pays nothing.
- Per glass and frame: one copy of the region + the mip levels it reads
  + one shader pass over the node's box and its shadow. The backdrop
  region cannot exceed 2048×2048 device px (if it does, the glass is skipped that
  frame).
- While glass is on screen, frames are full, and if any of them
  use `cursor_light`, the host repaints on every pointer move.
- Not ported (does not exist in an isolated lens): cohesion between lenses,
  droplets and blobs, `radial` and `bezel` bends, press light, and selection
  glow.

## Manifest props

| Prop | Type | Default |
| --- | --- | --- |
| `kind` | string | `"blur"` |
| `blur` | number | `8` |
| `mask_top` | number | `0` |
| `mask_bottom` | number | `1` |
| `refraction` | number | `1.0` |
| `magnify` | number | `0.0` |
| `dispersion` | number | `0.12` |
| `bend_curve` | number | `1.6` |
| `bevel` | number | `0.0` |
| `tint` | number | `0.6` |
| `tint_color` | string | `""` (automatic) |
| `saturation` | number | `1.0` |
| `rim` | number | `1.0` |
| `fresnel` | number | `1.0` |
| `light` | number | `1.0` |
| `light_angle` | number | `270.0` |
| `cursor_light` | boolean | `true` |
| `mirror` | number | `1.0` |
| `shadow` | number | `1.0` |
| `intensity` | number | `0.06` |
| `grain_scale` | number | `1.0` |
| `dither` | number | `0.0` |
| `speed` | number | `0.0` |
| `border_width` | number | `1.5` |
| `glow` | number | `8.0` |
| `glow_strength` | number | `0.5` |
| `beam_speed` | number | `0.35` |
| `beam_angle` | number | `0.0` |
| `beam_softness` | number | `0.35` |
| `beam_amount` | number | `0.8` |
| `beam_from` | string | `""` (theme) |
| `beam_to` | string | `""` (theme) |
| `vibrancy_saturation` | number | `1.8` |
| `vibrancy_brightness` | number | `1.0` |
| `vibrancy_contrast` | number | `1.0` |
| `vibrancy_tint` | string | `""` (no tint) |
| `vibrancy_tint_opacity` | number | `0.0` |

`kind` accepts `"blur"`, `"vibrancy"` (alias `"material"`), `"liquid_glass"`,
`"grain"`, and `"border_beam"`.

## Example

The **Liquid glass** card in `bamboo_text_example`
(`examples/text/cards/liquid_glass.cpp`) has two scenes: the kit's light-button
demo rebuilt 1:1 (fine grid and 64 px xl button with
`tint 0`), and a card, buttons, and an input from the kit over a photo with text,
which swell on hover.

The **Vibrancy** card (`examples/text/cards/vibrancy.cpp`) puts a material panel
over a photo with four presets; blur and grade are from the API.

The **Border beam** card (`examples/text/cards/border_beam.cpp`) has the
Off / Gradient / Beam presets over a dark panel; the app chooses the gradient and glow
with the API.

The **Grain** card (`examples/text/cards/grain.cpp`) shows the
post-content pass over a gradient with text: Off, Film (still grain), Dither
(subtle Bayer quantization), and Animate (grain at 30 Hz).

The **Liquid glass sliders** card (`examples/text/cards/liquid_glass_sliders.cpp`)
reproduces the web's two sliders: the `RangeSlider` (white pill at rest that opens
into a clear lens over the track when grabbed, from 132×68 to 245×120 units) and
"Slide to explore" (`GlassSlideToConfirm` xl: frosted glass knob that clears and
swells when grabbed, returns by itself if released before the end, and confirms on
reaching it). They are `div`s with
`focusable()` + `on_pointer_down/move/up` and the glass effect; the
`press` is a spring advanced with `Ui::schedule_after`.

## Bound animations

- Role `enter` → clip `effects/enter/glass_reveal` (automatic wiring by the registry).
- Role `loop` → clip `effects/loop/glass_breathe` (automatic wiring by the registry).

They are manifest data: changing them hot-reloads with the window open. Full catalog and inspiration in [Animation catalog](../guides/animations-catalog.md) and [animations guide](../guides/animations.md).

## Related

- [Renderer](../architecture/renderer.md) — barriers, backdrop service, paint order.
- [Component index](README.md)
