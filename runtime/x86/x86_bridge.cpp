// The x86_64 translator's way into this runtime.
//
// libocerz.so (runtime/third_party/aarchx) runs an x86_64 Mac image: it
// translates the instructions and, when the image calls an imported Darwin
// function, hands the call to a "bridge entry" — a name, a host address and an
// ABI signature.  Those functions are the same shims this runtime gives an
// arm64 image, so the bridge is filled from the runtime's own symbol table:
// whatever register_host_symbols() put there is what a translated x86_64 game
// can call.
//
// The library is optional: a build without it (or a phone where it will not
// load) leaves the runner exactly as it was.

#include "x86_bridge.hpp"

#include <dlfcn.h>

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "../core/logger.hpp"
#include "../loader/symbol_resolver.hpp"

namespace machlator::x86 {
namespace {

constexpr const char* kTag = "MLR_X86";
constexpr const char* kCerzLib = "libocerz.so";

using RegisterNamedFn = int (*)(const char* name, const void* fn, const char* notation);
using RegisterDataFn = int (*)(const char* name, const void* addr);
using RegisterVariadicFn = int (*)(const char* name, const void* fn, const char* named_notation, int mode);
using RunFn = int (*)(const char* path, int argc, char** argv, char** envp);

std::mutex g_mtx;
void* g_lib = nullptr;
RegisterNamedFn g_register = nullptr;
RegisterDataFn g_register_data = nullptr;
RegisterVariadicFn g_register_variadic = nullptr;
RunFn g_run = nullptr;
bool g_attached = false;
Stats g_stats;

// The signature a bridged symbol is called with.  A Darwin function whose real
// signature is unknown is still called with the x86_64 System V registers:
// every argument register is passed through, and the integer result comes back
// in rax.  That is what libSystem's own variadic functions (printf and friends)
// expect, and it is a superset of what a fixed signature would take.  A symbol
// registered with its own signature keeps it.
//
//   l(LLLLLL)  -> rax = 64-bit; 6 integer arguments from rdi, rsi, rdx, rcx, r8, r9
//
// abi.c's own notation: l = 64-bit signed result, L = 64-bit unsigned argument.
constexpr const char* kGenericSig = "l(LLLLLL)";

// Dynamic resolution: AArchX calls this for a symbol its bridge table has no
// entry for.  SymbolResolver::resolve is the same pipeline the arm64 loader
// uses: tables -> lazy provider (OpenGL entry points) -> unresolved-symbol
// fallback.  The caller registers the answer as a new bridge entry.
loader::SymbolResolver* g_resolver = nullptr;

void* resolve_dynamic(const char* name, const char** notation_out, int* is_data)
{
    loader::SymbolResolver* r = g_resolver;
    if (!r || !name || !*name)
        return nullptr;
    if (is_data)
        *is_data = 0;
    /* Data symbols (an ObjC class object, a constant): the guest reads them out
       of its __got, so they must hold the address itself, not a call stub.
       _OBJC_CLASS_$_NSTableView bound to a stub became a guest class's superclass
       (Hue: ScreenSelectorTableView), and the first class_addMethod on it died on
       the stub address. */
    const std::string n(name);
    const bool data_name = n.rfind("_OBJC_CLASS_$_", 0) == 0 ||
                           n.rfind("_OBJC_METACLASS_$_", 0) == 0 ||
                           n.rfind("__NSConcrete", 0) == 0 ||
                           n.rfind("__dispatch_main_q", 0) == 0 ||
                           n.rfind("__objc_empty_cache", 0) == 0;
    if (data_name) {
        void* d = r->resolve(std::string(), n, false, loader::ImportUse::kAddress);
        if (!d)
            return nullptr;
        if (is_data)
            *is_data = 1;
        return d;
    }
    void* fn = r->resolve(std::string(), n, false, loader::ImportUse::kCall);
    if (!fn)
        return nullptr;
    if (notation_out)
        *notation_out = r->host_symbol_notation(name);
    return fn;
}

}  // namespace

bool attach(const loader::SymbolResolver& resolver)
{
    std::lock_guard lock(g_mtx);
    if (g_attached)
        return true;
    if (!g_lib) {
        g_lib = dlopen(kCerzLib, RTLD_NOW | RTLD_LOCAL);
        if (!g_lib) {
            const char* err = dlerror();
            MLR_LOGI(kTag, "dlopen(%s) failed: %s", kCerzLib, err ? err : "?");
            return false;
        }
        g_register = reinterpret_cast<RegisterNamedFn>(dlsym(g_lib, "ocerz_android_bridge_register_named"));
        g_register_data = reinterpret_cast<RegisterDataFn>(dlsym(g_lib, "ocerz_android_bridge_register_data"));
        g_register_variadic = reinterpret_cast<RegisterVariadicFn>(dlsym(g_lib, "ocerz_android_bridge_register_variadic"));
        g_run = reinterpret_cast<RunFn>(dlsym(g_lib, "ocerz_android_run"));
        if (!g_register || !g_run) {
            MLR_LOGI(kTag, "%s has no %s", kCerzLib, !g_register ? "ocerz_android_bridge_register_named" : "ocerz_android_run");
            dlclose(g_lib);
            g_lib = nullptr;
            g_register = nullptr;
            g_run = nullptr;
            return false;
        }
        MLR_LOGI(kTag, "%s loaded", kCerzLib);
    }

    const auto syms = resolver.host_symbol_notated_snapshot();
    int ok = 0, failed = 0, data = 0, notated = 0, variadic = 0;
    for (const auto& s : syms) {
        const std::string& name = s.name;
        void* const addr = s.addr;
        /* The symbol's own ABI notation when the runtime recorded one (runtime/x86/x86_sig.hpp
           derives it from the C++ function type at its registration); the generic signature
           otherwise. */
        const char* const note = s.notation ? s.notation : kGenericSig;
        if (s.notation)
            notated++;
        /* names in the resolver are written with their Mach-O leading underscore
           (_write, _malloc), which is what a Mach-O import names: register as-is.

           A few of them are not functions: a class object (_OBJC_CLASS_$_X), a
           metaclass, a global block, a constant.  The guest reads those out of its
           __got as data, so the bridge must hold their address directly (a call
           stub would hand the guest the stub's address instead of the object).
           These go in the data table, the rest stay functions. */
        const bool is_data = name.rfind("_OBJC_CLASS_$_", 0) == 0 ||
                             name.rfind("_OBJC_METACLASS_$_", 0) == 0 ||
                             name.rfind("__NSConcrete", 0) == 0 ||
                             name.rfind("__dispatch_main_q", 0) == 0 ||
                             name.rfind("__objc_empty_cache", 0) == 0;
        if (is_data && g_register_data) {
            if (g_register_data(name.c_str(), addr) >= 0) {
                data++;
                ok++;
            } else {
                failed++;
                if (failed <= 64)
                    MLR_LOGI(kTag, "bridge register failed: %s (data)", name.c_str());
            }
            continue;
        }
        if (s.variadic && g_register_variadic && s.notation) {
            if (g_register_variadic(name.c_str(), addr, s.notation, s.variadic) >= 0) {
                variadic++;
                ok++;
            } else {
                failed++;
                if (failed <= 64)
                    MLR_LOGI(kTag, "bridge register failed: %s notation '%s' (variadic)", name.c_str(), s.notation);
            }
            continue;
        }
        if (g_register(name.c_str(), addr, note) >= 0)
            ok++;
        else {
            failed++;
            if (failed <= 64)
                MLR_LOGI(kTag, "bridge register failed: %s notation '%s'", name.c_str(), note);
        }
    }
    g_stats.registered = ok;
    g_stats.failed = failed;
    g_stats.data = data;
    g_stats.notated = notated;
    g_stats.variadic = variadic;
    g_resolver = const_cast<loader::SymbolResolver*>(&resolver);
    using SetResolverFn = void (*)(void* (*)(const char*, const char**, int*));
    if (auto set_resolver = reinterpret_cast<SetResolverFn>(
            dlsym(g_lib, "ocerz_android_bridge_set_resolver")))
        set_resolver(&resolve_dynamic);
    g_attached = true;
    MLR_LOGI(kTag, "bridge: %d of %d symbols registered (%d data, %d notated, %d variadic, %d failed)", ok, ok + failed, data, notated, variadic, failed);
    return true;
}

int run(const std::string& path, int argc, char** argv, char** envp)
{
    RunFn fn = nullptr;
    {
        std::lock_guard lock(g_mtx);
        fn = g_run;
    }
    if (!fn) {
        MLR_LOGE(kTag, "cannot run %s: libocerz.so (the x86_64 translator) is not loaded", path.c_str());
        return kUnavailable;
    }
    // The translator reads both at the start of ocerz_android_run.  A launch script
    // or a user setting (OCERZ_TSO_MODE=relaxed / ordered, OCERZ_IDENTITY=0) wins.
    setenv("OCERZ_IDENTITY", "1", 0);
    setenv("OCERZ_TSO_MODE", "adaptive", 0);
    const char* const identity = std::getenv("OCERZ_IDENTITY");
    const char* const tso = std::getenv("OCERZ_TSO_MODE");
    MLR_LOGI(kTag, "ocerz_android_run(%s): OCERZ_IDENTITY=%s OCERZ_TSO_MODE=%s", path.c_str(),
             identity ? identity : "", tso ? tso : "");
    return fn(path.c_str(), argc, argv, envp);
}

bool attached()
{
    std::lock_guard lock(g_mtx);
    return g_attached;
}

Stats stats()
{
    std::lock_guard lock(g_mtx);
    return g_stats;
}

}  // namespace machlator::x86
