"""Machlator patch for Mesa's Zink: take the Vulkan entry points from the driver the runtime loaded.

The runtime sets MLR_ZINK_VK_GIPA / MLR_ZINK_VK_GDPA to the addresses (hex) of that driver's vkGetInstanceProcAddr and
vkGetDeviceProcAddr before eglInitialize; without them Zink loads the system's libvulkan.so as before.
"""
import sys
from pathlib import Path

path = Path(sys.argv[1])
src = path.read_text()
old = """   screen->loader_lib = util_dl_open(VK_LIBNAME);
   if (!screen->loader_lib) {
      if (!screen->driver_name_is_inferred)
         mesa_loge("ZINK: failed to load "VK_LIBNAME);
      goto fail;
   }

   screen->vk_GetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)util_dl_get_proc_address(screen->loader_lib, "vkGetInstanceProcAddr");
   screen->vk_GetDeviceProcAddr = (PFN_vkGetDeviceProcAddr)util_dl_get_proc_address(screen->loader_lib, "vkGetDeviceProcAddr");
"""
new = """   /* Machlator: the Vulkan driver the runtime loaded (MLR_ZINK_VK_GIPA / MLR_ZINK_VK_GDPA, hex addresses). */
   const char *mlr_gipa = getenv("MLR_ZINK_VK_GIPA");
   const char *mlr_gdpa = getenv("MLR_ZINK_VK_GDPA");
   if (mlr_gipa && *mlr_gipa && mlr_gdpa && *mlr_gdpa) {
      screen->loader_lib = NULL;
      screen->vk_GetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)(uintptr_t)strtoull(mlr_gipa, NULL, 16);
      screen->vk_GetDeviceProcAddr = (PFN_vkGetDeviceProcAddr)(uintptr_t)strtoull(mlr_gdpa, NULL, 16);
   } else {
   screen->loader_lib = util_dl_open(VK_LIBNAME);
   if (!screen->loader_lib) {
      if (!screen->driver_name_is_inferred)
         mesa_loge("ZINK: failed to load "VK_LIBNAME);
      goto fail;
   }

   screen->vk_GetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)util_dl_get_proc_address(screen->loader_lib, "vkGetInstanceProcAddr");
   screen->vk_GetDeviceProcAddr = (PFN_vkGetDeviceProcAddr)util_dl_get_proc_address(screen->loader_lib, "vkGetDeviceProcAddr");
   }
"""
if "MLR_ZINK_VK_GIPA" in src:
    print("already patched")
elif src.count(old) != 1:
    sys.exit("pattern not found once")
else:
    if "#include <stdlib.h>" not in src:
        src = src.replace('#include "zink_screen.h"', '#include "zink_screen.h"\n#include <stdlib.h>', 1)
    path.write_text(src.replace(old, new))
    print("patched")
