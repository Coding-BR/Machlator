#include "gl_video_texture.hpp"

#include <iterator>
#include <mutex>
#include <vector>

#include "../../core/logger.hpp"
#include "gl_api.hpp"
#include "gl_host.hpp"

namespace machlator::gfx::gl {
namespace {

constexpr const char* kTag = "MLR_GL";
constexpr GLenum kBindingRectangle = 0x84F6, kUnpackBuffer = 0x88EC, kUnpackBufferBinding = 0x88EF, kBgra = 0x80E1,
                 kWholeWordsReversed = 0x8367;  // GL_UNSIGNED_INT_8_8_8_8_REV: with BGRA, the bytes B G R A
// What of the game's state says how pixels are read from memory, and what it has to be here.
constexpr struct {
    GLenum name;
    GLint value;
} kUnpack[] = {{0x0CF0 /* SWAP_BYTES */, 0}, {0x0CF1 /* LSB_FIRST */, 0}, {0x0CF2 /* ROW_LENGTH */, 0},
               {0x0CF3 /* SKIP_ROWS */, 0},  {0x0CF4 /* SKIP_PIXELS */, 0}, {0x0CF5 /* ALIGNMENT */, 1}};
constexpr int kRowLength = 2;  // in kUnpack

struct Fn {
    void (*PixelStorei)(GLenum, GLint);
    void (*BindBuffer)(GLenum, GLuint);
    void (*TexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*);
    void (*TexSubImage2D)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*);
    void (*TexParameteri)(GLenum, GLenum, GLint);
    bool ok;
};
const Fn& functions(const Egl* e) {
    static const Fn s_fn = [e] {
        Fn f{};
        const auto load = [&](auto& fn, const char* name) {
            fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(e->GetProcAddress(name));
            return fn != nullptr;
        };
        f.ok = load(f.PixelStorei, "glPixelStorei") & load(f.BindBuffer, "glBindBuffer") & load(f.TexImage2D, "glTexImage2D") &
               load(f.TexSubImage2D, "glTexSubImage2D") & load(f.TexParameteri, "glTexParameteri");
        return f;
    }();
    return s_fn;
}

struct Dropped {
    void* context;
    GLuint name;
};
std::mutex g_mtx;  // leaf
std::vector<Dropped> g_dropped;

}  // namespace

void drop_video_texture(void* context, uint32_t name) {
    if (!name) return;
    std::lock_guard lock(g_mtx);
    g_dropped.push_back({context, name});
}

uint32_t put_video_picture(void* context, uint32_t name, int had_w, int had_h, int w, int h, const uint8_t* bgra, size_t stride) {
    if (!context || !bgra || w <= 0 || h <= 0 || stride < static_cast<size_t>(w) * 4 || stride % 4 != 0) return 0;
    void* const before = current_context();
    if (before != context && !make_context_current(context)) return 0;
    const Egl* const e = egl();
    const Fn& f = functions(e);
    if (f.ok) {
        std::vector<GLuint> gone;
        {
            std::lock_guard lock(g_mtx);
            std::erase_if(g_dropped, [&](const Dropped& d) {
                if (d.context == context) gone.push_back(d.name);
                return d.context == context;
            });
        }
        if (!gone.empty()) e->DeleteTextures(static_cast<GLsizei>(gone.size()), gone.data());

        GLint bound = 0, buffer = 0, had[std::size(kUnpack)] = {};
        e->GetIntegerv(kBindingRectangle, &bound);
        e->GetIntegerv(kUnpackBufferBinding, &buffer);
        for (size_t i = 0; i < std::size(kUnpack); ++i) {
            e->GetIntegerv(kUnpack[i].name, &had[i]);
            f.PixelStorei(kUnpack[i].name, i == kRowLength ? static_cast<GLint>(stride / 4) : kUnpack[i].value);
        }
        if (buffer) f.BindBuffer(kUnpackBuffer, 0);
        const bool fresh = !name || had_w != w || had_h != h;
        if (!name) e->GenTextures(1, &name);
        e->BindTexture(kVideoTextureTarget, name);
        if (fresh) {
            f.TexImage2D(kVideoTextureTarget, 0, GL_RGBA8, w, h, 0, kBgra, kWholeWordsReversed, bgra);
            f.TexParameteri(kVideoTextureTarget, 0x2801 /* MIN_FILTER */, 0x2601 /* LINEAR */);
            f.TexParameteri(kVideoTextureTarget, 0x2800 /* MAG_FILTER */, 0x2601);
            f.TexParameteri(kVideoTextureTarget, 0x2802 /* WRAP_S */, 0x812F /* CLAMP_TO_EDGE */);
            f.TexParameteri(kVideoTextureTarget, 0x2803 /* WRAP_T */, 0x812F);
        } else {
            f.TexSubImage2D(kVideoTextureTarget, 0, 0, 0, w, h, kBgra, kWholeWordsReversed, bgra);
        }
        e->BindTexture(kVideoTextureTarget, static_cast<GLuint>(bound));
        if (buffer) f.BindBuffer(kUnpackBuffer, static_cast<GLuint>(buffer));
        for (size_t i = 0; i < std::size(kUnpack); ++i) f.PixelStorei(kUnpack[i].name, had[i]);
    } else {
        MLR_LOGW(kTag, "A movie's picture: the host GL lacks a function for it");
        name = 0;
    }
    if (before != context) make_context_current(before);
    return name;
}

}  // namespace machlator::gfx::gl
