/*
 * Jet Set Radio Future - hand-written overrides.
 *
 * Every function defined here as sub_XXXXXXXX REPLACES the generated body:
 * regen.sh passes this file to tools.recomp --exclude-manual, so the
 * generator skips those bodies and every caller (direct and dispatch) lands
 * here.
 */
#define RECOMP_GENERATED_CODE   /* same macro environment as the generated bodies */
#include "recomp/gen/recomp_funcs.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* kernel/nv2a_backend.h -- declared here so src/kernel need not be on the
 * include path. */
void nv2a_pb_set_semaphore_target(uint32_t guest_va);

/* XDK 4134 D3D: global holding the D3D device pointer (read at 0x00191446). */
#define JSRF_D3D_DEVICE_PTR  0x0019DCE0u

/* Tell the pushbuffer executor where D3D's GPU-progress semaphore lives, so
 * it writes SEMAPHORE_RELEASE values there as it finishes work. In this XDK
 * the device keeps its write sequence at +0x30 and a pointer to the semaphore
 * at +0x34 (later XDKs: +0x2C / +0x30, see the toolkit's
 * docs/technical/d3d8ltcg-device-context.md). Re-read every call: D3D
 * rewrites the field on device reset. */
static void jsrf_register_gpu_semaphore(void)
{
    static uint32_t s_last;
    uint32_t dev = MEM32(JSRF_D3D_DEVICE_PTR);
    uint32_t sem = dev ? MEM32(dev + 0x34) : 0;
    if (sem && sem != s_last) {
        s_last = sem;
        nv2a_pb_set_semaphore_target(sem);
        fprintf(stderr, "[D3D] GPU semaphore at 0x%08X (device 0x%08X)\n", sem, dev);
    }
}

/* ── GPU waits: sleep instead of spinning a host core ──────────────────
 *
 * D3D's KickOff (sub_001912A0) sets PFB_FLUSH bit 16 and spins until the GPU
 * clears it; D3D_BlockOnTime (sub_00191440) spins on the GPU's progress
 * semaphore. The executor answers both from its own thread, and while it holds
 * a flip for its vblank (FLIP_STALL) the answer takes up to a frame: the
 * attract demo kept the main thread at 100% of a host core, ~70% of it in
 * these two loops. Each loop now reads the executor's progress count before
 * its test and, once a short spin has not seen the answer, sleeps until the
 * count moves (nv2a_gpu_progress_wait; 1 ms cap in case a clear comes from
 * somewhere that does not bump it). RECOMP_GPU_WAIT=spin restores the spin.
 */
#include <immintrin.h>
uint32_t nv2a_gpu_progress(void);
void     nv2a_gpu_progress_wait(uint32_t seen, uint32_t timeout_ms);

#define JSRF_GPU_SPINS  256u   /* pause-spins before sleeping */

static void jsrf_gpu_backoff(unsigned *spins, uint32_t seen)
{
    if (*spins < JSRF_GPU_SPINS) {
        ++*spins;
        _mm_pause();
        return;
    }
    nv2a_gpu_progress_wait(seen, 1);
}

/* D3D KickOff. Copied from the generated body; the only change is the wait
 * at loc_001912E0. */
/**
 * sub_001912A0
 * Original: 0x001912A0 - 0x00191384 (228 bytes, 60 insns)
 * Category: game_render
 * CC: cdecl, 0 params, returns int_or_void
 * Frame: fpo_leaf
 */
void sub_001912A0(void)
{
    uint32_t ebp = 0;
    ebp = g_ebp;  /* frameless: caller's frame */
    int _flags = 0; /* fallback flag var */
    uint32_t _fa = 0, _fb = 0;
    int32_t _fas = 0, _fbs = 0;
    (void)_fa; (void)_fb; (void)_fas; (void)_fbs;
    int _cf = 0; /* carry flag */
    uint32_t _seen = 0; unsigned _spins = 0;
    ebp = g_seh_ebp; /* fpo_leaf: inherit caller's frame */

loc_001912A0: ;
    PUSH32(esp, ecx);
    MEM32(esp) = ecx;
    eax = MEM32(ecx + 8);
    _fa = (uint32_t)(HI8(eax)) & 0xFFu; _fb = (uint32_t)(0x20) & 0xFFu;
    _fas = (int32_t)(int8_t)(_fa); _fbs = (int32_t)(int8_t)(_fb); /* test HI8(eax), 0x20 (8-bit) */
    _cf = 0; /* nothing borrows from zero */
    if (TEST_NZ(_fa, _fb)) goto loc_00191327; /* jne: not equal / not zero */

loc_001912AD: ;
    _fa = (uint32_t)(LO8(eax)) & 0xFFu; _fb = (uint32_t)(4) & 0xFFu;
    _fas = (int32_t)(int8_t)(_fa); _fbs = (int32_t)(int8_t)(_fb); /* test LO8(eax), 4 (8-bit) */
    _cf = 0; /* nothing borrows from zero */
    if (TEST_Z(_fa, _fb)) goto loc_001912B9; /* je: equal / zero */

loc_001912B1: ;
    ecx = MEM32(ecx + 0x35C);
    goto loc_001912BB;

loc_001912B9: ;
    ecx = MEM32(ecx);

loc_001912BB: ;
    eax = MEM32(0x19DCE0);
    eax = MEM32(eax + 0x2268);
    (void)0; /* sfence: cache/ordering hint, nothing to model */
    edx = MEM32(eax + 0x100410);
    _cf = 0; /* logical op clears CF */
    edx = edx | 0x10000;
    _fa = (uint32_t)(edx) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* or result */
    MEM32(eax + 0x100410) = edx;
    goto loc_001912E0;

loc_001912E0: ;
    _seen = nv2a_gpu_progress();
    _fa = (uint32_t)(MEM32(eax + 0x100410)) & 0xFFFFFFFFu; _fb = (uint32_t)(0x10000) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* test MEM32(eax + 0x100410), 0x10000 (32-bit) */
    _cf = 0; /* nothing borrows from zero */
    if (TEST_NZ(_fa, _fb)) { jsrf_gpu_backoff(&_spins, _seen); goto loc_001912E0; } /* jne: not equal / not zero */

loc_001912EC: ;
    eax = MEM32(esp);
    eax = MEM32(eax + 0x2264);
    edx = ecx;
    _cf = 0; /* logical op clears CF */
    edx = edx & 0x3FFFFFF;
    _fa = (uint32_t)(edx) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* and result */
    MEM32(eax + 0x40) = edx;
    edx = MEM32(esp);
    MEM32(edx + 0x2C) = ecx;
    eax = MEM32(0x19DED0);
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fb = (uint32_t)(0) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp eax, 0 (32-bit) */
    _cf = 0; /* nothing borrows from zero */
    if (CMP_EQ(_fa, _fb)) goto loc_00191382; /* je: equal / zero */

loc_00191311: ;
    g_ebp = ebp; /* frame stays current across calls */
    g_seh_ebp = ebp;
    PUSH32(esp, 0x00191316u); RECOMP_ABI_CALL(0x0018E120u, sub_0018E120); /* call 0x0018E120 */

loc_00191316: ;
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fb = (uint32_t)(0) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp eax, 0 (32-bit) */
    _cf = 0; /* nothing borrows from zero */
    if (CMP_NE(_fa, _fb)) goto loc_00191311; /* jne: not equal / not zero */

loc_0019131A: ;
    eax = MEM32(esp);
    _cf = 0; /* logical op clears CF */
    MEM32(eax + 8) = MEM32(eax + 8) | 0x2000;
    _fa = (uint32_t)(MEM32(eax + 8)) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* or result */
    POP32(esp, ecx);
    g_eflags = (g_eflags & ~0x8C5u) | ((0) ? 0x1u : 0u) | ((RECOMP_PARITY8(_fa)) ? 0x4u : 0u) | (((_fa == 0)) ? 0x40u : 0u) | (((_fas < 0)) ? 0x80u : 0u) | (((0 != 0)) ? 0x800u : 0u); /* flags across call boundary */
    g_ebp = ebp; g_seh_ebp = ebp; esp += 4; return; /* ret */

loc_00191327: ;
    eax = 0x19DEC8;
    _fb = (uint32_t)(0x40) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* sub source, before the write */
    _cf = (int)((uint32_t)(eax) < (uint32_t)(0x40));
    eax = eax - 0x40;
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* sub result */
    MEM32(ecx + 0x2264) = eax;
    ecx = MEM32(esp);
    eax = MEM32(ecx);
    ecx = MEM32(ecx + 0x2264);
    _cf = 0; /* logical op clears CF */
    eax = eax & 0x3FFFFFF;
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* and result */
    MEM32(ecx + 0x40) = eax;
    edx = MEM32(esp);
    ecx = MEM32(edx + 0x2264);
    MEM32(ecx + 0x44) = eax;
    eax = MEM32(esp);
    edx = MEM32(eax + 0x30);
    eax = MEM32(eax + 0x34);
    _fb = (uint32_t)(2) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* sub source, before the write */
    _cf = (int)((uint32_t)(edx) < (uint32_t)(2));
    edx = edx - 2;
    _fa = (uint32_t)(edx) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* sub result */
    MEM32(eax) = edx;
    eax = MEM32(esp);
    ecx = MEM32(eax + 0x2ABC);
    MEM32(eax + 0x2458) = ecx;
    eax = MEM32(esp);
    edx = MEM32(eax + 0x40);
    MEM32(eax + 0x2AB8) = edx;

loc_00191382: ;
    POP32(esp, ecx);
    g_ebp = ebp; g_seh_ebp = ebp; esp += 4; return; /* ret */

}


/* D3D_BlockOnTime (fence wait). Copied from the generated body; the
 * additions are the semaphore registration on entry and the GPU wait in the
 * spin at loc_001914F0. */
/**
 * sub_00191440
 * Original: 0x00191440 - 0x00191526 (230 bytes, 83 insns)
 * Category: game_render
 * CC: cdecl, 2 params, returns int_or_void
 * Frame: fpo_leaf
 */
void sub_00191440(void)
{
    uint32_t ebp = 0;
    ebp = g_ebp;  /* frameless: caller's frame */
    int _flags = 0; /* fallback flag var */
    uint32_t _fa = 0, _fb = 0;
    int32_t _fas = 0, _fbs = 0;
    (void)_fa; (void)_fb; (void)_fas; (void)_fbs;
    int _cf = 0; /* carry flag */
    ebp = g_seh_ebp; /* fpo_leaf: inherit caller's frame */
    uint32_t _seen = 0; unsigned _spins = 0;
    jsrf_register_gpu_semaphore();

loc_00191440: ;
    PUSH32(esp, esi);
    esi = MEM32(esp + 8);
    PUSH32(esp, edi);
    edi = MEM32(0x19DCE0);
    eax = MEM32(edi + 0x34);
    ecx = MEM32(eax);
    eax = MEM32(edi + 0x30);
    edx = eax;
    _fb = (uint32_t)(ecx) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* sub source, before the write */
    _cf = (int)((uint32_t)(edx) < (uint32_t)(ecx));
    edx = edx - ecx;
    _fa = (uint32_t)(edx) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* sub result */
    ecx = eax;
    _fb = (uint32_t)(esi) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* sub source, before the write */
    _cf = (int)((uint32_t)(ecx) < (uint32_t)(esi));
    ecx = ecx - esi;
    _fa = (uint32_t)(ecx) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* sub result */
    _fa = (uint32_t)(ecx) & 0xFFFFFFFFu; _fb = (uint32_t)(edx) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp ecx, edx (32-bit) */
    _cf = (int)(_fa < _fb);
    if (CMP_AE(_fa, _fb)) goto loc_001914FC; /* jae: above or equal (unsigned >=) */

loc_00191464: ;
    _fa = (uint32_t)(esi) & 0xFFFFFFFFu; _fb = (uint32_t)(eax) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp esi, eax (32-bit) */
    _cf = (int)(_fa < _fb);
    if (CMP_NE(_fa, _fb)) goto loc_0019146F; /* jne: not equal / not zero */

loc_00191468: ;
    PUSH32(esp, 0);
    g_ebp = ebp; /* frame stays current across calls */
    g_seh_ebp = ebp;
    PUSH32(esp, 0x0019146Fu); RECOMP_ABI_CALL(0x00191390u, sub_00191390); /* call 0x00191390 */

loc_0019146F: ;
    PUSH32(esp, ebx);
    PUSH32(esp, ebp);
    eax = esi;
    g_ebp = ebp; /* frame stays current across calls */
    g_seh_ebp = ebp;
    PUSH32(esp, 0x00191478u); RECOMP_ABI_CALL(0x00191150u, sub_00191150); /* call 0x00191150 */

loc_00191478: ;
    ebx = eax;
    _cf = 0; /* xor clears CF */
    ebp = 0; /* xor self */
    _fa = (uint32_t)(ebp) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* xor result */
    _fa = (uint32_t)(ebx) & 0xFFFFFFFFu; _fb = (uint32_t)(ebp) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp ebx, ebp (32-bit) */
    _cf = (int)(_fa < _fb);
    if (CMP_EQ(_fa, _fb)) goto loc_001914FA; /* je: equal / zero */

loc_00191480: ;
    edx = ebx;
    ecx = edi;
    g_ebp = ebp; /* frame stays current across calls */
    g_seh_ebp = ebp;
    PUSH32(esp, 0x00191489u); RECOMP_ABI_CALL(0x001910E0u, sub_001910E0); /* call 0x001910E0 */

loc_00191489: ;
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fb = (uint32_t)(0x8000) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp eax, 0x8000 (32-bit) */
    _cf = (int)(_fa < _fb);
    if (CMP_B(_fa, _fb)) goto loc_001914E2; /* jb: below (unsigned <) */

loc_00191490: ;
    _fa = (uint32_t)(MEM32(esp + 0x18)) & 0xFFFFFFFFu; _fb = (uint32_t)(ebp) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp MEM32(esp + 0x18), ebp (32-bit) */
    _cf = (int)(_fa < _fb);
    esi = MEM32(ebx + 4);
    MEM32(edi + 0x2444) = ebp;
    if (CMP_NE(_fa, _fb)) goto loc_001914A9; /* jne: not equal / not zero */

loc_0019149F: ;
    MEM32(esi + 8) = 0x40110;
    MEM32(esi + 0xC) = ebp;

loc_001914A9: ;
    ebp = 0x40100;
    MEM32(esi + 0x10) = ebp;
    MEM32(esi + 0x14) = 5;
    g_ebp = ebp; /* frame stays current across calls */
    g_seh_ebp = ebp;
    PUSH32(esp, 0x001914BDu); RECOMP_ABI_CALL(0x00191270u, sub_00191270); /* call 0x00191270 */

loc_001914BD: ;
    edx = ebx;
    ecx = edi;
    g_ebp = ebp; /* frame stays current across calls */
    g_seh_ebp = ebp;
    PUSH32(esp, 0x001914C6u); RECOMP_ABI_CALL(0x001910E0u, sub_001910E0); /* call 0x001910E0 */

loc_001914C6: ;
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fb = (uint32_t)(0x8000) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp eax, 0x8000 (32-bit) */
    _cf = (int)(_fa < _fb);
    if (CMP_AE(_fa, _fb)) goto loc_00191501; /* jae: above or equal (unsigned >=) */

loc_001914CD: ;
    _cf = 0; /* xor clears CF */
    eax = 0; /* xor self */
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* xor result */
    MEM32(esi + 8) = ebp;
    MEM32(esi + 0xC) = eax;
    MEM32(esi + 0x10) = ebp;
    MEM32(esi + 0x14) = eax;
    g_ebp = ebp; /* frame stays current across calls */
    g_seh_ebp = ebp;
    PUSH32(esp, 0x001914E0u); RECOMP_ABI_CALL(0x00191270u, sub_00191270); /* call 0x00191270 */

loc_001914E0: ;
    esi = MEM32(ebx);

loc_001914E2: ;
    edx = MEM32(edi + 0x34);
    edi = MEM32(edi + 0x30);
    eax = edi;
    _fb = (uint32_t)(esi) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* sub source, before the write */
    _cf = (int)((uint32_t)(eax) < (uint32_t)(esi));
    eax = eax - esi;
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* sub result */
    /* nop */

loc_001914F0: ;
    _seen = nv2a_gpu_progress();
    ecx = MEM32(edx);
    esi = edi;
    _fb = (uint32_t)(ecx) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* sub source, before the write */
    _cf = (int)((uint32_t)(esi) < (uint32_t)(ecx));
    esi = esi - ecx;
    _fa = (uint32_t)(esi) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* sub result */
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fb = (uint32_t)(esi) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp eax, esi (32-bit) */
    _cf = (int)(_fa < _fb);
    if (CMP_B(_fa, _fb)) { jsrf_gpu_backoff(&_spins, _seen); goto loc_001914F0; } /* jb: below (unsigned <) */

loc_001914FA: ;
    POP32(esp, ebp);
    POP32(esp, ebx);

loc_001914FC: ;
    POP32(esp, edi);
    POP32(esp, esi);
    g_eflags = (g_eflags & ~0x8C5u) | ((CMP_B(_fa, _fb)) ? 0x1u : 0u) | ((RECOMP_PARITY8((_fa) - (_fb))) ? 0x4u : 0u) | ((CMP_EQ(_fa, _fb)) ? 0x40u : 0u) | (((((uint32_t)((uint32_t)(_fas) - (uint32_t)(_fbs)) >> 31) != 0)) ? 0x80u : 0u) | ((((((uint32_t)(((uint32_t)(_fa) ^ (uint32_t)(_fb)) & ((uint32_t)(_fa) ^ (uint32_t)((_fa) - (_fb))))) >> 31) != 0)) ? 0x800u : 0u); /* flags across call boundary */
    g_ebp = ebp; g_seh_ebp = ebp; esp += 12; return; /* ret 8 */

loc_00191501: ;
    /* GPU far behind: D3D has cleared the event at device+0x2440 and patched
     * software method 5 into the pushbuffer, whose GPU interrupt sets the
     * event on the console. The executor does not deliver that interrupt, so
     * with RECOMP_TITLE_KEVENTS (run.sh) the wait below would never end. Spin
     * on the GPU's progress semaphore instead, as the "near" path at
     * 0x001914E0 does; the executor advances it on its own thread. */
    goto loc_001914E0;
    esi = edi + 0x2440;
    edi = MEM32(0x1C4018);
    /* nop */

loc_00191510: ;
    PUSH32(esp, 0);
    PUSH32(esp, 0);
    PUSH32(esp, 1);
    PUSH32(esp, 6);
    PUSH32(esp, esi);
    { uint32_t _icall_esp = g_esp;
    g_ebp = ebp; g_seh_ebp = ebp; { uint32_t _icall_target = edi; PUSH32(esp, 0x0019151Bu); RECOMP_ICALL_SAFE_AT(_icall_target, _icall_esp, 0x00191519u); } /* indirect call */
    }

loc_0019151B: ;
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fb = (uint32_t)(0) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp eax, 0 (32-bit) */
    _cf = 0; /* nothing borrows from zero */
    if (CMP_NE(_fa, _fb)) goto loc_00191510; /* jne: not equal / not zero */

loc_0019151F: ;
    POP32(esp, ebp);
    POP32(esp, ebx);
    POP32(esp, edi);
    POP32(esp, esi);
    g_eflags = (g_eflags & ~0x8C5u) | ((CMP_B(_fa, _fb)) ? 0x1u : 0u) | ((RECOMP_PARITY8((_fa) - (_fb))) ? 0x4u : 0u) | ((CMP_EQ(_fa, _fb)) ? 0x40u : 0u) | (((((uint32_t)((uint32_t)(_fas) - (uint32_t)(_fbs)) >> 31) != 0)) ? 0x80u : 0u) | ((((((uint32_t)(((uint32_t)(_fa) ^ (uint32_t)(_fb)) & ((uint32_t)(_fa) ^ (uint32_t)((_fa) - (_fb))))) >> 31) != 0)) ? 0x800u : 0u); /* flags across call boundary */
    g_ebp = ebp; g_seh_ebp = ebp; esp += 12; return; /* ret 8 */

}

/* ── CRI ADX lock: make it a real mutex ─────────────────────────────────
 *
 * ADX guards its shared state with a pair of callbacks it registers at init
 * (sub_0013B330): lock = sub_0013B0A0, unlock = sub_0013B0E0, reached through
 * the dispatchers sub_00141B60 / sub_00141B80. The lock keeps ONE global
 * nesting count ([0x25EFA0]); the outermost entry saves the caller's priority
 * and raises it to 15, the outermost exit puts it back.
 *
 * On the Xbox's single core that is mutual exclusion: nothing lower-priority
 * runs while a priority-15 thread is runnable. On a multi-core host two
 * threads enter together and share the count, so the first one out sees a
 * non-zero count and keeps priority 15 for good. sub_001437B0 ("drop every
 * lock level I hold before a blocking call") then loops "while my priority
 * is 15, unlock" forever -- JSRF freezes on "Now Loading" right after
 * Media\Disp\SprNorm1.dat, or ADX's stream state is trampled and the game
 * lands on its own fatal-error screen (JSRF_FATAL.ERR).
 *
 * A host recursive lock taken around the guest lock restores the exclusion
 * the count assumes. Depth is per thread, so an unlock by a thread that does
 * not hold it (sub_001437B0 on a thread that is at 15 for another reason)
 * still runs the guest body but releases nothing. */
#include <windows.h>

static CRITICAL_SECTION s_adx_cs;
static INIT_ONCE        s_adx_once = INIT_ONCE_STATIC_INIT;
static __declspec(thread) int t_adx_depth;

static BOOL CALLBACK jsrf_adx_cs_init(PINIT_ONCE o, PVOID p, PVOID *c)
{
    (void)o; (void)p; (void)c;
    InitializeCriticalSection(&s_adx_cs);
    return TRUE;
}

/* Call the registered guest callback [fn_va](arg), as the generated
 * dispatcher bodies do. */
static void jsrf_adx_call(uint32_t fn_va, uint32_t arg_va, uint32_t ret_va,
                          uint32_t site_va)
{
    uint32_t ebp = g_seh_ebp;
    eax = MEM32(fn_va);
    if (!eax)
        return;
    ecx = MEM32(arg_va);
    {
        uint32_t _icall_esp = g_esp;
        PUSH32(esp, ecx);
        g_ebp = ebp; g_seh_ebp = ebp;
        { uint32_t _icall_target = eax; PUSH32(esp, ret_va);
          RECOMP_ICALL_SAFE_AT(_icall_target, _icall_esp, site_va); }
    }
    POP32(esp, ecx);
    g_ebp = ebp; g_seh_ebp = ebp;
}

/* ADX lock dispatcher (0x00141B60). */
void sub_00141B60(void)
{
    InitOnceExecuteOnce(&s_adx_once, jsrf_adx_cs_init, NULL, NULL);
    EnterCriticalSection(&s_adx_cs);
    t_adx_depth++;
    jsrf_adx_call(0x2615E8u, 0x2615ECu, 0x00141B72u, 0x00141B70u);
    esp += 4;                                   /* ret */
}

/* ADX unlock dispatcher (0x00141B80). */
void sub_00141B80(void)
{
    jsrf_adx_call(0x2615F0u, 0x2615F4u, 0x00141B92u, 0x00141B90u);
    if (t_adx_depth > 0) {
        t_adx_depth--;
        LeaveCriticalSection(&s_adx_cs);
    }
    esp += 4;                                   /* ret */
}

/* ADX's second lock layer, with the same flaw one level up: sub_0013C460
 * takes the lock only when its own global count [0x25EFEC] is 0, and
 * sub_0013C480 drops it only when the count returns to 0. A second host
 * thread sees a non-zero count, skips the lock and runs unguarded; its
 * decrement can then leave the first thread holding the lock for good (the
 * ADX server thread sub_0013B1C0 kept it while the main thread waited on it,
 * frozen on "Now Loading" again). Hold the host lock across the whole
 * count-and-lock step so the count is only touched by its owner. */
void sub_0013C460(void)
{
    uint32_t ebp = g_seh_ebp;
    InitOnceExecuteOnce(&s_adx_once, jsrf_adx_cs_init, NULL, NULL);
    EnterCriticalSection(&s_adx_cs);
    t_adx_depth++;
    if (MEM32(0x25EFECu) == 0) {
        g_ebp = ebp; g_seh_ebp = ebp;
        PUSH32(esp, 0x0013C46Eu); RECOMP_ABI_CALL(0x00141B60u, sub_00141B60);
    }
    MEM32(0x25EFECu) = MEM32(0x25EFECu) + 1;
    g_ebp = ebp; g_seh_ebp = ebp;
    esp += 4;                                   /* ret */
}

void sub_0013C480(void)
{
    uint32_t ebp = g_seh_ebp;
    MEM32(0x25EFECu) = MEM32(0x25EFECu) - 1;
    if (MEM32(0x25EFECu) == 0) {
        g_ebp = ebp; g_seh_ebp = ebp;
        PUSH32(esp, 0x0013C48Du); RECOMP_ABI_CALL(0x00141B80u, sub_00141B80);
    }
    if (t_adx_depth > 0) {
        t_adx_depth--;
        LeaveCriticalSection(&s_adx_cs);
    }
    g_ebp = ebp; g_seh_ebp = ebp;
    esp += 4;                                   /* ret */
}

/* ADX's stream-joint (SJ, its ring buffer between file reads and the
 * decoder) lock is only a global counter: sub_001434D0 increments
 * [0x261784], sub_001434F0 decrements it. On the Xbox nothing else ran
 * meanwhile; on the host the main thread (e.g. the Garage BGM select starting
 * and stopping previews) and the ADX server thread move the same ring buffer
 * at once. sub_0013FBC0 then finds the chunk positions out of step, calls
 * the SJ error callback, ADX's default one (sub_0013F900, "jmp $"), and the
 * server spins forever holding the ADX lock: the game freezes. Take the
 * same host lock as above (one lock, so no lock-order deadlock), keeping
 * the guest counter as it was. */
static __declspec(thread) int t_sj_depth;

void sub_001434D0(void)
{
    InitOnceExecuteOnce(&s_adx_once, jsrf_adx_cs_init, NULL, NULL);
    EnterCriticalSection(&s_adx_cs);
    t_sj_depth++;
    eax = MEM32(0x261784u);
    MEM32(0x261784u) = eax + 1;
    ecx = eax + 1;
    esp += 4;                                   /* ret */
}

void sub_001434F0(void)
{
    eax = MEM32(0x261784u) - 1;
    MEM32(0x261784u) = eax;
    ecx = eax;
    if (t_sj_depth > 0) {
        t_sj_depth--;
        LeaveCriticalSection(&s_adx_cs);
    }
    esp += 4;                                   /* ret */
}

/* ── HQ music pack (jsrf_music.c) ─────────────────────────────────────
 *
 * Two hooks, each the generated body unchanged plus one call:
 *   sub_0013AEB0  ADXT_StartFname(adxt, path): tell jsrf_music which file the
 *                 ADXT now plays (it finds the decoder by the file's bytes).
 *   sub_00143A20  the ADX decode step (dec): after it, hand the decoded
 *                 blocks (dec +0x10 count, +0x18 src, +0x20/+0x24 planar
 *                 int16 L/R) to jsrf_music, which may overwrite the samples.
 * The bodies run exactly as before when [audio] music_pack is empty. */
#include "jsrf_music.h"

/* Generated body of sub_0013AEB0 (0x0013AEB0 - 0x0013AF0F), unchanged. */
static void jsrf_adxt_start_fname_generated(void)
{
    uint32_t ebp = 0;
    ebp = g_ebp;  /* frameless: caller's frame */
    int _flags = 0; /* fallback flag var */
    uint32_t _fa = 0, _fb = 0;
    int32_t _fas = 0, _fbs = 0;
    (void)_fa; (void)_fb; (void)_fas; (void)_fbs;
    int _cf = 0; /* carry flag */
    ebp = g_seh_ebp; /* fpo_leaf: inherit caller's frame */

loc_0013AEB0: ;
    eax = MEM32(0x1DEFD0);
    PUSH32(esp, esi);
    esi = MEM32(esp + 8);
    PUSH32(esp, edi);
    PUSH32(esp, esi);
    g_ebp = ebp; /* frame stays current across calls */
    g_seh_ebp = ebp;
    PUSH32(esp, 0x0013AEC1u); RECOMP_ABI_CALL(0x0013A6B0u, sub_0013A6B0); /* call 0x0013A6B0 */

loc_0013AEC1: ;
    g_ebp = ebp; /* frame stays current across calls */
    g_seh_ebp = ebp;
    { uint32_t _icall_esp = g_esp;
    PUSH32(esp, 0x0013AEC6u); RECOMP_ICALL_SAFE(0x0013C460u, _icall_esp); /* manual call 0x0013C460 */
    }

loc_0013AEC6: ;
    ecx = MEM32(esi + 0x10);
    edi = MEM32(esp + 0x14);
    PUSH32(esp, ecx);
    PUSH32(esp, edi);
    g_ebp = ebp; /* frame stays current across calls */
    g_seh_ebp = ebp;
    PUSH32(esp, 0x0013AED4u); RECOMP_ABI_CALL(0x0013C390u, sub_0013C390); /* call 0x0013C390 */

loc_0013AED4: ;
    _fb = (uint32_t)(0xC) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* add source, before the write */
    _cf = (int)((((uint64_t)(esp) + (uint64_t)(0xC)) >> 32) & 1);
    esp = esp + 0xC;
    _fa = (uint32_t)(esp) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* add result */
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fb = (uint32_t)(0) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp eax, 0 (32-bit) */
    _cf = 0; /* nothing borrows from zero */
    MEM32(esi + 8) = eax;
    if (CMP_NE(_fa, _fb)) goto loc_0013AEF8; /* jne: not equal / not zero */

loc_0013AEDE: ;
    g_ebp = ebp; /* frame stays current across calls */
    g_seh_ebp = ebp;
    { uint32_t _icall_esp = g_esp;
    PUSH32(esp, 0x0013AEE3u); RECOMP_ICALL_SAFE(0x0013C480u, _icall_esp); /* manual call 0x0013C480 */
    }

loc_0013AEE3: ;
    PUSH32(esp, edi);
    PUSH32(esp, 0x1DF004);
    g_ebp = ebp; /* frame stays current across calls */
    g_seh_ebp = ebp;
    PUSH32(esp, 0x0013AEEEu); RECOMP_ABI_CALL(0x0013C8D0u, sub_0013C8D0); /* call 0x0013C8D0 */

loc_0013AEEE: ;
    _fb = (uint32_t)(8) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* add source, before the write */
    _cf = (int)((((uint64_t)(esp) + (uint64_t)(8)) >> 32) & 1);
    esp = esp + 8;
    _fa = (uint32_t)(esp) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* add result */
    POP32(esp, edi);
    POP32(esp, esi);
    g_eflags = (g_eflags & ~0x8C5u) | ((_cf) ? 0x1u : 0u) | ((RECOMP_PARITY8(_fa)) ? 0x4u : 0u) | (((_fa == 0)) ? 0x40u : 0u) | (((_fas < 0)) ? 0x80u : 0u) | ((((((uint32_t)(((uint32_t)~((uint32_t)((_fa - _fb)) ^ (uint32_t)(_fb))) & ((uint32_t)((_fa - _fb)) ^ (uint32_t)(_fa)))) >> 31) != 0)) ? 0x800u : 0u); /* flags across call boundary */
    g_seh_ebp = ebp; RECOMP_ITAIL(0x0013C480u); return; /* manual tail jmp 0x0013C480 */

loc_0013AEF8: ;
    PUSH32(esp, esi);
    g_ebp = ebp; /* frame stays current across calls */
    g_seh_ebp = ebp;
    PUSH32(esp, 0x0013AEFEu); RECOMP_ABI_CALL(0x0013A600u, sub_0013A600); /* call 0x0013A600 */

loc_0013AEFE: ;
    _fb = (uint32_t)(4) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* add source, before the write */
    _cf = (int)((((uint64_t)(esp) + (uint64_t)(4)) >> 32) & 1);
    esp = esp + 4;
    _fa = (uint32_t)(esp) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* add result */
    POP32(esp, edi);
    MEM8(esi + 0x98) = 0;
    POP32(esp, esi);
    g_eflags = (g_eflags & ~0x8C5u) | ((_cf) ? 0x1u : 0u) | ((RECOMP_PARITY8(_fa)) ? 0x4u : 0u) | (((_fa == 0)) ? 0x40u : 0u) | (((_fas < 0)) ? 0x80u : 0u) | ((((((uint32_t)(((uint32_t)~((uint32_t)((_fa - _fb)) ^ (uint32_t)(_fb))) & ((uint32_t)((_fa - _fb)) ^ (uint32_t)(_fa)))) >> 31) != 0)) ? 0x800u : 0u); /* flags across call boundary */
    g_seh_ebp = ebp; RECOMP_ITAIL(0x0013C480u); return; /* manual tail jmp 0x0013C480 */

}

void sub_0013AEB0(void)
{
    uint32_t adxt = MEM32(esp + 4), path = MEM32(esp + 8);
    jsrf_adxt_start_fname_generated();
    if (jsrf_music_on() && adxt && path)
        jsrf_music_start(adxt, (const char *)XBOX_PTR(path));
}

/* Generated body of sub_00143A20 (0x00143A20 - 0x00143AC0), unchanged. */
static void jsrf_adx_decode_generated(void)
{
    uint32_t ebp = 0;
    ebp = g_ebp;  /* frameless: caller's frame */
    int _flags = 0; /* fallback flag var */
    uint32_t _fa = 0, _fb = 0;
    int32_t _fas = 0, _fbs = 0;
    (void)_fa; (void)_fb; (void)_fas; (void)_fbs;
    int _cf = 0; /* carry flag */
    ebp = g_seh_ebp; /* fpo_leaf: inherit caller's frame */

loc_00143A20: ;
    PUSH32(esp, esi);
    esi = MEM32(esp + 8);
    _fa = (uint32_t)(MEM32(esi + 0xC)) & 0xFFFFFFFFu; _fb = (uint32_t)(1) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp MEM32(esi + 0xC), 1 (32-bit) */
    _cf = (int)(_fa < _fb);
    eax = 2;
    if (CMP_NE(_fa, _fb)) goto loc_00143A33; /* jne: not equal / not zero */

loc_00143A30: ;
    MEM32(esi + 0xC) = eax;

loc_00143A33: ;
    _fa = (uint32_t)(MEM32(esi + 0xC)) & 0xFFFFFFFFu; _fb = (uint32_t)(eax) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp MEM32(esi + 0xC), eax (32-bit) */
    _cf = (int)(_fa < _fb);
    if (CMP_NE(_fa, _fb)) goto loc_00143ABE; /* jne: not equal / not zero */

loc_00143A3C: ;
    eax = MEM32(esi + 0x14);
    _cf = 0; /* xor clears CF */
    ecx = 0; /* xor self */
    _fa = (uint32_t)(ecx) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* xor result */
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fb = (uint32_t)(1) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp eax, 1 (32-bit) */
    _cf = (int)(_fa < _fb);
    SET_LO16(ecx, MEM16(esi + 0x30));
    if (CMP_NE(_fa, _fb)) goto loc_00143A76; /* jne: not equal / not zero */

loc_00143A4A: ;
    _cf = 0; /* xor clears CF */
    eax = 0; /* xor self */
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* xor result */
    SET_LO16(eax, MEM16(esi + 0x32));
    edx = esi + 0x28;
    PUSH32(esp, eax);
    eax = MEM32(esi + 0x20);
    PUSH32(esp, ecx);
    ecx = MEM32(esi + 0x1C);
    PUSH32(esp, edx);
    edx = MEM32(esi + 0x18);
    PUSH32(esp, eax);
    PUSH32(esp, ecx);
    PUSH32(esp, edx);
    g_ebp = ebp; /* frame stays current across calls */
    g_seh_ebp = ebp;
    PUSH32(esp, 0x00143A67u); RECOMP_ABI_CALL(0x00144E00u, sub_00144E00); /* call 0x00144E00 */

loc_00143A67: ;
    _fb = (uint32_t)(0x18) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* add source, before the write */
    _cf = (int)((((uint64_t)(esp) + (uint64_t)(0x18)) >> 32) & 1);
    esp = esp + 0x18;
    _fa = (uint32_t)(esp) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* add result */
    MEM32(esi + 0x10) = eax;
    MEM32(esi + 0xC) = 3;
    POP32(esp, esi);
    g_eflags = (g_eflags & ~0x8C5u) | ((_cf) ? 0x1u : 0u) | ((RECOMP_PARITY8(_fa)) ? 0x4u : 0u) | (((_fa == 0)) ? 0x40u : 0u) | (((_fas < 0)) ? 0x80u : 0u) | ((((((uint32_t)(((uint32_t)~((uint32_t)((_fa - _fb)) ^ (uint32_t)(_fb))) & ((uint32_t)((_fa - _fb)) ^ (uint32_t)(_fa)))) >> 31) != 0)) ? 0x800u : 0u); /* flags across call boundary */
    g_ebp = ebp; g_seh_ebp = ebp; esp += 4; return; /* ret */

loc_00143A76: ;
    _cf = 0; /* xor clears CF */
    eax = 0; /* xor self */
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* xor result */
    SET_LO16(eax, MEM16(esi + 0x32));
    edx = esi + 0x2C;
    PUSH32(esp, eax);
    eax = MEM32(esi + 0x24);
    PUSH32(esp, ecx);
    PUSH32(esp, edx);
    edx = MEM32(esi + 0x20);
    PUSH32(esp, eax);
    eax = MEM32(esi + 0x1C);
    ecx = esi + 0x28;
    PUSH32(esp, ecx);
    ecx = MEM32(esi + 0x18);
    PUSH32(esp, edx);
    PUSH32(esp, eax);
    PUSH32(esp, ecx);
    g_ebp = ebp; /* frame stays current across calls */
    g_seh_ebp = ebp;
    PUSH32(esp, 0x00143A9Bu); RECOMP_ABI_CALL(0x00145540u, sub_00145540); /* call 0x00145540 */

loc_00143A9B: ;
    _fb = (uint32_t)(0x20) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* add source, before the write */
    _cf = (int)((((uint64_t)(esp) + (uint64_t)(0x20)) >> 32) & 1);
    esp = esp + 0x20;
    _fa = (uint32_t)(esp) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* add result */
    MEM32(esi + 0x10) = eax;
    _cf = 0; /* logical op clears CF */
    eax = eax & 0x80000001u;
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* and result */
    if ((_fas >= 0)) goto loc_00143AAD; /* jns: not sign (positive) */

loc_00143AA8: ;
    eax--;
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fb = (_fa == 0x7FFFFFFFu); /* dec result/SF/OF; CF unchanged */
    _cf = 0; /* logical op clears CF */
    eax = eax | 0xFFFFFFFEu;
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* or result */
    eax++;
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fb = (_fa == 0x80000000u); /* inc result/SF/OF; CF unchanged */

loc_00143AAD: ;
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fb = (uint32_t)(1) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp eax, 1 (32-bit) */
    _cf = (int)(_fa < _fb);
    if (CMP_NE(_fa, _fb)) goto loc_00143AB7; /* jne: not equal / not zero */

loc_00143AB2: ;
    MEM32(0x261790) = eax;

loc_00143AB7: ;
    MEM32(esi + 0xC) = 3;

loc_00143ABE: ;
    POP32(esp, esi);
    g_eflags = (g_eflags & ~0x8C5u) | ((CMP_B(_fa, _fb)) ? 0x1u : 0u) | ((RECOMP_PARITY8((_fa) - (_fb))) ? 0x4u : 0u) | ((CMP_EQ(_fa, _fb)) ? 0x40u : 0u) | (((((uint32_t)((uint32_t)(_fas) - (uint32_t)(_fbs)) >> 31) != 0)) ? 0x80u : 0u) | ((((((uint32_t)(((uint32_t)(_fa) ^ (uint32_t)(_fb)) & ((uint32_t)(_fa) ^ (uint32_t)((_fa) - (_fb))))) >> 31) != 0)) ? 0x800u : 0u); /* flags across call boundary */
    g_ebp = ebp; g_seh_ebp = ebp; esp += 4; return; /* ret */

}

void sub_00143A20(void)
{
    uint32_t dec = MEM32(esp + 4);
    uint32_t state = MEM32(dec + 0xC);
    jsrf_adx_decode_generated();
    /* State 1/2 = it decoded this call (then 3); the count is in blocks of
     * all channels together. */
    if ((state == 1 || state == 2) && jsrf_music_on()) {
        int32_t blocks = (int32_t)MEM32(dec + 0x10);
        if (blocks > 0)
            jsrf_music_decoded(dec, (const uint8_t *)XBOX_PTR(MEM32(dec + 0x18)), (uint32_t)blocks,
                               (int16_t *)XBOX_PTR(MEM32(dec + 0x20)),
                               (int16_t *)XBOX_PTR(MEM32(dec + 0x24)));
    }
}

/* Hor+ widescreen (RECOMP_VIDEO_WIDESCREEN=1 with RECOMP_VIDEO_HOR_PLUS=1).
 * JSRF fixes its horizontal field of view at 90 degrees (projection m00 = 1,
 * m11 = width / height, built in sub_00153EC0) and culls against that. The
 * D3D11 back end presses every 4:3 draw to 3/4 of its width (nv2a_d3d11.c
 * hor_plus_squeeze), so the picture shows x/w out to +-4/3; here the culling
 * planes open to match, or objects past the old edges would not be drawn.
 *
 * sub_00153A90 sets the camera's culling planes, one (cos-normalised) pair
 * per side, read only by the sphere test sub_00153B70:
 *   0x264E80/84: x <= 0 side: secant, -tan;  0x264E88/8C: x > 0: secant, tan
 * A sphere at (x, z) with radius r is kept while |x| - r * sec < z * tan. */
static int jsrf_hor_plus(void)
{
    static int on = -1;
    if (on < 0) {
        const char *w = getenv("RECOMP_VIDEO_WIDESCREEN"), *h = getenv("RECOMP_VIDEO_HOR_PLUS");
        on = w && w[0] == '1' && h && h[0] == '1';
    }
    return on;
}

/* The back end keeps full-height flat draws to the 4:3 frame under Hor+
 * (nv2a_d3d11.c hor_plus_frame_only): the title's stripe pattern, parked
 * past the 4:3 edges, otherwise shows as dark bars in the side areas. In
 * play the same test could catch a wall squarely in front of the camera, so
 * it is on only until the title is left. 0x230DEC is the "loaded" flag of
 * resource slot 1 (the 16-byte slots at 0x230DD8, sub_00036E60): 1 from boot
 * through the title, released when the title gives way to the menus, and 0
 * through menus, character select and levels (snapshot diff, 99th St
 * scenario, 12-08). If it is wrong somewhere, the clip is off: the old bars,
 * never clipped 3D. */
#define JSRF_TITLE_SLOT_LOADED 0x00230DECu
void nv2a_d3d11_hor_plus_frame(int on);   /* video/nv2a_d3d11.h */

static void jsrf_hor_plus_title_gate(void)
{
    static int s_last = -1;
    int on = MEM32(JSRF_TITLE_SLOT_LOADED) != 0;
    if (on != s_last) {
        s_last = on;
        nv2a_d3d11_hor_plus_frame(on);
        fprintf(stderr, "[HOR+] title frame clip %s\n", on ? "on" : "off");
    }
}

static void jsrf_hor_plus_planes(void)
{
    float t, s;
    if (!jsrf_hor_plus())
        return;
    jsrf_hor_plus_title_gate();
    /* In play: sec 1.25948, tan 0.765577 (= projection m23, the w scale). */
    t = MEMF(0x264E8Cu) * (4.0f / 3.0f);
    s = sqrtf(1.0f + t * t);
    MEMF(0x264E80u) = s;
    MEMF(0x264E84u) = -t;
    MEMF(0x264E88u) = s;
    MEMF(0x264E8Cu) = t;
}

/**
 * sub_00153A90
 * Generated body, plus jsrf_hor_plus_planes before the epilogue.
 * Original: 0x00153A90 - 0x00153B6C (220 bytes, 60 insns)
 * CC: cdecl, 0 params, returns int_or_void
 * Frame: fpo_leaf
 */
void sub_00153A90(void)
{
    uint32_t ebp = 0;
    ebp = g_ebp;  /* frameless: caller's frame */
    uint32_t _fa = 0, _fb = 0;
    int32_t _fas = 0, _fbs = 0;
    (void)_fa; (void)_fb; (void)_fas; (void)_fbs;
    int _cf = 0; /* carry flag */
    #define fp_push(v) do { double _fp_value = (v); \
        g_fp_top = (g_fp_top + 7u) & 7u; \
        g_fp_stack[g_fp_top] = _fp_value; } while (0)
    #define fp_pop() (g_fp_top = (g_fp_top + 1u) & 7u)
    #define fp_top() g_fp_stack[g_fp_top]
    #define fp_st(i) g_fp_stack[(g_fp_top + (i)) & 7u]
    #define fp_st1() fp_st(1)
    ebp = g_seh_ebp; /* fpo_leaf: inherit caller's frame */

loc_00153A90: ;
    PUSH32(esp, ecx);
    PUSH32(esp, esi);
    esi = ecx;
    PUSH32(esp, edi);
    edi = MEM32(esi + 0x48);
    if (((1) & 31u)) _cf = (int)(((uint32_t)((int32_t)(int32_t)(edi)) >> (((((1) & 31u)) - 1) & 31u)) & 1);
    edi = (uint32_t)(((int32_t)(int32_t)(edi)) >> ((1) & 31u));
    _fa = (uint32_t)(edi) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* sar result */
    ecx = edi;
    g_ebp = ebp; /* frame stays current across calls */
    g_seh_ebp = ebp;
    PUSH32(esp, 0x00153AA1u); RECOMP_ABI_CALL(0x0014C640u, sub_0014C640); /* call 0x0014C640 */

loc_00153AA1: ;
    fp_top() = RECOMP_FP_PC(MEMF(0x1C4578) / fp_top()); /* fdivr dword ptr [0x1c4578] */
    ecx = edi;
    MEMF(0x264E80) = (float)fp_top(); fp_pop(); /* fstp */
    fp_push(MEMF(esi + 0x54)); /* fld float */
    fp_top() = -fp_top(); /* fchs */
    MEMF(0x264E84) = (float)fp_top(); fp_pop(); /* fstp */
    g_ebp = ebp; /* frame stays current across calls */
    g_seh_ebp = ebp;
    PUSH32(esp, 0x00153ABFu); RECOMP_ABI_CALL(0x0014C640u, sub_0014C640); /* call 0x0014C640 */

loc_00153ABF: ;
    fp_top() = RECOMP_FP_PC(MEMF(0x1C4578) / fp_top()); /* fdivr dword ptr [0x1c4578] */
    ecx = MEM32(0x264EDC);
    if (((1) & 31u)) _cf = (int)(((uint32_t)(ecx) >> (((((1) & 31u)) - 1) & 31u)) & 1u);
    ecx = (uint32_t)(ecx) >> ((1) & 31u);
    _fa = (uint32_t)(ecx) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* shift result */
    MEM32(esp + 8) = ecx;
    MEMF(0x264E88) = (float)fp_top(); fp_pop(); /* fstp */
    fp_push((double)SMEM32(esp + 8)); /* fild */
    eax = MEM32(esi + 0x54);
    MEM32(0x264E8C) = eax;
    edx = MEM32(esi + 0x50);
    PUSH32(esp, edx);
    fp_top() = RECOMP_FP_PC(fp_top() * MEMF(esi + 0x60)); /* fmul dword ptr [esi + 0x60] */
    MEMF(esp + 0xC) = (float)fp_top(); fp_pop(); /* fstp */
    eax = MEM32(esp + 0xC);
    PUSH32(esp, eax);
    g_ebp = ebp; /* frame stays current across calls */
    g_seh_ebp = ebp;
    PUSH32(esp, 0x00153AF8u); RECOMP_ABI_CALL(0x0014C7D0u, sub_0014C7D0); /* call 0x0014C7D0 */

loc_00153AF8: ;
    edi = eax;
    _fb = (uint32_t)(8) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* add source, before the write */
    _cf = (int)((((uint64_t)(esp) + (uint64_t)(8)) >> 32) & 1);
    esp = esp + 8;
    _fa = (uint32_t)(esp) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* add result */
    ecx = edi;
    g_ebp = ebp; /* frame stays current across calls */
    g_seh_ebp = ebp;
    PUSH32(esp, 0x00153B04u); RECOMP_ABI_CALL(0x0014C640u, sub_0014C640); /* call 0x0014C640 */

loc_00153B04: ;
    fp_top() = RECOMP_FP_PC(MEMF(0x1C4578) / fp_top()); /* fdivr dword ptr [0x1c4578] */
    ecx = MEM32(0x264ED8);
    if (((1) & 31u)) _cf = (int)(((uint32_t)(ecx) >> (((((1) & 31u)) - 1) & 31u)) & 1u);
    ecx = (uint32_t)(ecx) >> ((1) & 31u);
    _fa = (uint32_t)(ecx) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* shift result */
    MEMF(0x264E78) = (float)fp_top(); fp_pop(); /* fstp */
    fp_push(MEMF(esp + 8)); /* fld float */
    fp_top() = RECOMP_FP_PC(fp_top() * MEMF(esi + 0x54)); /* fmul dword ptr [esi + 0x54] */
    MEM32(esp + 8) = ecx;
    ecx = edi;
    fp_top() = RECOMP_FP_PC(fp_top() / (double)SMEM32(esp + 8)); /* fidiv dword ptr [esp + 8] */
    MEMF(0x264E7C) = (float)fp_top(); fp_pop(); /* fstp */
    g_ebp = ebp; /* frame stays current across calls */
    g_seh_ebp = ebp;
    PUSH32(esp, 0x00153B34u); RECOMP_ABI_CALL(0x0014C640u, sub_0014C640); /* call 0x0014C640 */
    _cf = g_eflags & 1u; /* callee carry */

loc_00153B34: ;
    fp_top() = RECOMP_FP_PC(MEMF(0x1C4578) / fp_top()); /* fdivr dword ptr [0x1c4578] */
    POP32(esp, edi);
    MEMF(0x264E90) = (float)fp_top(); fp_pop(); /* fstp */
    fp_push(MEMF(0x264E7C)); /* fld float */
    fp_top() = -fp_top(); /* fchs */
    MEMF(0x264E94) = (float)fp_top(); fp_pop(); /* fstp */
    jsrf_hor_plus_planes();   /* added: Hor+ widescreen */
    edx = MEM32(esi + 0x64);
    eax = MEM32(esi + 0x40);
    MEM32(0x22E6AC) = eax;
    ecx = MEM32(esi + 0x44);
    MEM32(0x264E98) = edx;
    MEM32(0x22E6B0) = ecx;
    POP32(esp, esi);
    POP32(esp, ecx);
    g_ebp = ebp; g_seh_ebp = ebp; esp += 4; return; /* ret */

    #undef fp_push
    #undef fp_pop
    #undef fp_top
    #undef fp_st
    #undef fp_st1
}


/* ── XInputGetState: where the pad movie plays and records ─────────────
 *
 * sub_001C3E14 is XAPI's XInputGetState(hDevice, pState): 0x57 for a bad
 * handle type, 0x48F when nothing is plugged in, else the packet number at
 * pState and the 18-byte XINPUT_GAMEPAD at pState+4. The body below is the
 * generated one unchanged; after a successful read the toolkit's pad movie
 * (RECOMP_PAD_CLOCK=reads) sees what the game got, on the game's own thread,
 * and a replay puts the recorded state there instead. That is what makes a
 * long recording of live play replay to the frame: the default clock applies
 * the movie on the USB thread and lands each change a frame early or late by
 * host timing. Pads are numbered in the order their handles first read. */
int usb_gamepad_title_read(int pad, uint8_t *gp, uint32_t *packet);

static void jsrf_xinput_get_state_body(void)
{
    uint32_t ebp = 0;
    ebp = g_ebp;  /* frameless: caller's frame */
    int _flags = 0; /* fallback flag var */
    uint32_t _fa = 0, _fb = 0;
    int32_t _fas = 0, _fbs = 0;
    (void)_fa; (void)_fb; (void)_fas; (void)_fbs;
    int _cf = 0; /* carry flag */
    ebp = g_seh_ebp; /* fpo_leaf: inherit caller's frame */

loc_001C3E14: ;
    PUSH32(esp, ebx);
    PUSH32(esp, esi);
    _cf = 0; /* xor clears CF */
    ebx = 0; /* xor self */
    _fa = (uint32_t)(ebx) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* xor result */
    { uint32_t _icall_esp = g_esp;
    g_ebp = ebp; g_seh_ebp = ebp; { uint32_t _icall_target = MEM32(0x1C4008); PUSH32(esp, 0x001C3E1Eu); RECOMP_ICALL_SAFE_AT(_icall_target, _icall_esp, 0x001C3E18u); } /* indirect call */
    }

loc_001C3E1E: ;
    edx = MEM32(esp + 0xC);
    _fa = (uint32_t)(MEM8(edx + 0xA3)) & 0xFFu; _fb = (uint32_t)(1) & 0xFFu;
    _fas = (int32_t)(int8_t)(_fa); _fbs = (int32_t)(int8_t)(_fb); /* cmp MEM8(edx + 0xA3), 1 (8-bit) */
    _cf = (int)(_fa < _fb);
    if (CMP_NE(_fa, _fb)) goto loc_001C3E30; /* jne: not equal / not zero */

loc_001C3E2B: ;
    PUSH32(esp, 0x57);
    POP32(esp, esi);
    goto loc_001C3E76;

loc_001C3E30: ;
    ecx = MEM32(edx);
    _fa = (uint32_t)(ecx) & 0xFFFFFFFFu; _fb = (uint32_t)(0) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp ecx, 0 (32-bit) */
    _cf = 0; /* nothing borrows from zero */
    if (CMP_EQ(_fa, _fb)) goto loc_001C3E3C; /* je: equal / zero */

loc_001C3E36: ;
    _fa = (uint32_t)(MEM8(ecx + 4)) & 0xFFu; _fb = (uint32_t)(2) & 0xFFu;
    _fas = (int32_t)(int8_t)(_fa); _fbs = (int32_t)(int8_t)(_fb); /* test MEM8(ecx + 4), 2 (8-bit) */
    _cf = 0; /* nothing borrows from zero */
    if (TEST_Z(_fa, _fb)) goto loc_001C3E41; /* je: equal / zero */

loc_001C3E3C: ;
    ebx = 0x48F;

loc_001C3E41: ;
    ecx = MEM32(edx + 8);
    PUSH32(esp, edi);
    edi = MEM32(esp + 0x14);
    MEM32(edi) = ecx;
    ecx = ZX8(MEM8(edx + 0xA3));
    ecx = ecx + ecx * 2;
    ecx = MEM32(ecx * 8 + 0x1BC92C);
    ecx = ZX8(MEM8(ecx));
    esi = edx + 0x14;
    edx = ecx;
    _fb = (uint32_t)(4) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* add source, before the write */
    _cf = (int)((((uint64_t)(edi) + (uint64_t)(4)) >> 32) & 1);
    edi = edi + 4;
    _fa = (uint32_t)(edi) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* add result */
    if (((2) & 31u)) _cf = (int)(((uint32_t)(ecx) >> (((((2) & 31u)) - 1) & 31u)) & 1u);
    ecx = (uint32_t)(ecx) >> ((2) & 31u);
    _fa = (uint32_t)(ecx) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* shift result */
    { uint64_t _n = (uint64_t)ecx * 4u;
    if (!g_df && esi < 0xFD000000u && edi < 0xFD000000u && (uint64_t)esi + _n <= 0xFD000000u && (uint64_t)edi + _n <= 0xFD000000u) {
      uint8_t *_d = (uint8_t*)XBOX_PTR(edi), *_s = (uint8_t*)XBOX_PTR(esi);
      if ((uint64_t)edi + _n <= esi || (uint64_t)esi + _n <= edi) memcpy(_d, _s, (size_t)_n);
      else { uint32_t _i; for (_i = 0; _i < ecx; _i++) MEM32(edi + _i*4u) = MEM32(esi + _i*4u); }
      esi += ecx * 4u; edi += ecx * 4u; }
    else { uint32_t _i; int32_t _st = RECOMP_DF_STEP(4);
      for (_i = 0; _i < ecx; _i++) MEM32(edi + _i*_st) = MEM32(esi + _i*_st);
      esi += ecx * _st; edi += ecx * _st; }
    ecx = 0; } /* rep movsd */
    ecx = edx;
    _cf = 0; /* logical op clears CF */
    ecx = ecx & 3;
    _fa = (uint32_t)(ecx) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* and result */
    { uint64_t _n = (uint64_t)ecx * 1u;
    if (!g_df && esi < 0xFD000000u && edi < 0xFD000000u && (uint64_t)esi + _n <= 0xFD000000u && (uint64_t)edi + _n <= 0xFD000000u) {
      uint8_t *_d = (uint8_t*)XBOX_PTR(edi), *_s = (uint8_t*)XBOX_PTR(esi);
      if ((uint64_t)edi + _n <= esi || (uint64_t)esi + _n <= edi) memcpy(_d, _s, (size_t)_n);
      else { uint32_t _i; for (_i = 0; _i < ecx; _i++) MEM8(edi + _i*1u) = MEM8(esi + _i*1u); }
      esi += ecx * 1u; edi += ecx * 1u; }
    else { uint32_t _i; int32_t _st = RECOMP_DF_STEP(1);
      for (_i = 0; _i < ecx; _i++) MEM8(edi + _i*_st) = MEM8(esi + _i*_st);
      esi += ecx * _st; edi += ecx * _st; }
    ecx = 0; } /* rep movsb */
    esi = ebx;
    POP32(esp, edi);

loc_001C3E76: ;
    SET_LO8(ecx, LO8(eax));
    { uint32_t _icall_esp = g_esp;
    g_ebp = ebp; g_seh_ebp = ebp; { uint32_t _icall_target = MEM32(0x1C4004); PUSH32(esp, 0x001C3E7Eu); RECOMP_ICALL_SAFE_AT(_icall_target, _icall_esp, 0x001C3E78u); } /* indirect call */
    }
    _cf = g_eflags & 1u; /* callee carry */

loc_001C3E7E: ;
    eax = esi;
    POP32(esp, esi);
    POP32(esp, ebx);
    g_ebp = ebp; g_seh_ebp = ebp; esp += 12; return; /* ret 8 */

}

void sub_001C3E14(void)
{
    static uint32_t handles[4];
    uint32_t h = MEM32(esp + 4), st = MEM32(esp + 8);
    int pad;

    jsrf_xinput_get_state_body();
    if (eax != 0 || !st)
        return;
    for (pad = 0; pad < 4 && handles[pad] && handles[pad] != h; pad++)
        ;
    if (pad == 4)
        return;
    handles[pad] = h;
    usb_gamepad_title_read(pad, (uint8_t *)XBOX_PTR(st + 4),
                           (uint32_t *)XBOX_PTR(st));
}
