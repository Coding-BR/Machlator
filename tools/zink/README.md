# Mesa Zink for Android

OpenGL games (CGL / NSOpenGL, `runtime/graphics/gl`) need a desktop OpenGL. Android has none, so the APK can carry
Mesa's Zink: OpenGL over the Vulkan driver the runtime loaded (the player's choice, Turnip included).

- `build_zink.sh <mesa-X.Y.Z.tar.xz> [ndk]` builds it in Linux / WSL and puts the stripped libraries in `work/zink/`;
  `tools/build_apk.py` packs them when they are there. Used: Mesa 26.3.2 (signed by its release manager), NDK r27c.
- `patch_zink.py`: Zink takes `vkGetInstanceProcAddr` / `vkGetDeviceProcAddr` from `MLR_ZINK_VK_GIPA` /
  `MLR_ZINK_VK_GDPA` (hex addresses, set by `gl_entry.cpp` before `eglInitialize`) instead of the system's
  `libvulkan.so`.
- `native_handle.h`: the one AOSP type Mesa's Vulkan headers name on Android (not in the NDK).

The libraries are `libEGL_mesa.so` (not `libEGL.so`, which is the system's) and `libgallium-<version>.so`. Frames go to
the screen as dma-buf images where the driver offers `VK_KHR_external_memory_fd`, `VK_EXT_external_memory_dma_buf` and
`VK_EXT_image_drm_format_modifier` (Turnip). Qualcomm's own driver has no dma-bufs: there they are linear images that
OpenGL draws into through `GL_EXT_memory_object_fd`, or that the CPU copies the frame into (`gl_frames.hpp`, tested by
`tests/test_gl_frames`). The log lines "OpenGL frames" and "frames go to" say which.

What is compiled in is MIT (Mesa, libdrm) and BSL-1.0 (`src/c11/impl/threads_posix.c`); the GPL text in Bison's
generated parsers comes with Bison's exception. Checked for 26.3.2 by the SPDX tags of every compiled source. The
texts go into the APK's licences as `Mesa-*.txt`.
