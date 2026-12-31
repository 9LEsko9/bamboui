#!/usr/bin/env python3
# Copyright 2026 BamboUI Contributors
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
#
# SPDX-License-Identifier: Apache-2.0

"""Capture an X11 client window by title substring to PNG using xwd."""
import ctypes
import os
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image

DISPLAY = os.environ.get("DISPLAY", ":1").encode()
X11 = ctypes.CDLL("libX11.so.6")
X11.XOpenDisplay.restype = ctypes.c_void_p
X11.XOpenDisplay.argtypes = [ctypes.c_char_p]
X11.XDefaultRootWindow.restype = ctypes.c_ulong
X11.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
X11.XFetchName.restype = ctypes.c_int
X11.XFetchName.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.POINTER(ctypes.c_char_p)]
X11.XFree.argtypes = [ctypes.c_void_p]
X11.XQueryTree.restype = ctypes.c_int
X11.XQueryTree.argtypes = [
    ctypes.c_void_p, ctypes.c_ulong,
    ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_ulong),
    ctypes.POINTER(ctypes.POINTER(ctypes.c_ulong)), ctypes.POINTER(ctypes.c_uint),
]
X11.XGetWindowAttributes.restype = ctypes.c_int
X11.XGetWindowAttributes.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_void_p]


class XWindowAttributes(ctypes.Structure):
    _fields_ = [
        ("x", ctypes.c_int), ("y", ctypes.c_int),
        ("width", ctypes.c_int), ("height", ctypes.c_int),
        ("border_width", ctypes.c_int), ("depth", ctypes.c_int),
        ("visual", ctypes.c_void_p), ("root", ctypes.c_ulong),
        ("class_", ctypes.c_int), ("bit_gravity", ctypes.c_int),
        ("win_gravity", ctypes.c_int), ("backing_store", ctypes.c_int),
        ("backing_planes", ctypes.c_ulong), ("backing_pixel", ctypes.c_ulong),
        ("save_under", ctypes.c_int), ("colormap", ctypes.c_ulong),
        ("map_installed", ctypes.c_int), ("map_state", ctypes.c_int),
        ("all_event_masks", ctypes.c_long), ("your_event_mask", ctypes.c_long),
        ("do_not_propagate_mask", ctypes.c_long), ("override_redirect", ctypes.c_int),
        ("screen", ctypes.c_void_p),
    ]


def find_window(display, title):
    root = X11.XDefaultRootWindow(display)
    stack = [root]
    seen = set()
    best = None
    while stack:
        win = stack.pop()
        if win in seen:
            continue
        seen.add(win)
        name = ctypes.c_char_p()
        if X11.XFetchName(display, win, ctypes.byref(name)) and name.value:
            try:
                text = name.value.decode("utf-8", "replace")
            finally:
                X11.XFree(name)
            if title in text:
                attrs = XWindowAttributes()
                if X11.XGetWindowAttributes(display, win, ctypes.byref(attrs)) and attrs.map_state == 2:
                    if best is None or (attrs.width, attrs.height) == (1080, 760):
                        best = (win, attrs.width, attrs.height)
        root_ret = ctypes.c_ulong()
        parent_ret = ctypes.c_ulong()
        children = ctypes.POINTER(ctypes.c_ulong)()
        nchildren = ctypes.c_uint()
        if X11.XQueryTree(display, win, ctypes.byref(root_ret), ctypes.byref(parent_ret),
                          ctypes.byref(children), ctypes.byref(nchildren)):
            for i in range(nchildren.value):
                stack.append(children[i])
        if children:
            X11.XFree(children)
    return best


def channels_to_rgb(vals, red_mask, green_mask, blue_mask):
    out = []
    for mask in (red_mask, green_mask, blue_mask):
        if not mask:
            out.append(np.zeros(vals.shape, dtype=np.uint8))
            continue
        shift = (mask & -mask).bit_length() - 1
        maxv = mask >> shift
        c = ((vals & mask) >> shift).astype(np.uint32)
        if maxv < 255:
            c = (c * 255) // maxv
        out.append((c & 0xFF).astype(np.uint8))
    return np.stack(out, axis=-1)


def xwd_to_png(xwd_path, png_path):
    data = Path(xwd_path).read_bytes()
    fields = struct.unpack(">25I", data[:100])
    (header_size, _file_version, pixmap_format, depth, width, height, xoffset,
     byte_order, bitmap_unit, bitmap_bit_order, bitmap_pad, bits_per_pixel,
     bytes_per_line, visual_class, red_mask, green_mask, blue_mask, bits_per_rgb,
     colormap_entries, ncolors, window_width, window_height, window_x, window_y,
     window_bdrwidth) = fields
    offset = header_size + ncolors * 12
    pixel_bytes = bits_per_pixel // 8
    assert pixel_bytes in (3, 4), (depth, bits_per_pixel)
    arr = np.frombuffer(data, dtype=np.uint8, count=height * bytes_per_line, offset=offset)
    arr = arr.reshape(height, bytes_per_line)[:, :width * pixel_bytes].reshape(height, width, pixel_bytes)
    dtype = np.dtype("<u4" if byte_order == 0 else ">u4") if pixel_bytes == 4 else None
    if pixel_bytes == 4:
        vals = arr.copy().view(dtype).reshape(height, width).astype(np.uint32)
    else:
        padded = np.zeros((height, width, 4), dtype=np.uint8)
        padded[:, :, :3] = arr
        vals = padded.view(np.dtype("<u4" if byte_order == 0 else ">u4")).reshape(height, width).astype(np.uint32)
    rgb = channels_to_rgb(vals, red_mask, green_mask, blue_mask)
    Image.fromarray(rgb, "RGB").save(png_path)


def capture(title, png_path, xwd_path=None):
    display = X11.XOpenDisplay(DISPLAY)
    if not display:
        raise SystemExit("no display")
    found = find_window(display, title)
    if not found:
        raise SystemExit(f"window not found: {title}")
    win, w, h = found
    xwd_path = xwd_path or (str(png_path) + ".xwd")
    subprocess.run(["xwd", "-silent", "-id", hex(win), "-out", xwd_path], check=True,
                   env=os.environ)
    xwd_to_png(xwd_path, png_path)
    return win, w, h


if __name__ == "__main__":
    title = sys.argv[1]
    out = sys.argv[2]
    print(capture(title, out))
