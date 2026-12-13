// Stand-in for Bionic's <android/api-level.h> on the Linux host: the NDK headers copied next to it (AAudio, media,
// native_window, log) only need their availability annotations to vanish. The functions behind them are the host's own
// (linux/host/android_*.cpp).
#pragma once

#define __ANDROID_API_FUTURE__ 10000
#ifndef __ANDROID_API__
#define __ANDROID_API__ 35
#endif
#define __INTRODUCED_IN(api_level)
#define __DEPRECATED_IN(api_level, ...)
#define __REMOVED_IN(api_level, ...)
