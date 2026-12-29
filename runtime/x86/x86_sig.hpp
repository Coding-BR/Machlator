// The ABI notation of a host function, derived from its C++ function type.
//
// Machlator registers its Darwin shims with register_host_symbol(name, address):
// a name and a void*.  The x86 translator's bridge (runtime/x86/x86_bridge.cpp)
// needs one more thing for each of them: the ABI signature, because x86-64 and
// Apple arm64 disagree about where arguments go (registers, XMM vs V0,
// structures).  Writing the signature by hand for ~700 shims would be wrong
// somewhere without anyone noticing.  The function's own C++ type already says
// it: this trait turns `R(*)(A1, A2, ...)` into the notation string that
// src/abi.c parses.
//
// Classes of the notation (include/ocerz/abi.h):
//   v void   b i8  B u8  h i16  H u16  i i32  u u32  l i64  L u64
//   f float  d double  p pointer  c callback (signature in braces)  {..} struct
//
// What is covered, in order of how common it is in the shim table:
//   scalars (all integer widths, float, double), pointers    -- one character
//   C++ references                                           -- a pointer ('p')
//   function pointers                                        -- c{callee signature}
//   by-value structures                                      -- {members}, from a
//                                                               struct_of<> specialisation
//   variadic functions                                       -- not expressible in the
//                                                               notation (the notation has
//                                                               no "where the fixed
//                                                               arguments stop"): reported
//                                                               as variadic and left to the
//                                                               generic signature
//
// A union is laid out like the largest of its members; struct_of<> may name it
// (machlator lists the ABI-relevant unions there) and otherwise it is '?'.  A
// long double is 'D' (x86_64 keeps it in memory, 16 bytes / 80 bits of value;
// the ABI engine in abi.c reads it from the stack and hands the host a double).
#pragma once

#include <cstdint>
#include <string>
#include <type_traits>

namespace machlator::x86 {

namespace detail {

// One scalar class character for a C++ type, or '?' when it has none.
template <typename T> struct class_of { static constexpr char value = '?'; };
template <> struct class_of<void>   { static constexpr char value = 'v'; };
template <> struct class_of<bool>   { static constexpr char value = 'b'; };
template <> struct class_of<char>   { static constexpr char value = 'b'; };
template <> struct class_of<signed char> { static constexpr char value = 'b'; };
template <> struct class_of<unsigned char> { static constexpr char value = 'B'; };
template <> struct class_of<short>  { static constexpr char value = 'h'; };
template <> struct class_of<unsigned short> { static constexpr char value = 'H'; };
template <> struct class_of<int>    { static constexpr char value = 'i'; };
template <> struct class_of<unsigned int> { static constexpr char value = 'u'; };
template <> struct class_of<long>   { static constexpr char value = 'l'; };
template <> struct class_of<unsigned long> { static constexpr char value = 'L'; };
template <> struct class_of<long long> { static constexpr char value = 'l'; };
template <> struct class_of<unsigned long long> { static constexpr char value = 'L'; };
template <> struct class_of<float>  { static constexpr char value = 'f'; };
template <> struct class_of<double> { static constexpr char value = 'd'; };
template <> struct class_of<long double> { static constexpr char value = 'D'; };
// A pointer is 'p', for every pointed-to type (the notation treats pointers as opaque).
template <typename T> struct class_of<T*> { static constexpr char value = 'p'; };

// A by-value structure: each one is named by a specialisation giving its members'
// classes in braces (nested).  An unlisted struct falls back to the size-based
// integer description in emit (below); if that cannot describe it the whole
// signature falls back to the generic one.
template <typename T> struct struct_of { static constexpr bool known = false; };
// A by-value union: laid out like its largest member; a specialisation may name
// it like struct_of, otherwise the same size-based description is used.
template <typename T> struct union_of { static constexpr bool known = false; };

// ---- emitting one argument's class into a notation tail --------------------

template <typename T> struct emit {
    static bool go(std::string& s)
    {
        using U = std::remove_cv_t<std::remove_reference_t<T>>;
        constexpr char c = class_of<U>::value;
        if constexpr (c != '?') { s.push_back(c); return true; }
        else if constexpr (struct_of<U>::known) { s += struct_of<U>::str(); return true; }
        else if constexpr (union_of<U>::known) { s += union_of<U>::str(); return true; }
        else if constexpr (std::is_class_v<U> || std::is_union_v<U>) {
            // An unlisted structure or union: describe it by size as integer
            // members (l/q 8, i 4, h 2, b 1), the largest first.  Exact for
            // the common records of integers and pointers; a record with
            // floating members needs a struct_of/union_of specialisation to be
            // exact (its eightbytes are SSE).  More than 16 eightbytes -> '?'.
            constexpr std::size_t n = sizeof(U);
            if constexpr (n == 0 || n > 16 * 8) return false;
            else {
                s.push_back('{');
                std::size_t left = n;
                while (left >= 8) { s.push_back('l'); left -= 8; }
                if (left >= 4) { s.push_back('i'); left -= 4; }
                if (left >= 2) { s.push_back('h'); left -= 2; }
                if (left >= 1) { s.push_back('b'); }
                s.push_back('}');
                return true;
            }
        }
        else return false;
    }
};

// A C++ reference is a pointer at the ABI level.
template <typename T> struct emit<T&> {
    static bool go(std::string& s) { s.push_back('p'); return true; }
};
template <typename T> struct emit<T&&> {
    static bool go(std::string& s) { s.push_back('p'); return true; }
};

template <typename... Args> inline bool append_dyn(std::string& s);

// A callback (function pointer) argument: class c carrying the callee's signature.
template <typename R, typename... Args> struct emit<R (*)(Args...)> {
    static bool go(std::string& s)
    {
        std::string inner;
        if (!emit<std::remove_cv_t<R>>::go(inner))
            return false;
        inner.push_back('(');
        if (!append_dyn<Args...>(inner))
            return false;
        inner.push_back(')');
        if (inner.find('c') != std::string::npos)
            return false;   // a callback inside a callback: abi.c refuses it too
        s.push_back('c');
        s.push_back('{');
        s += inner;
        s.push_back('}');
        return true;
    }
};

template <typename... Args>
inline bool append_dyn(std::string& s)
{
    bool ok = true;
    (void)std::initializer_list<int>{((ok = ok && emit<Args>::go(s)), 0)...};
    return ok;
}

// ---- the function types ----------------------------------------------------

template <typename F> struct signature_of { static constexpr bool known = false; };

// A plain C function pointer R(*)(Args...).
template <typename R, typename... Args>
struct signature_of<R (*)(Args...)> {
    static constexpr bool known = true;
    static bool str(std::string& s)
    {
        if (!emit<std::remove_cv_t<R>>::go(s))
            return false;
        s.push_back('(');
        if (!append_dyn<Args...>(s))
            return false;
        s.push_back(')');
        return true;
    }
};

// A function type (what `&fn` has in C++).
template <typename R, typename... Args>
struct signature_of<R(Args...)> {
    static constexpr bool known = true;
    static bool str(std::string& s)
    {
        if (!emit<std::remove_cv_t<R>>::go(s))
            return false;
        s.push_back('(');
        if (!append_dyn<Args...>(s))
            return false;
        s.push_back(')');
        return true;
    }
};

// A variadic function pointer: the notation has no way to say where the fixed
// arguments stop, so it is not describable (is_variadic says so).
template <typename R, typename... Args>
struct signature_of<R (*)(Args..., ...)> {
    static constexpr bool known = false;
};
template <typename R, typename... Args>
struct signature_of<R(Args..., ...)> {
    static constexpr bool known = false;
};

template <typename F> struct is_variadic : std::false_type {};
template <typename R, typename... Args>
struct is_variadic<R (*)(Args..., ...)> : std::true_type {};
template <typename R, typename... Args>
struct is_variadic<R(Args..., ...)> : std::true_type {};

}  // namespace detail

// The notation of `F` (a function pointer type), or nullptr when the type cannot
// be described (a variadic function, an unlisted struct, a long double, ...).
template <typename F>
const char* notation_of()
{
    if constexpr (!detail::signature_of<F>::known)
        return nullptr;
    else {
        static const std::string s = [] {
            std::string t;
            if (!detail::signature_of<F>::str(t))
                t = "?";
            return t;
        }();
        if (s.find('?') != std::string::npos)
            return nullptr;
        return s.c_str();
    }
}

// True when `F` is a variadic function pointer type.
template <typename F>
constexpr bool is_variadic_v = detail::is_variadic<F>::value;

// How a variadic shim's ellipsis is bridged (runtime/x86/x86_bridge.cpp passes
// this to the translator's variadic entry):
//   1  one trailing int          open, openat, fcntl, open_dprotected_np
//   2  printf-style              the last named pointer is a format string
//   3  scanf-style               the same, every variadic argument is a pointer
// A name decides it, because that is what the two call shapes differ by.
inline int variadic_mode_of(const char* name)
{
    if (!name) return 1;
    std::string n(name);
    if (n.find("scanf") != std::string::npos) return 3;
    if (n.find("printf") != std::string::npos || n.find("syslog") != std::string::npos ||
        n.find("asprintf") != std::string::npos || n.find("verbose_abort") != std::string::npos)
        return 2;
    return 1;
}

// The notation of the NAMED part of a variadic function (the part before `...`),
// for the bridge's variadic entry: printf(const char*, ...) -> "i(p)".  nullptr
// for anything that is not a variadic function pointer or cannot be described.
namespace detail {
template <typename R, typename... Args>
struct variadic_named {
    static const char* str()
    {
        static const std::string s = [] {
            std::string t;
            if (!emit<std::remove_cv_t<R>>::go(t))
                return std::string("?");
            t.push_back('(');
            if (!append_dyn<Args...>(t))
                return std::string("?");
            t.push_back(')');
            return t;
        }();
        if (s.find('?') != std::string::npos)
            return nullptr;
        return s.c_str();
    }
};
template <typename F> struct variadic_named_of { static const char* str() { return nullptr; } };
template <typename R, typename... Args>
struct variadic_named_of<R (*)(Args..., ...)> {
    static const char* str() { return variadic_named<R, Args...>::str(); }
};
template <typename R, typename... Args>
struct variadic_named_of<R(Args..., ...)> {
    static const char* str() { return variadic_named<R, Args...>::str(); }
};
}  // namespace detail

template <typename F>
const char* variadic_named_notation_of()
{
    return detail::variadic_named_of<F>::str();
}

}  // namespace machlator::x86
