/*
 * Machlator's own side of the translator (src/mlr_mem.c, src/mlr_host.c).
 *
 * The original runs a whole Mac process: it maps the guest into an arena of its own and reaches the host's libraries
 * through generated stubs. Here the guest is one part of a process that already has everything: Machlator's loader maps
 * the images, binds their imports to the runtime's own arm64 functions and answers dlsym with them, exactly as for an
 * arm64 game. So
 *  - guest addresses are host addresses and there is no arena. What tells guest code from host code is a map of the
 *    pages that hold x86 code (ocerz_guest_code): the loader and the runtime's mmap/mprotect mark them;
 *  - a guest that calls or jumps to an address outside that map calls a host function. The JIT makes a block for such an
 *    address like for any other, whose code moves the arguments by the function's signature and calls it
 *    (emit_host_call in src/jit.c). There are no stubs, and a function's address is the same for both sides;
 *  - host code that calls a guest function goes through one of abi.c's arm64 trampolines, or, when nothing made one for
 *    it, through the fault that running a page of x86 code takes (ocerz_vm_fault).
 */
#ifndef OCERZ_MLR_H
#define OCERZ_MLR_H

#include <signal.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct OcerzVM;
struct OcerzCPU;
struct OcerzHostFn;

/* ---- the map of guest code ------------------------------------------------------------------------------------- */

#define OCERZ_PG_EXEC 1u   /* x86 code lives here: the host never runs it itself */
#define OCERZ_PG_WRITE 2u  /* the guest may write it (its own JIT) */
#define OCERZ_PG_ARMED 4u  /* write-protected since code of it was translated */

/* prot: PROT_READ/WRITE/EXEC as the guest asked for them; without PROT_EXEC the pages leave the map */
void ocerz_mem_set_guest(uint64_t lo, uint64_t hi, int prot);

extern uint8_t *ocerz_pg_top[1u << 17];   /* by address >> 30: a byte for each 4 KB page, or NULL */

static inline unsigned ocerz_page_flags(uint64_t a)
{
    if (a >> 47)
        return 0;
    const uint8_t *leaf = __atomic_load_n(&ocerz_pg_top[a >> 30], __ATOMIC_ACQUIRE);
    return leaf ? __atomic_load_n(&leaf[(a >> 12) & 0x3ffff], __ATOMIC_RELAXED) : 0;
}

static inline int ocerz_guest_code(uint64_t a) { return (ocerz_page_flags(a) & OCERZ_PG_EXEC) != 0; }

/* whether the address is code the processor itself can run: a function of the runtime or of the system */
int ocerz_host_code(uint64_t a);

/* copies through the kernel, which answers a bad address with an error; the number of bytes copied */
size_t ocerz_safe_read(void *to, uint64_t from, size_t n);

/* ---- host functions the guest may call --------------------------------------------------------------------------- */

/* A function that wants the guest's registers instead of arguments. rsp points at the return address. The answer is one
 * of OCERZ_HOST_*. */
typedef int (*OcerzHostSpecial)(struct OcerzCPU *cpu, const struct OcerzHostFn *fn);

enum {
    OCERZ_HOST_RETURN = 0,  /* return to the caller, as after an ordinary call */
    OCERZ_HOST_GO = 1,      /* go on at cpu->rip with cpu->gpr as they are now */
};

#define OCERZ_HF_KEEPS_ALL 1u  /* no register but rax changes (_tlv_bootstrap) */
#define OCERZ_HF_MSGSEND 2u    /* objc_msgSend: the JIT looks the method up in place */

typedef struct OcerzHostFn {
    const void *fn;            /* the function's address, which is its name for the guest */
    const char *notation;      /* its signature as abi.h writes it; NULL when nobody said */
    const char *name;          /* for the log; may be NULL */
    OcerzHostSpecial special;  /* called instead of fn */
    const void *sig;           /* the notation, parsed (OcerzAbiSig), from the first call on */
    uint32_t flags;
    uint8_t va, va_format;     /* a variadic function: OCERZ_VA_*, and which argument is the format */
    uint64_t calls;            /* counted in ocerz_host_call only */
} OcerzHostFn;

/* Says what is at an address. A second call for one address fills in what the first left out; the notation and the name
 * are kept by pointer. */
OcerzHostFn *ocerz_host_add(const void *fn, const char *notation, const char *name, OcerzHostSpecial special,
                            uint32_t flags);
OcerzHostFn *ocerz_host_find(uint64_t fn);
/* the entry of an address, made for a function nobody described: six integers in, one out */
OcerzHostFn *ocerz_host_get(uint64_t fn);

/* How the arguments a variadic function takes past its named ones are told apart. */
enum {
    OCERZ_VA_WORDS = 0,          /* integers, as many as it may look at (open, fcntl, ioctl) */
    OCERZ_VA_PRINTF = 1,
    OCERZ_VA_SCANF = 2,
    OCERZ_VA_WPRINTF = 3,
    OCERZ_VA_OBJECT_FORMAT = 4,  /* the format is an NSString: ocerz_format_of_object reads it */
    OCERZ_VA_NIL_ENDED = 5,      /* pointers up to the first nil */
};
/* fn(named..., ...), or with is_list fn(named..., va_list). The notation has the named arguments (and the list, as a p);
 * format is the number of the integer argument that holds the format. */
OcerzHostFn *ocerz_host_add_va(const void *fn, const char *notation, const char *name, int va, int format, int is_list);
extern const char *(*ocerz_format_of_object)(uint64_t object, char *buf, size_t n);

/* specials ready for use */
int ocerz_host_setjmp(struct OcerzCPU *cpu, const struct OcerzHostFn *fn);
int ocerz_host_longjmp(struct OcerzCPU *cpu, const struct OcerzHostFn *fn);
int ocerz_host_msgsend(struct OcerzCPU *cpu, const struct OcerzHostFn *fn);

/* the call as the guest's registers in cpu describe it (OCERZ_HOST_*); the return address stays on the stack */
int ocerz_host_call(struct OcerzVM *vm, struct OcerzCPU *cpu, OcerzHostFn *fn);
/* the interpreter's: rip is not guest code; an OCERZ_STEP_* */
int ocerz_host_step(struct OcerzVM *vm, struct OcerzCPU *cpu);
/* a notation, parsed once (const OcerzAbiSig *) */
const struct OcerzAbiSig *ocerz_sig_of(const char *notation);

/* a line for the runtime's log; set once, before anything runs */
extern void (*ocerz_mlr_log)(const char *line);
void ocerz_mlr_logf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* ---- calls in both directions ------------------------------------------------------------------------------------ */

/* The arm64 address host code calls to run guest_fn, whose signature is `notation`; an address that is no guest code
 * comes back as it is, and so does 0. */
const void *ocerz_guest_callable(uint64_t guest_fn, const char *notation);
/* the guest function behind an address ocerz_guest_callable made, or 0 */
uint64_t ocerz_callable_guest(const void *fn);

/* The same for a function nobody knows the signature of: an arm64 address that hands over six integers and eight floating
 * point numbers and answers with both kinds of result. `from` is the caller, for the log. */
uint64_t ocerz_guest_any(uint64_t guest_fn, uint64_t from);

/* Calls guest code with integer arguments on this thread; returns rax. */
uint64_t ocerz_guest_call(uint64_t fn, const uint64_t *args, int n);

struct OcerzCPU *ocerz_this_cpu(void);        /* this thread's guest registers, made on the first call */
struct OcerzCPU *ocerz_this_cpu_or_null(void);

/* The guest goes on at rip with this stack pointer, once a special function has set the other registers and answers
 * OCERZ_HOST_GO; does not return when host functions called in between have to be left. */
void ocerz_guest_resume(struct OcerzCPU *cpu, uint64_t rip, uint64_t rsp);

/* ---- the method cache objc_msgSend's block reads ------------------------------------------------------------------ */

typedef struct OcerzMethodHit {
    uint64_t cls, sel, imp;   /* imp: what the guest jumps to, guest code or a host function */
    uint64_t pad;
} OcerzMethodHit;

#define OCERZ_METHOD_CACHE (1u << 14)
extern const OcerzMethodHit *ocerz_method_cache[OCERZ_METHOD_CACHE];

static inline unsigned ocerz_method_slot(uint64_t cls, uint64_t sel)
{
    uint64_t h = (cls >> 4) ^ (sel >> 3) ^ (sel >> 17);
    return (unsigned)(h ^ (h >> 14)) & (OCERZ_METHOD_CACHE - 1);
}

/* the class of an object and the method of a class, asked of the runtime on a miss */
extern uint64_t (*ocerz_method_lookup)(uint64_t self, uint64_t sel, uint64_t *cls);
void ocerz_method_cache_flush(void);

/* ---- starting ----------------------------------------------------------------------------------------------------- */

/* Makes the VM. Nothing of the process changes: no signal handler, no memory taken but the JIT's. memory_order:
 * OCERZ_TSO_* of vm.h. */
struct OcerzVM *ocerz_mlr_start(int memory_order);
void ocerz_vm_adopt(struct OcerzVM *vm);

/* The program's own handling of a fault: whether it has a handler for the signal, and the call of it with the registers
 * of cpu, which it may change (1 when it ran). */
extern int (*ocerz_guest_handles)(int sig);
extern int (*ocerz_guest_fault)(struct OcerzCPU *cpu, int sig, uint64_t addr, int code, uint32_t err);
int ocerz_signal_deliver(struct OcerzCPU *cpu, int sig, uint64_t fault_addr, int si_code, uint32_t err);

/* A SIGSEGV, SIGBUS, SIGILL or SIGTRAP: 1 when the thread may go on, 0 when it is not the translator's affair. */
int ocerz_vm_fault(int sig, siginfo_t *si, void *ctx);

/* What the guest was doing when the host's registers were these (a crash report): 1 with rip and the registers. */
int ocerz_guest_state(void *ctx, uint64_t *rip, uint64_t gpr[16]);

#ifdef __cplusplus
}
#endif

#endif
