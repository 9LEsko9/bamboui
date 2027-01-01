---
title: "Superficie Dawn externa (renderizado WebGPU personalizado)"
group: guides
order: 176
summary: "Incrusta pipelines de renderizado WebGPU/Dawn personalizados dentro de una ventana BamboUI compartiendo el device, la queue y el command encoder por frame en un target offscreen RGBA8Unorm + Depth32Float opcional sin readback a CPU."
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

> 🌐 [Read in English](../../en/guides/external-dawn-surface.md)

# Superficie Dawn externa

`bamboo::gpu::ExternalDawnSurface` permite que una aplicación grabe pases personalizados de renderizado y cómputo WebGPU/Dawn directamente en un target offscreen gestionado por BamboUI (`RGBA8Unorm` más un adjunto opcional `Depth32Float`) y componga el resultado dentro del árbol de interfaz retenido **sin readback a CPU** y **sin envíos adicionales a la cola GPU**.

A diferencia de las [superficies nativas](native-surfaces.md), que aíslan plugins externos `.so`/`.dll`/`.dylib` detrás de una ABI C, `ExternalDawnSurface` es una **API C++ en el mismo proceso** pensada para aplicaciones que enlazan directamente con BamboUI y Dawn y necesitan toda la flexibilidad de WebGPU: shaders WGSL propios, prueba de profundidad, pipelines de cómputo a renderizado, layouts personalizados de vértices/almacenamiento o subidas de datos de alta frecuencia.

---

## Cabecera y dependencias

```cpp
#include <bamboo/gpu/ExternalDawnSurface.hpp>
```

`ExternalDawnSurface.hpp` declara por adelantado los structs opacos de la ABI C de Dawn (`WGPUInstanceImpl`, `WGPUDeviceImpl`, `WGPUQueueImpl`, `WGPUCommandEncoderImpl`, `WGPUTextureViewImpl`). Quienes no incluyan cabeceras de Dawn no pagan ninguna dependencia de compilación; quienes incluyan `<webgpu/webgpu.h>` o `<dawn/webgpu_cpp.h>` obtienen seguridad de tipos en tiempo de compilación en todos los handles de `ExternalDawnContext`.

---

## Primeros pasos

El siguiente ejemplo mínimo limpia el target offscreen usando el command encoder compartido de BamboUI y adjunta la superficie a un nodo `box()` normal:

```cpp
#include <bamboo/app.hpp>
#include <bamboo/gpu/ExternalDawnSurface.hpp>
#include <dawn/webgpu_cpp.h>

#include <memory>

int main() {
    using namespace bamboo;

    auto surface = std::make_shared<gpu::ExternalDawnSurface>();
    surface->set_with_depth(true);       // adjunto Depth32Float opcional
    surface->set_animated(true);         // redibujado continuo
    surface->set_paint_hz(60.0f);        // ritmo fijo de 60 Hz

    surface->set_record_callback(
        [](const gpu::ExternalDawnContext& ctx, std::string* /*error*/) -> bool {
            // Préstamos transitorios por frame: válidos SOLO hasta que retorne este callback.
            wgpu::CommandEncoder encoder(ctx.command_encoder);
            wgpu::TextureView color_view(ctx.color_view);

            wgpu::RenderPassColorAttachment color{};
            color.view = color_view;
            color.loadOp = wgpu::LoadOp::Clear;
            color.storeOp = wgpu::StoreOp::Store;
            color.clearValue = {0.08, 0.11, 0.18, 1.0};

            wgpu::RenderPassDescriptor rp{};
            rp.colorAttachmentCount = 1;
            rp.colorAttachments = &color;

            wgpu::RenderPassDepthStencilAttachment depth{};
            if (ctx.depth_enabled && ctx.depth_view) {
                depth.view = wgpu::TextureView(ctx.depth_view);
                depth.depthLoadOp = wgpu::LoadOp::Clear;
                depth.depthStoreOp = wgpu::StoreOp::Store;
                depth.depthClearValue = 1.0f;
                rp.depthStencilAttachment = &depth;
            }

            wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&rp);
            // ... enlazar pipelines, buffers y emitir llamadas de dibujo ...
            pass.End(); // OBLIGATORIO antes de retornar
            return true;
        });

    surface->set_shutdown_callback([]() {
        // Liberar aquí todos los wgpu::Buffer, wgpu::Texture,
        // wgpu::BindGroup y wgpu::RenderPipeline creados por la aplicación.
    });

    WindowOptions opts;
    opts.title = "ExternalDawnSurface";
    opts.width = 960;
    opts.height = 640;

    return run(opts, [&](Ui& /*ui*/) {
        return box()
            .width_percent(100.0f)
            .height_percent(100.0f)
            .custom_paint(surface);
    });
}
```

Hay un ejemplo interactivo completo (cubo 3D con prueba de profundidad, shaders WGSL propios, órbita con ratón, zoom y controles de profundidad/animación) en `examples/external_dawn_surface/main.cpp`.

---

## Referencia de la API

### `bamboo::gpu::ExternalDawnContext`

Se pasa por referencia `const` a `RecordFn` en el hilo de UI/renderizado.

| Campo | Tipo | Descripción |
| --- | --- | --- |
| `struct_size` | `uint32_t` | `sizeof(ExternalDawnContext)` para comprobaciones defensivas de ABI. |
| `abi_version` | `uint32_t` | Actualmente `kExternalDawnAbiVersion` (`1u`). |
| `instance` | `WGPUInstanceImpl*` | Instancia Dawn prestada. |
| `device` | `WGPUDeviceImpl*` | Dispositivo Dawn prestado y compartido con BamboUI. |
| `queue` | `WGPUQueueImpl*` | Cola Dawn prestada y compartida con BamboUI. |
| `command_encoder` | `WGPUCommandEncoderImpl*` | Command encoder activo del frame en BamboUI. |
| `color_view` | `WGPUTextureViewImpl*` | Vista del target de color offscreen (`RGBA8Unorm`). |
| `depth_view` | `WGPUTextureViewImpl*` | Vista de profundidad (`Depth32Float`) si `depth_enabled == true`, en caso contrario `nullptr`. |
| `width`, `height` | `uint32_t` | Dimensiones en píxeles físicos del target offscreen (acotadas a `[1, gpu::GpuLimits::max_offscreen_dimension]`, 4096 por defecto y configurable hasta 16384). |
| `color_format` | `TextureFormat` | Formato del adjunto de color (`TextureFormat::RGBA8Unorm`). |
| `depth_format` | `TextureFormat` | Formato del adjunto de profundidad (`TextureFormat::Depth32Float`). |
| `sample_count` | `uint32_t` | Número de muestras MSAA (actualmente `1`). |
| `device_generation` | `uint64_t` | Identificador monótono del `WGPUDevice` activo. Se incrementa si el dispositivo se recrea. |
| `now_seconds` | `double` | Marca de tiempo del frame del host en segundos. |
| `depth_enabled` | `bool` | `true` cuando se solicitó `set_with_depth(true)` y `depth_view` no es nulo. |
| `resized` | `bool` | `true` en el primer renderizado o cuando cambiaron las dimensiones o el adjunto de profundidad. |
| `device_changed` | `bool` | `true` en el primer renderizado con un dispositivo o cuando cambió `device_generation`. |

### `bamboo::gpu::ExternalDawnSurface`

Implementa `bamboo::CustomPaintSource` (`kind() == CustomPaintKind::ExternalDawn`).

- `uint64_t id() const` — Identificador único monótono usado internamente como clave de los targets offscreen (evita colisiones por reutilización de punteros).
- `void set_record_callback(RecordFn fn)` — Seguro entre hilos. Se invoca en el hilo de UI/renderizado fuera de los bloqueos internos. Si retorna `false` y rellena `*error`, BamboUI pinta el placeholder de error hasta que un renderizado posterior retorne `true`.
- `void set_post_submit_callback(PostSubmitFn fn)` — Seguro entre hilos. Se invoca en el hilo de UI/renderizado inmediatamente después de enviar el command buffer del frame a la cola GPU (marca el **envío a la cola**, no la finalización en GPU ni la presentación en pantalla).
- `void set_shutdown_callback(ShutdownFn fn)` — Seguro entre hilos. Se invoca en el hilo de UI/renderizado antes de destruir el `WGPUDevice` de BamboUI o antes de cambiar a un nuevo `device_generation`.
- `void set_with_depth(bool value)` — Adjunto opcional `Depth32Float` (por defecto `false`).
- `void set_premultiplied(bool value)` — Indica si el color renderizado usa alfa premultiplicado (por defecto `false`).
- `void set_animated(bool value)` — Modo de redibujado continuo (`false` = bajo demanda / dirigido por eventos).
- `void set_paint_hz(float hz)` — Frecuencia máxima en Hz cuando está animado (`0` = sin límite). Usa ritmo de rejilla fija para evitar deriva.
- `void invalidate() const` — Invalidación sin bloqueos y segura entre hilos; marca la superficie para redibujar en el siguiente frame.
- `static void wake_main_loop()` — Despertar seguro entre hilos para hilos de fondo en modo dirigido por eventos. Activa un flag atómico y publica un evento vacío en GLFW evitando despertares perdidos. Llamarlo solo mientras un bucle `App::run` esté activo.

---

## Propiedad y ciclo de vida de los recursos

BamboUI conserva la propiedad total de todos los objetos GPU del host. Los handles en `ExternalDawnContext` son **préstamos sin transferencia de propiedad**.

| Recurso | Propietario | Tiempo de vida válido | Reglas de uso |
| --- | --- | --- | --- |
| `WGPUInstance` (`instance`) | BamboUI | Hasta `ShutdownFn` / cambio de `device_generation` | Solo préstamo; no destruir. |
| `WGPUDevice` (`device`) | BamboUI | Hasta `ShutdownFn` / cambio de `device_generation` | Solo préstamo; crear pipelines/buffers propios y liberarlos en `ShutdownFn`. |
| `WGPUQueue` (`queue`) | BamboUI | Hasta `ShutdownFn` / cambio de `device_generation` | Solo préstamo; `WriteBuffer`/`WriteTexture` permitidos en el hilo de UI; no enviar el encoder de BamboUI. |
| `WGPUCommandEncoder` (`command_encoder`) | BamboUI | **Solo durante una llamada a `RecordFn`** | Grabar pases únicamente; **nunca** llamar a `Finish()`, `Release()` ni retenerlo entre frames. |
| `WGPUTextureView` (`color_view`, `depth_view`) | BamboUI | **Solo durante una llamada a `RecordFn`** | Usar solo en pases de renderizado; **nunca** retener entre frames (se recrean al redimensionar). |
| `WGPUTexture` offscreen (color y profundidad) | BamboUI | Gestionado por `Renderer` | Se recrea automáticamente al redimensionar o cambiar `with_depth`. |
| Pipelines, buffers, texturas y bind groups propios | Aplicación | Creados en `device`, liberados antes del cierre | Recrear cuando `ctx.device_changed` sea `true`; liberar en `ShutdownFn`. |
| Instancia `ExternalDawnSurface` | Aplicación (`std::shared_ptr`) | Controlado por la aplicación | Mantener viva mientras esté adjunta al árbol de UI. |

### Conteo de referencias en Dawn C++ (`wgpu::ObjectBase` frente a `Acquire`)

Al envolver un handle C prestado de `ExternalDawnContext` con las clases C++ de Dawn (`<dawn/webgpu_cpp.h>`):

```cpp
// CORRECTO: ObjectBase(CType) llama a AddRef en el constructor y a Release en el destructor.
wgpu::Device device(ctx.device);
wgpu::CommandEncoder encoder(ctx.command_encoder);
wgpu::TextureView color(ctx.color_view);

// INCORRECTO — NO HACER ESTO:
// Acquire() adopta el handle SIN llamar a AddRef, provocando una doble liberación
// y use-after-free cuando el objeto sale de ámbito.
// wgpu::Device broken = wgpu::Device::Acquire(ctx.device); // ¡ERROR!
```

Usa siempre el constructor de conversión (`wgpu::Device(ctx.device)`), nunca `Acquire()`, para handles prestados.

---

## Sincronización y seguridad del Command Encoder

1. **Command Encoder compartido:** `RecordFn` recibe el `WGPUCommandEncoder` activo del frame de BamboUI. Todos los pases de cómputo y renderizado grabados dentro de `RecordFn` se ordenan antes del pase de composición de la UI dentro del **mismo command buffer** y se envían en un único `wgpuQueueSubmit`.
2. **Invariante de cierre de pases:** Cada `BeginRenderPass` o `BeginComputePass` abierto dentro de `RecordFn` **debe** cerrarse con `End()` antes de retornar (incluso en rutas de error). Dejar un pase abierto invalida el encoder compartido para el resto del frame.
3. **Orden cómputo-a-renderizado:** Puedes grabar un pase de cómputo seguido de un pase de renderizado en `ctx.command_encoder` dentro de la misma llamada a `RecordFn`; WebGPU garantiza la visibilidad de escrituras en buffers de almacenamiento entre pases del mismo encoder.
4. **Afinidad de hilos:** `RecordFn`, `PostSubmitFn` y `ShutdownFn` se invocan siempre en el hilo de UI/renderizado de BamboUI. Los hilos de fondo pueden llamar de forma segura a `set_*_callback()`, `invalidate()` y `ExternalDawnSurface::wake_main_loop()`, pero **no** deben invocar `RecordFn`, leer `error()`/`failed()` ni usar `command_encoder` directamente. `error()` devuelve una referencia al string de error propiedad del hilo de UI; leerlo solo en el hilo de UI/renderizado.
5. **Actualizaciones dirigidas por eventos desde hilos de fondo:**
   ```cpp
   // En el hilo de fondo tras publicar datos nuevos de forma segura:
   surface->invalidate();
   bamboo::gpu::ExternalDawnSurface::wake_main_loop();
   ```

---

## Memoria y pruebas de soak

La API no conserva allocaciones CPU por frame: los targets offscreen de color y
profundidad se cachean por superficie y se reutilizan hasta un resize o cambio
de dispositivo. El ejemplo incluye un modo de control para pruebas de memoria:

```bash
build/bamboo_external_dawn_surface_example --max-runtime 90 --fixed-info
```

Con `--fixed-info` el texto de la barra lateral queda constante mientras la
superficie 3D sigue renderizando; la RSS se mantiene plana (~25,7 MiB, +0,02 MiB
en 70 s en el control Linux). Sin él, el ejemplo actualiza `Frames: N` dos
veces por segundo, lo que introduce strings nuevos en las cachés acotadas de
texto/layout de BamboUI (~+1,7 MiB en 70 s): es llenado esperado de caché, no
una fuga de `ExternalDawnSurface`.

## Limitaciones conocidas

- **Target offscreen de una muestra:** `sample_count` es actualmente `1` (no hay target MSAA gestionado por el host). Las aplicaciones que necesiten MSAA pueden usar una textura multimuestra propia y resolverla en `ctx.color_view`.
- **Formatos fijos de color y profundidad:** El target de color offscreen es `RGBA8Unorm` y el target opcional de profundidad es `Depth32Float`.
- **Límites y características del dispositivo del host:** Los renderers externos heredan los límites y características activados por `gpu::Device` de BamboUI. Quienes requieran características opcionales de WebGPU (como `TimestampQuery`) deben consultarlas con `wgpu::Device::HasFeature()` en tiempo de ejecución.
- **Sin propiedad del swapchain:** BamboUI siempre controla el swapchain de la ventana y el ritmo de presentación. `PostSubmitFn` se ejecuta tras el envío a la cola GPU, no tras la finalización en GPU ni el vsync.
- **Estado de validación:** probado en Linux/X11 con Vulkan; el cross-build MSVC de Windows enlaza la DLL, los tests y el ejemplo (Wine corre la suite y omite los casos GPU si no hay adaptador); macOS aún no está probado.
- **Notificación de cierre para superficies desconectadas:** el renderer recuerda cada `ExternalDawnSurface` pintada al menos una vez (como referencia débil, sin extender su vida). Al cerrar la aplicación se invoca `ShutdownFn` aunque la superficie se haya desconectado del árbol después de pintarse. Una superficie que nunca se pintó no llegó a grabar, así que sigue siendo tu responsabilidad liberar los recursos creados antes del primer frame. Ante un cambio de `device_generation`, las superficies adjuntas se notifican de inmediato y recrean recursos en el siguiente frame grabado.
