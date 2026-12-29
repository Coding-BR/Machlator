/*
 * Running guest code on the threads of a process that is not the guest's (see include/ocerz/mlr.h). Takes the place of
 * the original's src/vm.c, which owns its process: signal handlers, signal masks, thread suspension, Wine.
 *
 * Every host thread has one set of guest registers (OcerzCPU) and one guest stack, made the first time it runs guest
 * code. Host code that calls guest code while guest code further out waits for it uses the same ones: the call saves
 * what the outer frame still needs (the registers a function must keep), runs until the guest function returns, and
 * puts it back. Each such call is a Level. Leaving translated code from anywhere (a fault, a long jump) goes to the
 * level's run loop by a jump of our own, which, unlike siglongjmp, costs no system call: the fault handler does not
 * jump at all, it changes where the interrupted thread goes on and returns, so the kernel puts the signal mask and the
 * signal stack back itself.
 */
#define _GNU_SOURCE
#include "ocerz/types.h"
#include "ocerz/abi.h"
#include "ocerz/cpu.h"
#include "ocerz/flags.h"
#include "ocerz/interp.h"
#include "ocerz/jit.h"
#include "ocerz/leaf.h"
#include "ocerz/mem.h"
#include "ocerz/mlr.h"
#include "ocerz/vm.h"

#include "ocerz/android_compat.h"

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

/* ---- what src/jit.c and the interpreter read of the original's debugging aids; all off -------------------------------- */

uint64_t ocerz_exc_trap_rip, ocerz_cxa_throw_rip;
uint64_t ocerz_watch_addr, ocerz_watch_len = 8, ocerz_watch_val, ocerz_watch_shadow;
void ocerz_watch_hit(uint64_t gaddr, int size, uint64_t lo, uint64_t hi) { (void)gaddr; (void)size; (void)lo; (void)hi; }
void (*ocerz_engine_invalidate)(uint64_t addr, uint64_t len);
__thread const char *ocerz_internal_thread;
int ocerz_tier_forked;
void ocerz_vm_tier_forked(OcerzVM *vm) { (void)vm; }
void ocerz_recov_dump(FILE *f) { (void)f; }

/* ---- a jump that keeps to the registers --------------------------------------------------------------------------------- */

typedef struct Jump { uint64_t r[24]; } Jump;

__attribute__((naked, noinline, returns_twice)) static int jump_set(Jump *j)
{
    __asm__("stp x18, x19, [x0]\n"
            "stp x20, x21, [x0, #16]\n"
            "stp x22, x23, [x0, #32]\n"
            "stp x24, x25, [x0, #48]\n"
            "stp x26, x27, [x0, #64]\n"
            "stp x28, x29, [x0, #80]\n"
            "mov x9, sp\n"
            "stp x30, x9, [x0, #96]\n"
            "stp d8, d9, [x0, #112]\n"
            "stp d10, d11, [x0, #128]\n"
            "stp d12, d13, [x0, #144]\n"
            "stp d14, d15, [x0, #160]\n"
            "mov w0, #0\n"
            "ret\n");
}

__attribute__((naked, noinline, noreturn)) static void jump_go(const Jump *j, int answer)
{
    __asm__("ldp x18, x19, [x0]\n"
            "ldp x20, x21, [x0, #16]\n"
            "ldp x22, x23, [x0, #32]\n"
            "ldp x24, x25, [x0, #48]\n"
            "ldp x26, x27, [x0, #64]\n"
            "ldp x28, x29, [x0, #80]\n"
            "ldp x30, x9, [x0, #96]\n"
            "ldp d8, d9, [x0, #112]\n"
            "ldp d10, d11, [x0, #128]\n"
            "ldp d12, d13, [x0, #144]\n"
            "ldp d14, d15, [x0, #160]\n"
            "mov sp, x9\n"
            "mov w0, w1\n"
            "ret\n");
}

/* ---- threads and levels -------------------------------------------------------------------------------------------------- */

enum { BACK_RETRY = 1, BACK_ESCAPE = 2, BACK_JUMPED = 3, BACK_FAULT = 4 };

typedef struct Level {
    struct Level *prev;
    OcerzCPU *cpu;
    uint64_t rsp;      /* where the guest's stack pointer is once the function has returned */
    uint64_t jit_mark;
    Jump jump;
} Level;

typedef struct Thread {
    OcerzCPU cpu;
    struct Thread *prev, *next;
    pthread_t thread;
    uint64_t lo, hi;   /* the guest stack */
    void *map;
    size_t map_len;
} Thread;

static OcerzVM *g_vm;
static __thread OcerzCPU *t_cpu;
static __thread Thread *t_thread;
static __thread Level *t_level;
static __thread int t_escape;
static __thread struct { int sig, code; uint32_t err; uint64_t addr; } t_fault;
static __thread uint64_t t_rips[32];
static __thread unsigned t_nrips;

static Thread *g_threads;
static pthread_mutex_t g_threads_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_key_t g_key;
static pthread_once_t g_key_once = PTHREAD_ONCE_INIT;

OcerzVM *ocerz_vm_process(void) { return g_vm; }
OcerzCPU *ocerz_vm_current_cpu(void) { return t_cpu; }
uint64_t ocerz_current_guest_rip(void) { return t_cpu ? t_cpu->rip : 0; }
uint64_t ocerz_current_guest_rsp(void) { return t_cpu ? t_cpu->gpr[OCERZ_RSP] : 0; }
uint64_t ocerz_current_guest_gpr(int i) { return t_cpu && i >= 0 && i < 16 ? t_cpu->gpr[i] : 0; }
uint64_t ocerz_current_dbg_ind_src(void) { return t_cpu ? t_cpu->dbg_ind_src : 0; }

unsigned ocerz_vm_riphist(uint64_t *out, unsigned max)
{
    unsigned n = t_nrips < 32 ? t_nrips : 32;
    if (n > max)
        n = max;
    for (unsigned i = 0; i < n; i++)
        out[i] = t_rips[(t_nrips - 1 - i) & 31];
    return n;
}

int ocerz_vm_init(OcerzVM *vm)
{
    memset(vm, 0, sizeof *vm);
    vm->cpu.vm = vm;
    ocerz_cpu_reset(&vm->cpu);
    vm->jit_enabled = 1;
    return OCERZ_OK;
}

void ocerz_vm_adopt(OcerzVM *vm)
{
    g_vm = vm;
    vm->jit = ocerz_jit_create(vm);
}

static void thread_end(void *p)
{
    Thread *t = p;
    pthread_mutex_lock(&g_threads_lock);
    if (t->prev)
        t->prev->next = t->next;
    else
        g_threads = t->next;
    if (t->next)
        t->next->prev = t->prev;
    pthread_mutex_unlock(&g_threads_lock);
    t_cpu = NULL;
    t_thread = NULL;
    munmap(t->map, t->map_len);
    free(t);
}

static void make_key(void) { pthread_key_create(&g_key, thread_end); }

OcerzCPU *ocerz_thread_attach(OcerzVM *vm)
{
    if (t_cpu)
        return t_cpu;
    if (!vm)
        return NULL;
    pthread_once(&g_key_once, make_key);

    /* A guest stack as large as the thread's own: whoever made the thread chose its size for the code it runs. The
     * thread's block (%gs) is above it. */
    size_t size = 0;
    pthread_attr_t at;
    if (pthread_getattr_np(pthread_self(), &at) == 0) {
        pthread_attr_getstacksize(&at, &size);
        pthread_attr_destroy(&at);
    }
    const size_t page = 0x4000, block = 0x4000;
    if (size < 1u << 20)
        size = 1u << 20;
    if (size > 64u << 20)
        size = 64u << 20;
    size = (size + page - 1) & ~(page - 1);
    const size_t len = page + size + block;
    char *map = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    Thread *t = NULL;
    if (map == MAP_FAILED || posix_memalign((void **)&t, 64, sizeof *t) != 0) {
        if (map != MAP_FAILED)
            munmap(map, len);
        ocerz_mlr_logf("no memory for a thread's guest stack (%zu bytes)", len);
        return NULL;
    }
    mprotect(map, page, PROT_NONE);
    memset(t, 0, sizeof *t);
    t->thread = pthread_self();
    t->map = map;
    t->map_len = len;
    t->lo = (uint64_t)(uintptr_t)map + page;
    t->hi = t->lo + size;
    OcerzCPU *cpu = &t->cpu;
    cpu->vm = vm;
    ocerz_cpu_reset(cpu);
    static _Atomic int numbers;
    cpu->cpu_number = numbers++;
    cpu->cur_sys_class = -1;
    cpu->host_tid = (uint64_t)gettid();
    cpu->host_pthread = (void *)pthread_self();
    cpu->jit_lock_depth = ocerz_jit_lock_depth_ptr();
    cpu->gs_base = t->hi + 0x100;
    ocerz_st(cpu->gs_base, 8, cpu->gs_base);
    cpu->gpr[OCERZ_RSP] = t->hi - 16;

    pthread_mutex_lock(&g_threads_lock);
    t->next = g_threads;
    if (g_threads)
        g_threads->prev = t;
    g_threads = t;
    pthread_mutex_unlock(&g_threads_lock);
    pthread_setspecific(g_key, t);
    t_thread = t;
    t_cpu = cpu;
    ocerz_jit_thread_appears(vm);
    return cpu;
}

int ocerz_vm_guest_stack(OcerzVM *vm, void *host_pthread, uint64_t *lo, uint64_t *hi)
{
    (void)vm;
    int found = 0;
    pthread_mutex_lock(&g_threads_lock);
    for (Thread *t = g_threads; t && !found; t = t->next) {
        if (pthread_equal(t->thread, (pthread_t)host_pthread)) {
            *lo = t->lo;
            *hi = t->hi;
            found = 1;
        }
    }
    pthread_mutex_unlock(&g_threads_lock);
    return found;
}

/* the return addresses the JIT keeps in the registers' structure (only without the host's stack for them) */
static void ras_clear(OcerzCPU *cpu, int (*stale)(const void *, void *), void *arg)
{
    for (int i = 0; i < OCERZ_RAS_SIZE; i++) {
        void *e = __atomic_load_n(&cpu->ras[i].host_entry, __ATOMIC_RELAXED);
        if (e && (!stale || stale(e, arg)))
            __atomic_store_n(&cpu->ras[i].host_entry, (void *)NULL, __ATOMIC_RELEASE);
    }
    if (!stale)
        __atomic_store_n(&cpu->ras_top, 0, __ATOMIC_RELEASE);
}

void ocerz_vm_purge_jit_ras_if(OcerzVM *vm, int (*stale)(const void *, void *), void *arg)
{
    if (!vm)
        return;
    pthread_mutex_lock(&g_threads_lock);
    for (Thread *t = g_threads; t; t = t->next)
        ras_clear(&t->cpu, stale, arg);
    pthread_mutex_unlock(&g_threads_lock);
}
void ocerz_vm_purge_jit_ras(OcerzVM *vm) { ocerz_vm_purge_jit_ras_if(vm, NULL, NULL); }
void ocerz_vm_purge_jit_refs(OcerzVM *vm)
{
    if (!vm)
        return;
    pthread_mutex_lock(&g_threads_lock);
    for (Thread *t = g_threads; t; t = t->next) {
        ras_clear(&t->cpu, NULL, NULL);
        t->cpu.side_blk = NULL;
    }
    pthread_mutex_unlock(&g_threads_lock);
}

/* out of a helper that translated code called, to the run loop, which goes on as if the block had answered r */
void ocerz_vm_jit_escape(int r)
{
    t_escape = r;
    jump_go(&t_level->jump, BACK_ESCAPE);
}

/* ---- running --------------------------------------------------------------------------------------------------------------- */

/* where a guest function called from here returns to: an address no program has code at */
#define RETURNED 0x7ffffffff000ull

uint64_t ocerz_vm_call_sentinel(void) { return RETURNED; }

static void fatal(OcerzCPU *cpu)
{
    char line[256];
    ocerz_mlr_logf("the translator cannot go on at 0x%llx", (unsigned long long)cpu->rip);
    for (int i = 0; i < 16; i += 4) {
        snprintf(line, sizeof line, "  r%-2d %016llx %016llx %016llx %016llx", i, (unsigned long long)cpu->gpr[i],
                 (unsigned long long)cpu->gpr[i + 1], (unsigned long long)cpu->gpr[i + 2],
                 (unsigned long long)cpu->gpr[i + 3]);
        ocerz_mlr_logf("%s", line);
    }
    uint64_t rips[32];
    const unsigned n = ocerz_vm_riphist(rips, 32);
    for (unsigned i = 0; i < n; i += 4)
        ocerz_mlr_logf("  before: 0x%llx 0x%llx 0x%llx 0x%llx", (unsigned long long)rips[i],
                       (unsigned long long)(i + 1 < n ? rips[i + 1] : 0), (unsigned long long)(i + 2 < n ? rips[i + 2] : 0),
                       (unsigned long long)(i + 3 < n ? rips[i + 3] : 0));
    uint64_t fp = cpu->gpr[OCERZ_RBP];
    for (int i = 0; i < 24 && ocerz_addr_readable(fp) && ocerz_addr_readable(fp + 8); i++) {
        ocerz_mlr_logf("  called from 0x%llx", (unsigned long long)ocerz_ld(fp + 8, 8));
        const uint64_t up = ocerz_ld(fp, 8);
        if (up <= fp)
            break;
        fp = up;
    }
    abort();
}

static void run(OcerzVM *vm, OcerzCPU *cpu, Level *lv)
{
    lv->jit_mark = ocerz_jit_thread_mark();
    const int back = jump_set(&lv->jump);
    int r = OCERZ_STEP_OK;
    if (back) {
        ocerz_jit_thread_restore(lv->jit_mark);
        if (back == BACK_ESCAPE) {
            r = t_escape;
            if (r == OCERZ_EUNSUP)
                r = ocerz_interp_step(vm, cpu);
        } else if (back == BACK_FAULT && !ocerz_signal_deliver(cpu, t_fault.sig, t_fault.addr, t_fault.code, t_fault.err)) {
            ocerz_mlr_logf("signal %d at address 0x%llx, which the program did not take", t_fault.sig,
                           (unsigned long long)t_fault.addr);
            r = OCERZ_STEP_FATAL;
        }
    }
    for (;;) {
        if (__builtin_expect(r == OCERZ_STEP_FATAL, 0))
            fatal(cpu);
        if (cpu->rip == RETURNED)
            return;
        t_rips[t_nrips++ & 31] = cpu->rip;
        if (__builtin_expect(cpu->interp_once, 0)) {
            cpu->interp_once = 0;
            r = ocerz_interp_step(vm, cpu);
            continue;
        }
        r = ocerz_jit_step(vm, cpu);
        if (r == OCERZ_EUNSUP)
            r = ocerz_interp_step(vm, cpu);
    }
}

/* Calls the guest function at func. stack_top: where its stack may begin, below everything the outer frames use. */
int ocerz_vm_call_abi(OcerzVM *vm, uint64_t func, OcerzGuestCall *call, uint64_t stack_top)
{
    OcerzCPU *cpu = t_cpu;
    static const uint8_t kept[] = { OCERZ_RBX, OCERZ_RSP, OCERZ_RBP, OCERZ_R12, OCERZ_R13, OCERZ_R14, OCERZ_R15 };
    static const uint8_t args[] = { OCERZ_RDI, OCERZ_RSI, OCERZ_RDX, OCERZ_RCX, OCERZ_R8, OCERZ_R9 };
    uint64_t save[sizeof kept];
    for (unsigned i = 0; i < sizeof kept; i++)
        save[i] = cpu->gpr[kept[i]];
    const uint64_t rip = cpu->rip, fp = cpu->jit_fp, cur_rip = cpu->cur_rip;

    const int nstack = call->nstack < 0 ? 0 : call->nstack;
    uint64_t sp = ((stack_top & ~15ull) - 8 * (uint64_t)nstack) & ~15ull;
    for (int i = 0; i < nstack; i++)
        ocerz_st(sp + 8 * (uint64_t)i, 8, call->stack[i]);
    Level lv = { .prev = t_level, .cpu = cpu, .rsp = sp };
    sp -= 8;
    ocerz_st(sp, 8, RETURNED);
    for (int i = 0; i < 6; i++)
        cpu->gpr[args[i]] = call->gpr[i];
    for (int i = 0; i < 8; i++) {
        cpu->xmm[i].lo = call->xmm[i];
        cpu->xmm[i].hi = 0;
    }
    cpu->gpr[OCERZ_RAX] = 8;   /* a variadic function reads the number of vector registers used here */
    cpu->gpr[OCERZ_RSP] = sp;
    cpu->rip = func;
    t_level = &lv;
    run(vm, cpu, &lv);
    t_level = lv.prev;
    call->rax = cpu->gpr[OCERZ_RAX];
    call->rdx = cpu->gpr[OCERZ_RDX];
    call->xmm0 = cpu->xmm[0].lo;
    call->xmm1 = cpu->xmm[1].lo;
    for (unsigned i = 0; i < sizeof kept; i++)
        cpu->gpr[kept[i]] = save[i];
    cpu->rip = rip;
    cpu->jit_fp = fp;
    cpu->cur_rip = cur_rip;
    return OCERZ_OK;
}

uint64_t ocerz_vm_call(OcerzVM *vm, uint64_t func, const uint64_t *args, int nargs, uint64_t stack_top)
{
    OcerzGuestCall call;
    memset(&call, 0, sizeof call);
    for (int i = 0; i < nargs && i < 6; i++)
        call.gpr[i] = args[i];
    ocerz_vm_call_abi(vm, func, &call, stack_top);
    return call.rax;
}

/* ---- setjmp and longjmp ------------------------------------------------------------------------------------------------------ */

/* The guest's registers are in cpu and its frames are on its own stack, so a jump inside guest code is a matter of
 * setting them. One that goes over host functions (out of qsort's comparison) leaves those by the jump of the level the
 * target frame belongs to. */
void ocerz_guest_resume(OcerzCPU *cpu, uint64_t rip, uint64_t rsp)
{
    cpu->rip = rip;
    cpu->gpr[OCERZ_RSP] = rsp;
    Level *lv = t_level;
    const Thread *t = t_thread;
    while (lv && lv->prev && rsp > lv->rsp && rsp <= t->hi && lv->rsp >= t->lo && lv->rsp <= t->hi)
        lv = lv->prev;
    if (lv != t_level) {
        t_level = lv;
        jump_go(&lv->jump, BACK_JUMPED);
    }
}

int ocerz_host_setjmp(OcerzCPU *cpu, const OcerzHostFn *hf)
{
    (void)hf;
    uint64_t *jb = (uint64_t *)(uintptr_t)cpu->gpr[OCERZ_RDI];
    const uint64_t rsp = cpu->gpr[OCERZ_RSP];
    jb[0] = cpu->gpr[OCERZ_RBX];
    jb[1] = cpu->gpr[OCERZ_RBP];
    jb[2] = cpu->gpr[OCERZ_R12];
    jb[3] = cpu->gpr[OCERZ_R13];
    jb[4] = cpu->gpr[OCERZ_R14];
    jb[5] = cpu->gpr[OCERZ_R15];
    jb[6] = rsp + 8;
    jb[7] = ocerz_ld(rsp, 8);
    jb[8] = cpu->mxcsr;
    cpu->gpr[OCERZ_RAX] = 0;
    return OCERZ_HOST_RETURN;
}

int ocerz_host_longjmp(OcerzCPU *cpu, const OcerzHostFn *hf)
{
    (void)hf;
    const uint64_t *jb = (const uint64_t *)(uintptr_t)cpu->gpr[OCERZ_RDI];
    const uint32_t v = (uint32_t)cpu->gpr[OCERZ_RSI];
    cpu->gpr[OCERZ_RAX] = v ? v : 1;
    cpu->gpr[OCERZ_RBX] = jb[0];
    cpu->gpr[OCERZ_RBP] = jb[1];
    cpu->gpr[OCERZ_R12] = jb[2];
    cpu->gpr[OCERZ_R13] = jb[3];
    cpu->gpr[OCERZ_R14] = jb[4];
    cpu->gpr[OCERZ_R15] = jb[5];
    ocerz_guest_resume(cpu, jb[7], jb[6]);
    return OCERZ_HOST_GO;
}

/* ---- faults --------------------------------------------------------------------------------------------------------------------- */

__attribute__((noreturn, noinline)) static void decode_gave_up(sigjmp_buf *to) { siglongjmp(*to, 1); }

/* the interrupted thread goes on in fn(a0, a1) instead */
static void go_on_at(mcontext_t *mc, uint64_t fn, uint64_t a0, uint64_t a1, uint64_t sp)
{
    ocerz_uc_xs(mc)[0] = a0;
    ocerz_uc_xs(mc)[1] = a1;
    mc->sp = sp & ~15ull;
    ocerz_uc_set_pc(mc, fn);
}

static void back_to_loop(mcontext_t *mc, int why)
{
    Level *lv = t_level;
    go_on_at(mc, (uint64_t)(uintptr_t)jump_go, (uint64_t)(uintptr_t)&lv->jump, (uint64_t)why, lv->jump.r[13]);
}

/* the guest's registers as they were at the instruction the host's pc belongs to */
static int recover(OcerzVM *vm, const mcontext_t *mc, const void *hpc, OcerzCPU *cpu)
{
    uint64_t xs[29], rip;
    memcpy(xs, ocerz_uc_xs(mc), sizeof xs);
    ocerz_leaf_guest_args(ocerz_uc_pc(mc), ocerz_uc_lr(mc), 0, xs);
    ocerz_jit_fault_recover_regs(vm, hpc, xs, cpu);
    ocerz_jit_fault_recover_xmm(vm, hpc, ocerz_uc_vregs(mc), cpu);
    ocerz_jit_fault_recover_flags(vm, hpc, cpu);
    ocerz_flags_materialize(cpu);
    if (!ocerz_jit_fault_rip(vm, hpc, &rip))
        return 0;
    cpu->rip = rip;
    return 1;
}

int ocerz_vm_fault(int sig, siginfo_t *si, void *ctx)
{
    OcerzVM *vm = g_vm;
    if (!vm || !vm->jit || !ctx || (sig != SIGSEGV && sig != SIGBUS))
        return 0;
    mcontext_t *mc = OCERZ_MC((ucontext_t *)ctx);
    const uint64_t pc = ocerz_uc_pc(mc), addr = (uint64_t)(uintptr_t)si->si_addr, esr = ocerz_uc_esr(mc);
    const uint32_t ec = (uint32_t)(esr >> 26) & 0x3f;
    const int fetch = ec == 0x20 || ec == 0x21 || pc == addr;
    const int write = !fetch && (esr & (1u << 6));
    const int unaligned = sig == SIGBUS && si->si_code == BUS_ADRALN;
    if (ocerz_jit_decode_recover) {
        go_on_at(mc, (uint64_t)(uintptr_t)decode_gave_up, (uint64_t)(uintptr_t)ocerz_jit_decode_recover, 0,
                 ocerz_uc_sp(mc) - 256);
        return 1;
    }

    OcerzCPU *cpu = t_level ? t_cpu : NULL;
    const void *hpc = (const void *)(uintptr_t)ocerz_leaf_site(pc, ocerz_uc_lr(mc));
    if (hpc)
        hpc = ocerz_jit_arm_site(vm, hpc);
    const int in_jit = cpu && hpc && ocerz_jit_pc_in_arena(vm, hpc);

    if (unaligned && in_jit) {
        /* an ordered load or store the processor makes only at aligned addresses */
        if (ocerz_jit_hotpatch_align(vm, (const void *)(uintptr_t)pc))
            return 1;
        if (recover(vm, mc, hpc, cpu) && ocerz_jit_note_align_fault(vm, hpc, cpu->rip)) {
            cpu->interp_once = 1;
            back_to_loop(mc, BACK_RETRY);
            return 1;
        }
        return 0;
    }

    /* the program wrote where code of it has been translated from */
    if (write) {
        static __thread uint64_t again;
        static __thread int times;
        const int armed = ocerz_mem_exec_write_fault(addr);
        if (armed == 1 || (armed == 2 && (again == addr ? ++times : (again = addr, times = 1)) <= 4)) {
            const int back = in_jit && recover(vm, mc, hpc, cpu);
            if (armed == 1) {
                const uint64_t page = (uint64_t)getpagesize();
                times = 0;
                ocerz_jit_invalidate_range(vm, addr & ~(page - 1), page);
            }
            if (back)
                back_to_loop(mc, BACK_RETRY);
            return 1;
        }
    }

    if (in_jit) {
        const uint32_t word = *(const uint32_t *)(uintptr_t)pc;
        if ((word & 0xffff83e0u) == 0xa9bf03e0u && addr - (ocerz_uc_sp(mc) - 16) < 32) {
            /* no room on the host's stack for another return address: from the loop on there is */
            if (!recover(vm, mc, hpc, cpu))
                return 0;
            cpu->interp_once = 1;
            back_to_loop(mc, BACK_RETRY);
            return 1;
        }
        const int pair = ocerz_jit_fault_pair(hpc);
        if (!pair && (!ocerz_guest_handles || !ocerz_guest_handles(SIGSEGV)))
            return 0;
        if (!recover(vm, mc, hpc, cpu))
            return 0;
        if (pair) {   /* one half of two joined accesses: which one is for the interpreter to say */
            cpu->interp_once = 1;
            back_to_loop(mc, BACK_RETRY);
            return 1;
        }
        const int mapped = ocerz_addr_committed(addr) == 1;
        t_fault.sig = sig;
        t_fault.addr = addr;
        t_fault.code = mapped ? 2 : 1;
        t_fault.err = 4u | (mapped ? 1u : 0u) | (write ? 2u : 0u);
        back_to_loop(mc, BACK_FAULT);
        return 1;
    }

    /* host code called one of the program's functions by its address */
    if (fetch && pc == addr && ocerz_guest_code(addr)) {
        const uint64_t to = ocerz_guest_any(addr, ocerz_uc_lr(mc));
        if (to) {
            ocerz_uc_set_pc(mc, to);
            return 1;
        }
    }
    return 0;
}

int ocerz_guest_state(void *ctx, uint64_t *rip, uint64_t gpr[16])
{
    OcerzVM *vm = g_vm;
    OcerzCPU *cpu = t_cpu;
    if (!vm || !vm->jit || !cpu || !t_level || !ctx)
        return 0;
    const mcontext_t *mc = OCERZ_MC((ucontext_t *)ctx);
    const void *hpc = (const void *)(uintptr_t)ocerz_leaf_site(ocerz_uc_pc(mc), ocerz_uc_lr(mc));
    if (hpc)
        hpc = ocerz_jit_arm_site(vm, hpc);
    if (hpc && ocerz_jit_pc_in_arena(vm, hpc) && ocerz_jit_fault_rip(vm, hpc, rip) &&
        ocerz_jit_guest_gprs_at(vm, hpc, ocerz_uc_xs(mc), cpu, gpr))
        return 1;
    /* inside a host function: the registers a function keeps, and the place it returns to */
    memcpy(gpr, cpu->gpr, sizeof cpu->gpr);
    *rip = ocerz_addr_readable(cpu->gpr[OCERZ_RSP]) ? ocerz_ld(cpu->gpr[OCERZ_RSP], 8) : cpu->rip;
    return 1;
}
