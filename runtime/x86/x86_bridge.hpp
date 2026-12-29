#pragma once

#include <string>

#include "../loader/symbol_resolver.hpp"

namespace machlator::x86 {

// Loads libocerz.so (the x86_64 guest translator, runtime/third_party/aarchx) and
// registers the runtime's Darwin host symbols on its bridge, so a translated
// x86_64 image finds the same shims an arm64 image finds.
//
// Called once, after the launcher's symbol resolver has been filled
// (game_runner.cpp, after register_host_symbols).  Returns false when the
// translator is absent (a build without it) or cannot be loaded; the rest of
// the runtime is unaffected.
bool attach(const loader::SymbolResolver& resolver);

// True when libocerz.so was loaded and its bridge has at least one symbol.
bool attached();

// Runs an x86_64 Mach-O through the loaded translator (ocerz_android_run).  The
// translator's environment is set here, right before the call: OCERZ_IDENTITY=1
// (identity guest memory, so host ObjC objects and the runtime's shims are visible
// to the guest) and OCERZ_TSO_MODE=adaptive; a value the launcher or the user
// already set is kept.  Returns the guest's exit code (0..255) or the negative
// setup error ocerz_android_run reports (-1 memory, -2 VM, -3 load, -4 stack).
// kUnavailable when libocerz.so is not loaded (attach() failed).
constexpr int kUnavailable = -1000;
int run(const std::string& path, int argc, char** argv, char** envp);

// How many symbols were registered on the bridge, and how many the translator
// returned a failure for (0 when it is not loaded).
struct Stats {
    int registered = 0;
    int failed = 0;
    int data = 0;     // of `registered`: plain data addresses (class objects, global blocks)
    int notated = 0;  // of `registered`: functions with a real ABI notation (the rest use the generic one)
    int variadic = 0; // of `registered`: variadic functions bridged by their named notation
};
Stats stats();

}  // namespace machlator::x86
