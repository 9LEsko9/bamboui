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

#include "x11_cpu_present.hpp"

#if defined(__linux__)

#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include <dlfcn.h>

#include <vector>

namespace bamboo::platform::linux_x11 {

namespace {

struct X11Api {
    using CreateImageFn = XImage* (*)(Display*, Visual*, unsigned int, int, int, char*, unsigned int,
                                      unsigned int, int, int);
    using CreatePixmapFn = Pixmap (*)(Display*, Drawable, unsigned int, unsigned int, unsigned int);
    using CreateGcFn = GC (*)(Display*, Drawable, unsigned long, XGCValues*);
    using PutImageFn = int (*)(Display*, Drawable, GC, XImage*, int, int, int, int, unsigned int,
                               unsigned int);
    using FreeGcFn = int (*)(Display*, GC);
    using FreePixmapFn = int (*)(Display*, Pixmap);
    using SetBgPixmapFn = int (*)(Display*, Window, Pixmap);
    using FlushFn = int (*)(Display*);
    using FreeFn = int (*)(void*);

    CreateImageFn create_image = nullptr;
    CreatePixmapFn create_pixmap = nullptr;
    CreateGcFn create_gc = nullptr;
    PutImageFn put_image = nullptr;
    FreeGcFn free_gc = nullptr;
    FreePixmapFn free_pixmap = nullptr;
    SetBgPixmapFn set_bg_pixmap = nullptr;
    FlushFn flush = nullptr;
    FreeFn xfree = nullptr;
    bool valid = false;

    X11Api() {
        void* h = dlopen("libX11.so.6", RTLD_NOW | RTLD_GLOBAL);
        if (!h) h = dlopen("libX11.so", RTLD_NOW | RTLD_GLOBAL);
        if (!h) return;
        create_image = reinterpret_cast<CreateImageFn>(dlsym(h, "XCreateImage"));
        create_pixmap = reinterpret_cast<CreatePixmapFn>(dlsym(h, "XCreatePixmap"));
        create_gc = reinterpret_cast<CreateGcFn>(dlsym(h, "XCreateGC"));
        put_image = reinterpret_cast<PutImageFn>(dlsym(h, "XPutImage"));
        free_gc = reinterpret_cast<FreeGcFn>(dlsym(h, "XFreeGC"));
        free_pixmap = reinterpret_cast<FreePixmapFn>(dlsym(h, "XFreePixmap"));
        set_bg_pixmap = reinterpret_cast<SetBgPixmapFn>(dlsym(h, "XSetWindowBackgroundPixmap"));
        flush = reinterpret_cast<FlushFn>(dlsym(h, "XFlush"));
        xfree = reinterpret_cast<FreeFn>(dlsym(h, "XFree"));
        valid = create_image && create_pixmap && create_gc && put_image && free_gc &&
                free_pixmap && set_bg_pixmap && flush && xfree;
    }
};

const X11Api& api() {
    static const X11Api instance;
    return instance;
}

} // namespace

bool install_background_image_rgba(void* display_ptr, uint64_t window_id,
                                   int width, int height, const uint8_t* rgba,
                                   int row_stride_bytes, uint64_t* out_pixmap) {
    if (out_pixmap) *out_pixmap = 0;
    if (!display_ptr || !window_id || !rgba || width <= 0 || height <= 0 ||
        row_stride_bytes < width * 4) {
        return false;
    }
    const X11Api& x = api();
    if (!x.valid) return false;
    auto* display = static_cast<Display*>(display_ptr);
    const Window window = static_cast<Window>(window_id);

    XWindowAttributes attrs{};
    using GetAttrsFn = int (*)(Display*, Window, XWindowAttributes*);
    static auto get_attrs = reinterpret_cast<GetAttrsFn>(dlsym(RTLD_DEFAULT, "XGetWindowAttributes"));
    if (!get_attrs) {
        void* h = dlopen("libX11.so.6", RTLD_NOW | RTLD_GLOBAL);
        if (!h) h = dlopen("libX11.so", RTLD_NOW | RTLD_GLOBAL);
        get_attrs = h ? reinterpret_cast<GetAttrsFn>(dlsym(h, "XGetWindowAttributes")) : nullptr;
    }
    if (!get_attrs || !get_attrs(display, window, &attrs)) return false;

    std::vector<uint8_t> bgrx(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
    for (int y = 0; y < height; ++y) {
        const uint8_t* src = rgba + static_cast<size_t>(y) * static_cast<size_t>(row_stride_bytes);
        uint8_t* dst = bgrx.data() + static_cast<size_t>(y) * static_cast<size_t>(width) * 4u;
        for (int px = 0; px < width; ++px) {
            dst[px * 4 + 0] = src[px * 4 + 2];
            dst[px * 4 + 1] = src[px * 4 + 1];
            dst[px * 4 + 2] = src[px * 4 + 0];
            dst[px * 4 + 3] = 0xFF;
        }
    }

    XImage* image = x.create_image(display, attrs.visual, static_cast<unsigned int>(attrs.depth),
                                   ZPixmap, 0, reinterpret_cast<char*>(bgrx.data()), width, height,
                                   32, width * 4);
    if (!image) return false;
    Pixmap pixmap = x.create_pixmap(display, window, static_cast<unsigned int>(width),
                                    static_cast<unsigned int>(height),
                                    static_cast<unsigned int>(attrs.depth));
    if (!pixmap) {
        image->data = nullptr;
        x.xfree(image);
        return false;
    }
    GC gc = x.create_gc(display, pixmap, 0, nullptr);
    if (!gc) {
        image->data = nullptr;
        x.xfree(image);
        x.free_pixmap(display, pixmap);
        return false;
    }
    x.put_image(display, pixmap, gc, image, 0, 0, 0, 0, static_cast<unsigned int>(width),
                static_cast<unsigned int>(height));
    x.free_gc(display, gc);
    image->data = nullptr;
    x.xfree(image);
    x.set_bg_pixmap(display, window, pixmap);
    x.flush(display);
    if (out_pixmap) *out_pixmap = pixmap;
    return true;
}

void release_background_image(void* display_ptr, uint64_t window_id, uint64_t pixmap_id) {
    if (!display_ptr || !pixmap_id) return;
    const X11Api& x = api();
    if (!x.valid) return;
    auto* display = static_cast<Display*>(display_ptr);
    if (window_id) x.set_bg_pixmap(display, static_cast<Window>(window_id), None);
    x.free_pixmap(display, static_cast<Pixmap>(pixmap_id));
    x.flush(display);
}

} // namespace bamboo::platform::linux_x11

#else

namespace bamboo::platform::linux_x11 {
bool install_background_image_rgba(void*, uint64_t, int, int, const uint8_t*, int, uint64_t*) {
    return false;
}
void release_background_image(void*, uint64_t, uint64_t) {}
} // namespace bamboo::platform::linux_x11

#endif
