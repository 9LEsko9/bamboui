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

namespace bamboo::platform::win32 {

// GDI/DIB presentation of the CPU first frame into the (cloaked) window DC.
// The content is real scene pixels so the window can be uncloaked without a
// blank frame while the WebGPU swapchain finishes its first Present.
bool present_rgba_window(void* hwnd, int width, int height, const uint8_t* rgba,
                         int row_stride_bytes);

} // namespace bamboo::platform::win32
