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

/* D3D_BlockOnTime (fence wait). Copied verbatim from the generated body;
 * the only addition is the semaphore registration on entry. */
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
    ecx = MEM32(edx);
    esi = edi;
    _fb = (uint32_t)(ecx) & 0xFFFFFFFFu; _fbs = (int32_t)(int32_t)(_fb); /* sub source, before the write */
    _cf = (int)((uint32_t)(esi) < (uint32_t)(ecx));
    esi = esi - ecx;
    _fa = (uint32_t)(esi) & 0xFFFFFFFFu; _fas = (int32_t)(int32_t)(_fa); /* sub result */
    _fa = (uint32_t)(eax) & 0xFFFFFFFFu; _fb = (uint32_t)(esi) & 0xFFFFFFFFu;
    _fas = (int32_t)(int32_t)(_fa); _fbs = (int32_t)(int32_t)(_fb); /* cmp eax, esi (32-bit) */
    _cf = (int)(_fa < _fb);
    if (CMP_B(_fa, _fb)) goto loc_001914F0; /* jb: below (unsigned <) */

loc_001914FA: ;
    POP32(esp, ebp);
    POP32(esp, ebx);

loc_001914FC: ;
    POP32(esp, edi);
    POP32(esp, esi);
    g_eflags = (g_eflags & ~0x8C5u) | ((CMP_B(_fa, _fb)) ? 0x1u : 0u) | ((RECOMP_PARITY8((_fa) - (_fb))) ? 0x4u : 0u) | ((CMP_EQ(_fa, _fb)) ? 0x40u : 0u) | (((((uint32_t)((uint32_t)(_fas) - (uint32_t)(_fbs)) >> 31) != 0)) ? 0x80u : 0u) | ((((((uint32_t)(((uint32_t)(_fa) ^ (uint32_t)(_fb)) & ((uint32_t)(_fa) ^ (uint32_t)((_fa) - (_fb))))) >> 31) != 0)) ? 0x800u : 0u); /* flags across call boundary */
    g_ebp = ebp; g_seh_ebp = ebp; esp += 12; return; /* ret 8 */

loc_00191501: ;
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
