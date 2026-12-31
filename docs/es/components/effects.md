---
title: "Effects (effects)"
group: components
order: 90
summary: "Efectos de fondo y de superficie: blur (backdrop-filter), vibrancy/material (blur + saturación, brillo, contraste y tinte) y liquid glass (refracción, mirror, rim, sombra) leen lo pintado detrás; grain textura y ditheriza el contenido ya pintado; border beam dibuja un borde degradado animado con glow. Respetan radios, clip y máscara, y transicionan en hover."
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

> 🌐 [Read in English](../../en/components/effects.md)

# Effects — `effects`

Efectos de **fondo**: leen lo que ya está pintado detrás del nodo y lo
componen antes del contenido del propio nodo. Son una propiedad de `Style`,
así que cualquier `Element` puede llevarlos (contenedores, formas, botones,
inputs, paneles) sin que el componente sepa nada del efecto.

- Manifiesto: `components/effects/data/component.json` (id `effects`, version `0.1.0`)
- API tipada: `bamboo::effects::blur(...)`, `bamboo::effects::liquid_glass(...)`, `bamboo::effects::grain(...)`, `bamboo::effects::border_beam(...)`, `bamboo::effects::vibrancy(...)`
- Atajos fluidos: `Element::blur(sigma)`, `Element::blur_mask(top, bottom)`, `Element::liquid_glass(glass)`, `Element::grain(params)`, `Element::border_beam(params)`, `Element::vibrancy(sigma, params)`
- Cabeceras: `include/bamboo/components/effects/EffectsApi.hpp`, `include/bamboo/ui/style.hpp` (`Effect`, `LiquidGlass`)

## Blur

```cpp
Element panel = div().rounded(16.0f).blur(10.0f);
// o con máscara vertical:
effects::blur(panel, /*sigma=*/10.0f, /*mask_top=*/0.0f, /*mask_bottom=*/1.0f);
```

Blur gaussiano del backdrop con máscara vertical opcional, el equivalente a
`backdrop-filter: blur()` + `mask-image` en CSS.

## Vibrancy / materiales

```cpp
Vibrancy v;
v.saturation = 1.8f;      // 1 = sin cambios; 1.6-2.0 = material de iOS
v.brightness = 1.0f;
v.contrast = 1.0f;
v.tint = rgb(0x6D5BFF);   // transparente = sin tinte
v.tint_opacity = 0.28f;
panel.vibrancy(18.0f, v); // blur 18 + grade + tinte
```

Convierte el blur en un material de verdad: desenfoca el backdrop igual que
`blur` y **después** aplica saturación, brillo, contraste y tinte antes de
mezclarlo. Es el look de los materiales de iOS/macOS/visionOS y de Windows
Acrylic/Mica; no hay presets ni colores hardcodeados, todo sale de la API.

Misma semántica que blur: lee lo que está pintado detrás del nodo, así que el
fondo del elemento debe ser transparente o translúcido para que el material se
vea. Respeta radios, clip y la máscara vertical. El blur se cachea igual que
siempre; cambiar solo el grade o el tinte no vuelve a desenfocar el backdrop.

### Parámetros (`Vibrancy`)

| Campo | Default | Qué hace |
| --- | --- | --- |
| `saturation` | `1.8` | Saturación del backdrop; 1 = original. |
| `brightness` | `1.0` | Brillo (0.8 = material oscuro, 1.05 = claro). |
| `contrast` | `1.0` | Contraste alrededor de 0.5. |
| `tint` | transparente | Color del tinte; transparente = sin tinte. |
| `tint_opacity` | `0.0` | Cuánto cubre el tinte al backdrop graduado (0..1). |

El primer argumento de `vibrancy(sigma, params)` es el radio del blur en px
lógicos, igual que `blur(sigma)`.

La card **Vibrancy** de `bamboo_text_example` tiene Thin / Regular / Tinted /
Dark sobre una foto, para ver los cuatro materiales.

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

A diferencia de blur y liquid glass (que **reemplazan el backdrop que hay
detrás** del nodo), grain es un pase **post-contenido**: cuando el nodo ya
pintó su fondo, su texto y sus hijos, el servicio de backdrop captura esa
región y la vuelve a escribir con ruido y, si se pide, dithering ordenado.
Eso permite ditherizar un gradiente del propio nodo o texturar una card
completa. Respeta los radios y el clip; los hermanos posteriores y las
scrollbars quedan nítidos porque la barrera va antes que ellos. Los hijos en
capas `index()` separadas no entran en la captura.

### Parámetros (`Grain`)

| Campo | Default | Qué hace |
| --- | --- | --- |
| `intensity` | `0.06` | Amplitud del ruido (0..1). 0.10 es grano visible; 0.02 es textura fina. |
| `scale` | `1.0` | Tamaño de celda del ruido en px lógicos (1 = un píxel lógico por celda). |
| `dither` | `0.0` | 0 = apagado. Por encima, cuantiza a menos niveles de color con una matriz Bayer 4×4: es lo que elimina el banding de un gradiente. 0.3–0.5 es sutil; 1 es fuerte. |
| `speed` | `0.0` | Animación del ruido en ciclos/s (0 = quieto). El host repinta a 30 Hz mientras hay grano animado en pantalla. |

El color del ruido es neutro (monocromo); el shader suma la misma variación a
RGB, así que no tiñe la escena. La captura usa el servicio compartido de
backdrop, limitado a 2048×2048 px de dispositivo por región.

La card **Grain** de `bamboo_text_example` tiene los presets Off / Film /
Dither / Animate sobre un gradiente con texto, para ver los cuatro
comportamientos.

## Border beam / borde degradado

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

Un **gradiente cónico** recorre el contorno redondeado del nodo. Con
`beam > 0` un arco más brillante viaja por el borde a `speed` vueltas por
segundo, y `glow` añade una caída suave **fuera** de la silueta. Es el patrón
de los compositores de IA (ChatGPT/Claude/Copilot) y de las landing de
Linear/Resend.

Es un pase **post-contenido y sin captura**: se dibuja sobre el contenido ya
pintado del nodo, pero no lee el backdrop ni copia nada; el glow y el anillo
son geometría del shader. Por eso el coste es bajo y no depende del tamaño de
la escena. Respeta radios, clip y la rotación/velocidad es animable; con
`speed > 0` el host repinta a 60 Hz.

Los colores transparentes se resuelven desde el tema (`primary` → una mezcla
de `primary` y `fg`); el ejemplo elige violeta/cian explícitos, que es lo que
haría una app. Un nodo puede llevar **un** efecto: para combinar border beam
con blur/glass/grain, usá un nodo hijo superpuesto (el border beam se pinta
sobre lo anterior dentro de su propio pase).

### Parámetros (`BorderBeam`)

| Campo | Default | Qué hace |
| --- | --- | --- |
| `width` | `1.5` | Grosor del anillo; 0 con glow 0 apaga el efecto. |
| `glow` | `8.0` | Radio de caída del glow exterior (px lógicos). |
| `glow_strength` | `0.5` | Alpha del glow. |
| `speed` | `0.35` | Vueltas por segundo del arco (0 = estático). |
| `angle` | `0` | Rotación base en grados. |
| `softness` | `0.35` | Ancho angular del arco; 1.5 es muy ancho, 0.1 un trazo fino. |
| `beam` | `0.8` | 0 = solo el gradiente cónico; 1 = arco brillante. |
| `from` / `to` | transparente | Stops del gradiente; vacío = automático del tema. |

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

Es un port del camino de **una lente** de
[bilalgursen/liquid-glass](https://github.com/bilalgursen/liquid-glass) (MIT):
mismas unidades de diseño (todo cristal mide 120 unidades de alto, así que
un botón y un panel doblan, sombrean e iluminan en proporción), mismo campo
de altura y normal del bisel, refracción, reflexión superior, tinte,
sombreado interior, rim light, fresnel, **mirror del entorno** (el borde
refleja lo que hay alrededor), cáustica y sombra. Lo que la referencia lee
de canvases, aquí lo da el
[servicio de backdrop](../architecture/renderer.md#servicio-de-backdrop-mipmaps):
una copia con mipmaps de todo lo pintado antes del nodo, leída con
`textureSampleLevel` trilineal.

El nodo debe tener fondo transparente para que el cristal se vea; su
contenido (texto, iconos, hijos) se pinta encima.

### Parámetros (`LiquidGlass`)

| Campo | Default | Qué hace |
| --- | --- | --- |
| `refraction` | `1.0` | × el bend del borde de la referencia (44 unidades). |
| `magnify` | `0.0` | Aumento del centro. |
| `dispersion` | `0.12` | Separación de color en el borde. |
| `bend_curve` | `1.6` | Qué tan pegado al borde cae el bend. |
| `bevel` | `0.0` | Ancho del bisel en px lógicos; 0 = el del kit (0.42 × alto, contenido en esquinas cuadradas). |
| `blur` | `0.0` | Frost en px lógicos, como `blur()` de CSS. |
| `tint` | `0.6` | Cuánto cubre el tinte lo que se ve a través (0 = invisible, 1 = sólido). |
| `tint_color` | transparente | Color del tinte. Transparente = el del kit: blanco sobre página clara, negro sobre oscura (decidido con la `surface` del nodo). |
| `saturation` | `1.0` | Saturación de lo que se ve a través. |
| `rim` / `fresnel` | `1.0` | × rim light y × brillo fresnel. |
| `light` | `1.0` | × toda la luz del cristal. |
| `light_angle` | `270` | Hacia dónde se inclina el rim sin puntero (270 = arriba). |
| `cursor_light` | `true` | El rim se inclina hacia el puntero cuando está en la ventana. |
| `mirror` | `1.0` | × lo que el borde refleja del entorno (0 = nada). Solo el cristal claro refleja: con `tint` alto se apaga, como en el kit. |
| `shadow` | `1.0` | × la sombra que proyecta (0 = ninguna, p. ej. si el nodo ya usa `Style::shadow`). |

Valores del kit por componente: `GlassButton` = defaults (o `tint 0` para
cristal totalmente claro); `GlassCard` = `blur 3`, `tint 0.85` (0.62 en
página oscura), sin sombra propia; `GlassInput` = `tint 0.74`, `blur 3.5`.

### Máscara

La máscara vertical (`mask_top`, `mask_bottom`) vale igual que en el blur,
con una diferencia: en el cristal, el rango completo `0..1` (el default)
significa **sin máscara**. Un cristal que se desvanece en toda su altura no
es nunca lo que se quiere.

### Hover y transiciones

`hover_style` mezcla también el `Effect` (`mix(Effect, Effect, t)` en
`style.hpp`): un botón puede hincharse bajo el puntero cambiando `magnify`,
`tint` o `light` en su estilo de hover.

```cpp
Style hover = button.style();
LiquidGlass swollen;
swollen.magnify = 0.08f;
swollen.tint = 0.48f;
hover.effect.glass = swollen;
button.hover_style(hover);
```

### Coste y límites

- Compila su pipeline en el primer uso; una app sin cristal no paga nada.
- Por cristal y frame: una copia de la región + los niveles de mip que lee
  + un pase de shader sobre la caja del nodo y su sombra. La región de
  backdrop no puede superar 2048×2048 px de dispositivo (si la supera, el
  cristal se omite en ese frame).
- Mientras hay cristal en pantalla los frames son completos, y si alguno
  usa `cursor_light`, el host repinta en cada movimiento del puntero.
- No portado (no existe en una lente aislada): cohesión entre lentes,
  gotas y blobs, bends `radial` y `bezel`, luz de pulsación y glow de
  selección.

## Props del manifiesto

| Prop | Tipo | Default |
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
| `tint_color` | string | `""` (automático) |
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
| `beam_from` | string | `""` (tema) |
| `beam_to` | string | `""` (tema) |
| `vibrancy_saturation` | number | `1.8` |
| `vibrancy_brightness` | number | `1.0` |
| `vibrancy_contrast` | number | `1.0` |
| `vibrancy_tint` | string | `""` (sin tinte) |
| `vibrancy_tint_opacity` | number | `0.0` |

`kind` acepta `"blur"`, `"vibrancy"` (alias `"material"`), `"liquid_glass"`,
`"grain"` y `"border_beam"`.

## Ejemplo

La card **Liquid glass** de `bamboo_text_example`
(`examples/text/cards/liquid_glass.cpp`) tiene dos escenas: la demo del
botón claro del kit reconstruida 1:1 (rejilla fina y botón xl de 64 px con
`tint 0`), y una card, botones y un input del kit sobre una foto con texto,
que se hinchan en hover.

La card **Vibrancy** (`examples/text/cards/vibrancy.cpp`) pone un panel de
material sobre una foto con cuatro presets; el blur y el grade son del API.

La card **Border beam** (`examples/text/cards/border_beam.cpp`) tiene los
presets Off / Gradient / Beam sobre un panel oscuro; el gradiente y el glow
los elige la app con la API.

La card **Grain** (`examples/text/cards/grain.cpp`) muestra el pase
post-contenido sobre un gradiente con texto: Off, Film (grano quieto), Dither
(cuantización Bayer suave) y Animate (grano a 30 Hz).

La card **Liquid glass sliders** (`examples/text/cards/liquid_glass_sliders.cpp`)
reproduce los dos sliders de la web: el `RangeSlider` (pastilla blanca en
reposo que al agarrarla se abre en una lente clara sobre la pista, de 132×68
a 245×120 unidades) y el "Slide to explore" (`GlassSlideToConfirm` xl: perilla
de vidrio escarchado que se aclara y se hincha al agarrarla, vuelve sola si
se suelta antes del final y confirma al llegar). Son `div` con
`focusable()` + `on_pointer_down/move/up` y el efecto de cristal; el
`press` es un spring que avanza con `Ui::schedule_after`.

## Animaciones enlazadas

- Rol `enter` → clip `effects/enter/glass_reveal` (cableado automático por el registro).
- Rol `loop` → clip `effects/loop/glass_breathe` (cableado automático por el registro).

Son datos del manifiesto: cambiarlas recarga en caliente con la ventana abierta. Catálogo completo e inspiración en [Catálogo de animaciones](../guides/animations-catalog.md) y [guía de animaciones](../guides/animations.md).

## Relacionado

- [Renderer](../architecture/renderer.md) — barreras, servicio de backdrop, orden de pintado.
- [Índice de componentes](README.md)