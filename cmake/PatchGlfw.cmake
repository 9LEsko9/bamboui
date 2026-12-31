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

# Run by FetchContent in the unpacked GLFW 3.4 tree (cmake -P).
#
# 1) wl_window.c: GLFW drops the position that comes with wl_pointer.enter,
#    so until the pointer moves a press is reported at the previous position,
#    (0, 0) at first. After a compositor move or resize the pointer always
#    comes back through enter, and the next press would land in the wrong
#    place.
# 2) x11_window.c: glfwShowWindow() waits up to 100 ms for VisibilityNotify.
#    BamboUI already builds and presents the first frame before showing, so
#    the wait only adds latency; request the map and continue.
# 3) platform.h: BamboUI does not use joysticks/gamepads; allow the build to
#    compile Linux joystick support out (BAMBOO_NO_GLFW_JOYSTICK).

set(_wl_file "src/wl_window.c")
file(READ "${_wl_file}" _wl_source)
string(FIND "${_wl_source}" "// bamboo: enter position" _wl_patched)
if(_wl_patched EQUAL -1)
    set(_wl_before "        _glfwInputCursorEnter(window, GLFW_TRUE);
    }
    else
    {
        if (window->wl.fallback.decorations)
            window->wl.fallback.focus = surface;")
    set(_wl_after "        _glfwInputCursorEnter(window, GLFW_TRUE);
        pointerHandleMotion(userData, pointer, 0, sx, sy); // bamboo: enter position
    }
    else
    {
        if (window->wl.fallback.decorations)
            window->wl.fallback.focus = surface;")
    set(_wl_anchor "static void pointerHandleEnter(")
    set(_wl_declaration "static void pointerHandleMotion(void*, struct wl_pointer*, uint32_t,
                                wl_fixed_t, wl_fixed_t);

")
    foreach(_text IN ITEMS _wl_before _wl_anchor)
        string(FIND "${_wl_source}" "${${_text}}" _found)
        if(_found EQUAL -1)
            message(FATAL_ERROR "PatchGlfw: ${_wl_file} does not match GLFW 3.4")
        endif()
    endforeach()
    string(REPLACE "${_wl_before}" "${_wl_after}" _wl_source "${_wl_source}")
    string(REPLACE "${_wl_anchor}" "${_wl_declaration}${_wl_anchor}" _wl_source "${_wl_source}")
    file(WRITE "${_wl_file}" "${_wl_source}")
endif()

set(_x11_file "src/x11_window.c")
file(READ "${_x11_file}" _x11_source)
string(FIND "${_x11_source}" "// bamboo: non-blocking show" _x11_patched)
if(_x11_patched EQUAL -1)
    set(_x11_before "void _glfwShowWindowX11(_GLFWwindow* window)
{
    if (_glfwWindowVisibleX11(window))
        return;

    XMapWindow(_glfw.x11.display, window->x11.handle);
    waitForVisibilityNotify(window);
}")
    set(_x11_after "void _glfwShowWindowX11(_GLFWwindow* window)
{
    if (_glfwWindowVisibleX11(window))
        return;

    // bamboo: non-blocking show. The caller has already presented its first
    // frame; waiting for VisibilityNotify only adds a compositor round trip.
    XMapWindow(_glfw.x11.display, window->x11.handle);
    XFlush(_glfw.x11.display);
}")
    string(FIND "${_x11_source}" "${_x11_before}" _found)
    if(_found EQUAL -1)
        message(FATAL_ERROR "PatchGlfw: ${_x11_file} does not match GLFW 3.4")
    endif()
    string(REPLACE "${_x11_before}" "${_x11_after}" _x11_source "${_x11_source}")
    file(WRITE "${_x11_file}" "${_x11_source}")
endif()

set(_platform_file "src/platform.h")
file(READ "${_platform_file}" _platform_source)
string(FIND "${_platform_source}" "// bamboo: optional joystick" _platform_patched)
if(_platform_patched EQUAL -1)
    set(_platform_before "#if (defined(_GLFW_X11) || defined(_GLFW_WAYLAND)) && defined(__linux__)
 #define GLFW_BUILD_LINUX_JOYSTICK
#endif")
    set(_platform_after "#if (defined(_GLFW_X11) || defined(_GLFW_WAYLAND)) && defined(__linux__) && !defined(BAMBOO_NO_GLFW_JOYSTICK) // bamboo: optional joystick
 #define GLFW_BUILD_LINUX_JOYSTICK
#endif")
    string(FIND "${_platform_source}" "${_platform_before}" _found)
    if(_found EQUAL -1)
        message(FATAL_ERROR "PatchGlfw: ${_platform_file} does not match GLFW 3.4")
    endif()
    string(REPLACE "${_platform_before}" "${_platform_after}" _platform_source "${_platform_source}")
    file(WRITE "${_platform_file}" "${_platform_source}")
endif()
