// Copyright 2026 BamboUI Contributors
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>

namespace bamboo::platform::linux_x11 {

// Copies an RGBA8 CPU-rendered frame into a Pixmap and installs it as the
// window background pixmap before the window is mapped, so the first mapped
// pixels are real content (never a blank/white/black flash). Returns the
// pixmap id through out_pixmap (0 on failure). libX11 is resolved with
// dlopen, matching the rest of BamboUI's Linux X11 code.
bool install_background_image_rgba(void* display, uint64_t window,
                                   int width, int height, const uint8_t* rgba,
                                   int row_stride_bytes, uint64_t* out_pixmap);

// Clears the temporary background pixmap after the GPU frame has taken over.
void release_background_image(void* display, uint64_t window, uint64_t pixmap);

} // namespace bamboo::platform::linux_x11
