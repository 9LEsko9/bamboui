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

#include "win32_cpu_present.hpp"

#if defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <vector>

namespace bamboo::platform::win32 {

bool present_rgba_window(void* hwnd_void, int width, int height, const uint8_t* rgba,
                         int row_stride_bytes) {
    if (!hwnd_void || !rgba || width <= 0 || height <= 0 ||
        row_stride_bytes < width * 4) {
        return false;
    }
    std::vector<uint8_t> bgra(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
    for (int y = 0; y < height; ++y) {
        const uint8_t* src = rgba + static_cast<size_t>(y) * static_cast<size_t>(row_stride_bytes);
        uint8_t* dst = bgra.data() + static_cast<size_t>(y) * static_cast<size_t>(width) * 4u;
        for (int x = 0; x < width; ++x) {
            dst[x * 4 + 0] = src[x * 4 + 2];
            dst[x * 4 + 1] = src[x * 4 + 1];
            dst[x * 4 + 2] = src[x * 4 + 0];
            dst[x * 4 + 3] = 0xFF;
        }
    }
    HWND hwnd = static_cast<HWND>(hwnd_void);
    HDC dc = ::GetDC(hwnd);
    if (!dc) return false;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height; // top-down DIB
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    const int rows = ::StretchDIBits(dc, 0, 0, width, height, 0, 0, width, height,
                                     bgra.data(), &info, DIB_RGB_COLORS, SRCCOPY);
    ::ReleaseDC(hwnd, dc);
    ::GdiFlush();
    return rows != 0;
}

} // namespace bamboo::platform::win32

#endif
