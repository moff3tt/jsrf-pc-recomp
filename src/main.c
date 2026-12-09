/**
 * Jet Set Radio Future - Recompiled Game Entry Point
 *
 * This is the Windows executable that hosts the recompiled game code.
 * It performs the following initialization sequence:
 *
 * 1. Load the original XBE file from disk
 * 2. Initialize the Xbox memory layout (map data sections to original VAs)
 * 3. Initialize the Xbox kernel replacement layer
 * 4. Initialize the kernel bridge (thunk table in Xbox memory)
 * 5. Set up game file paths for I/O redirection
 * 6. Initialize the stack pointer
 * 7. Install VEH crash handler for diagnostics
 * 8. Call the game's original entry point (recompiled)
 *
 * The game's files are read from game/ under the working directory (setup.sh
 * unpacks your disc image there); nothing from the disc is in this repo.
 *
 * XBE Details (from xbe_parser output):
 *   Title:       Jet Set Radio Future (USA), XDK 4134, built 2002-01-28
 *   Title ID:    0x5345000A
 *   Base addr:   0x00010000
 *   Entry point: 0x00148023
 *   Code size:   ~1519 KB (.text)
 *   Sections:    11 (.text, D3D, DSOUND, MMATRIX, XGRPH, XPP, .rdata, .data,
 *                DOLBY, $$XTIMAGE, $$XSIMAGE)
 *   Kernel imports: 120
 */

#include <windows.h>
#include <dbghelp.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>

/* xboxrecomp runtime headers */
#include <xbox/xboxrecomp.h>
#include "video/nv2a_d3d11.h"   /* RECOMP_GPU=d3d11: GPU render back end */
#include "platform/recomp_config.h"   /* jsrf.ini */
#include "jsrf_version.h"   /* generated: tools/version.cmake */

/* ── Global register state (defined in xbox_memory_layout.c) ── */

/* RECOMP_TLS is not optional here. The runtime defines these thread-local, and
 * a plain `extern` referencing a __declspec(thread) variable does not resolve
 * to the calling thread's copy -- it resolves to the image's TLS template. The
 * host side then writes g_esp somewhere the generated code never reads, so the
 * guest starts with every register at zero and faults immediately, having
 * apparently ignored the setup that visibly ran. */
extern RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp;
extern RECOMP_TLS uint32_t g_ebx, g_esi, g_edi;
extern RECOMP_TLS uint32_t g_seh_ebp;
/* x87 and SSE state. Global for the same reason the volatile GPRs are: one
 * guest routine can lift to several C functions, so a value written in one
 * body is read in the next. Defined in xbox_memory_layout.c like the rest of
 * the register file. */
extern RECOMP_TLS double g_fp_stack[8];
extern RECOMP_TLS int g_fp_top;
extern RECOMP_TLS uint16_t g_fp_control_word;
extern RECOMP_TLS uint32_t g_mxcsr;
extern RECOMP_TLS int g_fp_cmp;
extern RECOMP_TLS RecompXmm g_xmm0, g_xmm1, g_xmm2, g_xmm3;
extern RECOMP_TLS RecompXmm g_xmm4, g_xmm5, g_xmm6, g_xmm7;
extern ptrdiff_t g_xbox_mem_offset;
void mcpx_apu_dump_voices(const char *why);   /* apu/apu.h */

/* RECOMP_HANG_DUMP hook. JSRF has frozen in DirectSound's sub_001A3E58,
 * spinning in its inlined wait (sub_001A308E) for bit 15 of a buffer's
 * flags word (+0x12) to clear: sub_001A39EF sets it when it stops the
 * buffer's voices, and the idle-voice interrupt path (sub_001A2E2E) clears
 * it. In that loop the buffer's address is the guest ecx, which the loop
 * reloads from thread-local storage at [rsi + rdx]. Print the buffer and
 * the APU's voice lists, to see which voice never reported idle. */
static void jsrf_hang_buffer(const CONTEXT *c);

static void jsrf_hang_hook(const char *top, const void *context)
{
    const CONTEXT *c = (const CONTEXT *)context;

    if (!top) {
        mcpx_apu_dump_voices("hang");
        return;
    }
    if (strcmp(top, "sub_001A3E58") != 0 || !c)
        return;
    __try {
        jsrf_hang_buffer(c);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        fprintf(stderr, "[HANG] DirectSound buffer: unreadable\n");
    }
}

/* Guest RAM the dump may read: the 64 MB of RAM, at its low addresses or
 * through the contiguous window at 0x80000000 (DirectSound allocates its
 * buffers there). */
static int jsrf_guest_ok(uint32_t va)
{
    return (va >= 0x10000 && va < 0x04000000) || (va >= 0x80000000u && va < 0x84000000u);
}

static const uint32_t *jsrf_guest(uint32_t va)
{
    return (const uint32_t *)((uintptr_t)va + g_xbox_mem_offset);
}

/* The hardware voices a DirectSound voice object owns, as sub_001A2E2E reads
 * them: the count in the byte at +0x64, the list in the byte at +0x65, the
 * handles as 16-bit words from +0xC. Each voice's entry in voice memory
 * ([0x1BA7C8] + v * 0x80; +0x7C holds the next-voice link) follows. */
static void jsrf_hang_voices(const char *tag, uint32_t obj)
{
    const uint8_t *b = (const uint8_t *)jsrf_guest(obj);
    uint32_t vm = *jsrf_guest(0x1BA7C8), n = b[0x64], i, k;

    fprintf(stderr, "[HANG]   %s: %u voice(s), list %u\n", tag, n, b[0x65]);
    if (n > 8 || !jsrf_guest_ok(vm))
        return;
    for (i = 0; i < n; i++) {
        uint16_t v = *(const uint16_t *)(b + 0xC + i * 2);
        const uint32_t *e = jsrf_guest(vm + (uint32_t)v * 0x80);
        if (v >= 256)
            continue;
        fprintf(stderr, "[HANG]     voice %04X (link %04X):\n", v, e[0x7C / 4] & 0xFFFF);
        for (k = 0; k < 0x80 / 4; k += 8)
            fprintf(stderr, "[HANG]       +%02X: %08X %08X %08X %08X %08X %08X %08X %08X\n",
                    k * 4, e[k], e[k + 1], e[k + 2], e[k + 3], e[k + 4], e[k + 5], e[k + 6],
                    e[k + 7]);
    }
}

static void jsrf_hang_buffer(const CONTEXT *c)
{
    uint32_t obj, i, p;

    obj = *(const uint32_t *)(uintptr_t)(c->Rsi + c->Rdx);
    fprintf(stderr, "[HANG] DirectSound buffer 0x%08X (rdx=%llX):\n", obj,
            (unsigned long long)c->Rdx);
    if (!jsrf_guest_ok(obj))
        return;
    for (i = 0; i < 0x90; i += 16) {
        const uint32_t *w = jsrf_guest(obj + i);
        fprintf(stderr, "[HANG]   +%02X: %08X %08X %08X %08X\n", i, w[0], w[1], w[2], w[3]);
    }
    jsrf_hang_voices("as a voice object", obj);
    p = *jsrf_guest(obj + 0x68);
    if (jsrf_guest_ok(p)) {
        for (i = 0; i < 0x70; i += 16) {
            const uint32_t *w = jsrf_guest(p + i);
            fprintf(stderr, "[HANG]   [+68]+%02X: %08X %08X %08X %08X\n", i,
                    w[0], w[1], w[2], w[3]);
        }
        jsrf_hang_voices("[+68] as a voice object", p);
    }
}

/* ── XBE Constants─────────────────────────────────────────── */

/* From xbe_parser (py -3 -m tools.xbe_parser game/default.xbe). */
#define JSRF_ENTRY_POINT   0x00148023  /* XBE entry point VA */
#define JSRF_XBE_PATH      "game\\default.xbe"
#define JSRF_GAME_DIR            "game"

/* ── Forward declarations ──────────────────────────────────── */

static BOOL load_xbe(const char *path, void **out_data, size_t *out_size);

/* Recompiled entry point (generated by recomp pipeline) */
extern void xbe_entry_point(void);

/* ── VEH crash handler ─────────────────────────────────────── */

/*
 * Vectored Exception Handler for crash diagnostics.
 *
 * When the recompiled game hits an access violation, this handler prints
 * the faulting address, all Xbox register values, and a native stack trace.
 */
/* Name the guest function a fault happened in, and recover the call chain.
 *
 * Recompiled code faults as ordinary native code, so the exception record
 * carries a host RIP and nothing else -- there is no guest program counter to
 * report, and the host address changes every build. Two things recover the
 * guest view:
 *
 *   - every generated function is a real symbol in the image (sub_005A03C0
 *     and so on), so the linker's PDB already maps host address back to guest
 *     function. dbghelp turns an anonymous RIP into that name.
 *
 *   - every lifted call pushes its guest return address onto the guest stack
 *     before jumping, so the stack still holds the chain. Scanning up from esp
 *     for values inside the code sections recovers it.
 *
 * ponytail: the stack scan is a scan, not a frame walk -- these are FPO frames
 * with no reliable ebp chain, so there is nothing to walk. It over-reports,
 * since addresses from returned-from calls linger below esp, but naming the
 * guest function is the whole question at a fault.
 *
 * Requires linking dbghelp and keeping the .pdb beside the .exe.
 */
static void print_guest_context(void *rip)
{
    /* SYMBOL_INFO is variable-length: the name is written past the struct, so
     * it must be over-allocated with MaxNameLen set to the slack. */
    char buf[sizeof(SYMBOL_INFO) + 256];
    SYMBOL_INFO *sym = (SYMBOL_INFO *)buf;
    DWORD64 disp = 0;

    memset(buf, 0, sizeof(buf));
    sym->SizeOfStruct = sizeof(SYMBOL_INFO);
    sym->MaxNameLen = 255;
    if (SymFromAddr(GetCurrentProcess(), (DWORD64)(uintptr_t)rip, &disp, sym))
        fprintf(stderr, "  in %s+0x%llX\n",
                sym->Name, (unsigned long long)disp);

    if (g_xbox_mem_offset && g_esp) {
        const uint32_t *sp =
            (const uint32_t *)((uintptr_t)g_xbox_mem_offset + g_esp);
        int shown = 0, i;
        fprintf(stderr, "  guest stack (return addresses, innermost first):\n");
        for (i = 0; i < 256 && shown < 24; i++) {
            uint32_t v = sp[i];
            if (v > g_xbox_code_lo && v < g_xbox_code_hi) {
                fprintf(stderr, "    [esp+%-4d] 0x%08X\n", i * 4, v);
                shown++;
            }
        }
        /* When the frame is gone, say so, and fall back on what is left.
         *
         * A fault inside a block copy leaves no return address in range: the
         * copy is a host memmove and its caller's frame is further up than
         * this reaches. Worse, a copy that ran past its buffer overwrites the
         * stack itself, so the list comes out empty exactly when it is most
         * needed -- and an empty list under a promising heading reads like
         * "nothing to see" rather than "the evidence is destroyed". */
        if (!shown)
            fprintf(stderr, "    (no return addresses in range)\n");

        /* Everything below only pays for itself when the scan came back
         * empty. A crash where the chain was recovered already says what
         * happened, and burying that under another twenty lines makes the
         * common report worse to read. */
        if (!shown) {
            uint32_t k;

            /* The indirect-call history, which the stack cannot overwrite.
             * recomp_manual.c prints this too, but only from
             * recomp_icall_fail_log -- a page fault inside a block copy
             * never reaches that path, and this is the same information by
             * the route the fault actually took.
             *
             * Declared here rather than included: main.c does not pull in
             * recomp_types.h, and recomp_manual.c spells it the same way. */
            extern volatile uint32_t g_icall_trace[16];
            extern volatile uint32_t g_icall_trace_idx;

            fprintf(stderr, "  recent ICALL targets:");
            for (k = 0; k < 16; k++)
                fprintf(stderr, " %08X",
                        g_icall_trace[(g_icall_trace_idx + k) & 15]);
            fprintf(stderr, "\n");

            /* The frame unfiltered. The pointers and lengths handed to
             * whatever faulted live here and look nothing like code, so the
             * filter above drops exactly what is wanted. On the crash this
             * was written for, one of these words was the end of the mapped
             * RAM mirror -- which is what identified the fault as a copy
             * running off its buffer rather than a stray pointer. */
            for (i = 0; i < 20; i++)
                fprintf(stderr, "    raw[esp+%-4d] 0x%08X\n", i * 4, sp[i]);
        }
    }
}

/* The emulated APU.
 *
 * Two entry points that had no callers anywhere in the tree. apu_mmio_hook.c
 * documents apu_hook_handle_mmio as "called from VEH in main.c" and no main.c
 * called it; apu_decode_and_handle's first line is `if (!g_apu_state) return
 * false` and nothing assigned g_apu_state. So with RECOMP_AC97_READY set the
 * APU's registers were unmapped to be trapped, and every trap was then
 * declined and surfaced as an access violation on the first register
 * DirectSound touched. The VEH below now reaches apu_hook_handle_mmio
 * through the toolkit's xbox_VehMmioFault.
 *
 * Declared rather than included so this does not depend on src/apu being on
 * the include path. */
typedef struct MCPXAPUState MCPXAPUState;
extern MCPXAPUState *mcpx_apu_init_standalone(uint8_t *ram_ptr);
extern MCPXAPUState *g_apu_state;

static LONG CALLBACK veh_handler(PEXCEPTION_POINTERS ep)
{
    if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
        uintptr_t fault_addr = ep->ExceptionRecord->ExceptionInformation[1];

        /*
         * A fault in the NV2A register range (0xFD000000) is left to the
         * next handler.
         */
        if (fault_addr >= 0xFD000000 && fault_addr < 0xFE000000) {
            return EXCEPTION_CONTINUE_SEARCH;
        }

        /* Trapped hardware registers (APU, USB OHCI) -> their models.
         *
         * The other half of RECOMP_AC97_READY: reporting the codec ready is
         * what lets DirectSoundCreate past its first gate, and from there it
         * drives the APU directly, so the registers have to fault to be seen.
         * "Handled" means the access was decoded and the instruction stepped
         * over, so execution resumes instead of unwinding. */
        if (xbox_VehMmioFault(ep))
            return EXCEPTION_CONTINUE_EXECUTION;

        fprintf(stderr, "[CRASH] Access violation at RIP=0x%llX, fault addr=0x%llX (%s)\n",
            (unsigned long long)ep->ContextRecord->Rip,
            (unsigned long long)fault_addr,
            ep->ExceptionRecord->ExceptionInformation[0] ? "write" : "read");
        fprintf(stderr, "  Xbox regs: eax=0x%08X ecx=0x%08X edx=0x%08X esp=0x%08X\n",
            g_eax, g_ecx, g_edx, g_esp);
        fprintf(stderr, "  Xbox regs: ebx=0x%08X esi=0x%08X edi=0x%08X\n",
            g_ebx, g_esi, g_edi);
        fprintf(stderr, "  Xbox VA of fault: 0x%08X\n",
            (uint32_t)(fault_addr - (uintptr_t)g_xbox_mem_offset));
        print_guest_context((void *)ep->ContextRecord->Rip);

        /* Print native stack return addresses for debugging */
        {
            uintptr_t *sp = (uintptr_t *)ep->ContextRecord->Rsp;
            fprintf(stderr, "  Native stack (first 8 return addrs):\n");
            for (int i = 0; i < 64 && sp[i]; i++) {
                if (sp[i] >= 0x140000000ULL && sp[i] < 0x150000000ULL) {
                    fprintf(stderr, "    [%d] 0x%llX\n", i, (unsigned long long)sp[i]);
                }
            }
        }
        fflush(stderr);
    }

    return EXCEPTION_CONTINUE_SEARCH;
}

/* ── Settings ──────────────────────────────────────────────── */

/* What JSRF needs to run at all. Not a player's choice, so not in jsrf.ini;
 * the environment still overrides any of them for testing
 * (RECOMP_GPU_SHADER_CACHE= bash run.sh, and so on). Every switch is
 * documented in ../xboxrecomp/docs/runtime/environment-variables.md. */
static const char *const k_jsrf_defaults[] = {
    /* JSRF statically links the XDK's Direct3D: it writes NV2A pushbuffers
     * itself, so frames only exist if the executor runs them. */
    "RECOMP_PB_EXEC=1",
    "RECOMP_PB_WALK=dma",          /* walk like the DMA engine; GET per command */
    "RECOMP_VBLANK=paced",         /* 60 Hz vblank interrupts */
    /* Hold each flip for its vblank, as the console's FLIP_STALL does.
     * Without it nothing limits the title to 60 Hz once the D3D11 back end
     * presents without waiting on the compositor (the attract demo ran at
     * up to 136 fps), and the game logic is tied to the frame rate. */
    "RECOMP_FLIP_PACING=1",
    "RECOMP_FB_WINDOW=1",          /* the game window */
    "RECOMP_AC97_READY=1",         /* emulated APU (audio) */
    /* No periodic SSL interrupt. JSRF's DirectSound programs SSL as a DSP
     * watchdog: when it fires, its DPC (0x001A2497) resets both DSPs and
     * stalls 10 ms (sub_001A1BC6). The stubbed DSP never holds it off, so
     * with the tick: holes in the music and a timer thread blocked a fifth
     * of the time. */
    "RECOMP_APU_SSL_TICK=0",
    /* [audio] quality = improved: resample voices with a windowed sinc. The
     * emulator's linear interpolation dulls the top octave (-3.4 dB at
     * 15 kHz) and leaves metallic aliases 15 dB down; the sinc keeps them
     * 80 dB down. faithful puts the linear path back. */
    "RECOMP_APU_RESAMPLER=sinc",
    /* Leave the reverb send (mixbin 10) out of the stereo mixdown. JSRF's
     * effects go to bins 6/7 and, at -6 dB, to bin 10 for the I3DL2 reverb;
     * the GP that would turn bin 10 into reverb is a stub, so mixed dry it
     * played every effect again, on the left only (1.5x louder there). */
    "RECOMP_APU_MIXDOWN_SENDS=0",
    /* [audio] reverb = on: run the I3DL2 reverb of the effects image on
     * bin 10, as the GP does on hardware. JSRF switches it on only in the
     * sewers (Sewer Pipe preset, sub_00118170); everywhere else it sends
     * "off" and the reverb is silent. */
    "RECOMP_APU_REVERB=1",
    /* Reuse freed guest heap. Without it JSRF runs the heap out after
     * "Now Loading" (Beat.dat alloc fails -> JSRF_FATAL.ERR). */
    "RECOMP_HEAP_RECLAIM=1",
    /* Honour SignalState writes to KEVENTs the title touches directly. D3D's
     * BlockUntilVerticalBlank (sub_0018CE50) clears the vblank event by
     * writing SignalState = 0 and then waits on it; without this the CRI ADX
     * server threads spin and ADX's stall watchdog fires. */
    "RECOMP_TITLE_KEVENTS=1",
    "RECOMP_GPU=d3d11",            /* jsrf.ini [graphics] renderer */
    /* JSRF has no quit: ask before closing, and hold Esc to quit. */
    "RECOMP_CLOSE_CONFIRM=1",
    /* The grime over Benten-cho's walls lies ~6 depth units in front of
     * them, inside the noise of the vertex math's float z there; without
     * a nudge it lost to the wall every so often and pale patches of bare
     * wall flashed through as the camera swayed. */
    "RECOMP_GPU_BLEND_ZBIAS=8",
    /* Stencil shadow volumes (the stairs in the title flythrough) tie
     * with the surfaces they start on; nudged toward passing their GEQUAL
     * test, the tie stops flipping from frame to frame. */
    "RECOMP_GPU_VOLUME_ZBIAS=4",
    /* The Xbox D3D runtime's screen-space offset: its full-screen covers
     * (logo fades, cutscene letterbox) start at 0.53125, and without this
     * the scene showed through a 1-pixel line at the left and top. */
    "RECOMP_GPU_SCREEN_OFFSET=0.53125",
    /* JSRF draws only 4:3. In 16:9 its camera culling is widened
     * (jsrf_overrides.c jsrf_hor_plus_planes) and the back end presses each
     * 4:3 draw to fit, a wider view instead of a stretched one. */
    "RECOMP_VIDEO_HOR_PLUS=1",
    /* Keep the back end's compiled shaders between runs. */
    "RECOMP_GPU_SHADER_CACHE=shader_cache",
    /* Controllers. JSRF links XAPI's own USB input stack, which drives the
     * MCPX OHCI controllers directly (xbox_OhciInit below). XPP builds its
     * HCCA and descriptors at contiguous physical 0x82000, inside the image;
     * CONTIG_AVOID_IMAGE keeps contiguous blocks out of it, or the model
     * reads them out of .text and the pad never enumerates. */
    /* Mouse look: the mouse layer only moves the right stick; keys and mouse
     * buttons come from the keyboard layouts (apply_key_layout). JSRF only
     * enters its first-person look on a strong push (half throw is not
     * enough; checked in the Garage), so any mouse movement pushes the stick
     * at least 60% of the way. */
    "RECOMP_MKB_KEYS=0",
    "RECOMP_MKB_DZ=0.6",
    "RECOMP_USB=1",
    /* One player: any connected controller drives it, so a remapper's
     * virtual pad (DS4Windows, Steam Input) or Windows' slot order cannot
     * leave the held pad unread. */
    "RECOMP_PAD_MERGE=1",
    "RECOMP_CONTIG_AVOID_IMAGE=1",
    /* 128 MB RAM: with 64 the heap runs out loading the GG's Garage. */
    "JSRF_RAM_MB=128",
    /* Play-testing ([debug] in jsrf.ini): a log beside the exe (output has
     * nowhere else to go in a program started from Explorer), F12 marks and
     * screenshots, a line for every frame that takes 50 ms or more, and
     * thread stacks after 20 s without a frame. */
    "RECOMP_LOG_FILE=jsrf.log",
    "RECOMP_SCREENSHOT_DIR=screenshots",
    "RECOMP_HITCH_MS=50",
    "RECOMP_HANG_DUMP=20",
    NULL
};

/* Written to jsrf.ini on the first run. A launcher edits the same keys. */
static const char k_jsrf_ini[] =
"; Jet Set Radio Future (recompiled) settings.\n"
";\n"
"; Delete a line, or leave its value empty, to use the default. An\n"
"; environment variable of the same name overrides this file (see\n"
"; xboxrecomp docs/runtime/environment-variables.md).\n"
"\n"
"[graphics]\n"
"; gpu (Direct3D 11) or cpu (software, slow; for debugging)\n"
"renderer = gpu\n"
"; Internal resolution as a multiple of 640x480: 1-8, or auto (the smallest\n"
"; that covers the screen or window, up to 4). The main cost on the graphics\n"
"; card: 2 suits integrated graphics, 3-4 a mid-range card.\n"
"resolution_scale = 2\n"
"; Which graphics card draws: high (the fastest, e.g. a laptop's own GPU),\n"
"; low (the power-saving one) or default (whichever drives the main\n"
"; display, on many laptops the slow integrated one).\n"
"gpu = high\n"
"; Sharpens 3D surfaces seen at an angle: 0 (off), 2, 4, 8 or 16. Cheap.\n"
"anisotropic_filtering = 16\n"
"; Smooths jagged edges: off; smaa (a cheap pass over the finished image);\n"
"; msaa2, msaa4 or msaa8 (multisampling: the cleanest 3D edges, costs video\n"
"; memory and GPU time with the sample count); or msaa4+smaa for both,\n"
"; which also smooths see-through cut-outs such as fences.\n"
"anti_aliasing = msaa4+smaa\n"
"; Sharpens the finished picture: 0 (off) to 100. 50-70 suits a resolution\n"
"; scale of 2-4 with anti-aliasing. Not used with crt_filter.\n"
"sharpening = 0\n"
"; Looks like the CRT TVs the game was drawn for: off; flat (scanlines on\n"
"; the game's 480 lines and a phosphor stripe mask); or curved (a curved\n"
"; tube too). Best in a window or screen 960 or more pixels tall.\n"
"crt_filter = off\n"
"; Wait for the monitor's refresh when presenting: on or off. The game is\n"
"; paced to 60 fps either way; on can remove tearing.\n"
"vsync = off\n"
"; Folder of replacement textures (e.g. texture_packs\\hd); empty for none.\n"
"texture_pack =\n"
"; For pack makers: a folder to save every texture the game shows into, as\n"
"; <w>x<h>_<key>.png (menus, HUD, anything the extractor missed); empty for\n"
"; none. tools/upscale_pack.py --src texture_extract texture_dump makes a pack.\n"
"texture_dump =\n"
"\n"
"[display]\n"
"; windowed; borderless (fullscreen at the desktop's resolution); or\n"
"; exclusive (fullscreen that switches the display to the resolution\n"
"; below). F11 or Alt+Enter switches to and from a window while playing.\n"
"mode = windowed\n"
"; Width x height, e.g. 1920x1080: the window's size, or the display mode\n"
"; for exclusive. Empty or desktop: the desktop's. Borderless always uses\n"
"; the desktop's.\n"
"resolution =\n"
"; Exclusive only: refresh rate in Hz; 0 for the desktop's. The game runs\n"
"; at 60 fps whatever the rate.\n"
"refresh_rate = 0\n"
"; Which display: 0 for the main one; 1, 2, ... in the order Windows lists\n"
"; them.\n"
"monitor = 0\n"
"; Window size as a multiple of 640x480 (1-8), when resolution is empty\n"
"window_scale = 2\n"
"; 16:9 widescreen: on or off; off shows the original 4:3 with bars at\n"
"; the sides.\n"
"widescreen = on\n"
"; In 16:9: on shows more of the world at the sides, menus and HUD kept\n"
"; 4:3 in the middle; off stretches the 4:3 picture instead.\n"
"hor_plus = on\n"
"; HDR output: on or off. Needs Windows' Use HDR switched on for this\n"
"; display (Settings > System > Display); otherwise the game shows SDR.\n"
"hdr = off\n"
"; HDR: brightness of the normal picture, in nits (Windows' SDR content\n"
"; brightness is similar), and how bright its brightest parts may go\n"
"; (0: the display's peak, at most three times paper white).\n"
"hdr_paper_white = 200\n"
"hdr_peak = 0\n"
"\n"
"[audio]\n"
"; Folder of a music pack (e.g. music_packs\\hq): FLACs named after the\n"
"; game's music files (sweet.flac for sweet.adx), made from your own albums\n"
"; by tools/music_build.py. The game still plays its own files and keeps\n"
"; its loops and volume; the pack only supplies the sound. Empty for the\n"
"; original music.\n"
"music_pack =\n"
"; Sound quality: improved (clean, full highs: high-quality resampling of\n"
"; every sound) or faithful (the plain interpolation the emulator used\n"
"; before, with duller highs and faint metallic aliasing).\n"
"quality = improved\n"
"; Reverb: on (the original's echo in the sewer stages) or off.\n"
"reverb = on\n"
"\n"
"[input]\n"
"; Keyboard (and mouse buttons) as a controller, alongside a pad: on or off\n"
"keyboard = on\n"
"; Key layout: keyboard_mouse (WASD, Space jump, Shift boost, E trick,\n"
"; Q turn, C shuffle, left mouse spray, right mouse lock-on, Left Alt walk);\n"
"; keyboard (no mouse: WASD, arrows look, Space/K/J/I = A/B/X/Y, Q/E\n"
"; triggers); or classic (the toolkit's Z/X/C/V map).\n"
"layout = keyboard_mouse\n"
"; Mouse look (the right stick, JSRF's first-person look): on or off\n"
"keyboard_mouse = on\n"
"\n"
"[mouse]\n"
"; Hold this to look around with the mouse (mouse3 = middle button; any key\n"
"; name from [controls]). Empty: the mouse always looks, which in JSRF\n"
"; switches to first person whenever the mouse moves.\n"
"look_hold = mouse3\n"
"; Look speed: 1 is the default, 2 twice as fast\n"
"sensitivity = 1\n"
"invert_y = off\n"
"; Average the mouse over this many milliseconds (0-500): a steady look\n"
"; even when the mouse moves slowly\n"
"smoothing = 50\n"
"\n"
"[controls]\n"
"; Change single keys of the layout above. Each line is a controller button\n"
"; and the keys for it, up to four, comma separated: a = space, mouse1\n"
"; Key names: a-z, 0-9, f1-f12, space, enter, escape, tab, backspace,\n"
"; shift/lshift/rshift, ctrl/lctrl/rctrl, alt/lalt/ralt, up/down/left/right,\n"
"; numpad0-numpad9, mouse1 (left) mouse2 (right) mouse3 (middle) mouse4\n"
"; mouse5, and punctuation by name (comma, period, slash, semicolon, ...).\n"
"; none unbinds. A key used here is taken off the button the layout gave it.\n"
"; In JSRF: a jump, b boost dash, x trick, y turn around, left_thumb shuffle,\n"
"; right_trigger spray/talk, left_trigger lock-on, start map/save,\n"
"; right_stick_* first-person look. walk holds the stick at walk_scale.\n"
"a =\n"
"b =\n"
"x =\n"
"y =\n"
"black =\n"
"white =\n"
"left_trigger =\n"
"right_trigger =\n"
"start =\n"
"back =\n"
"left_thumb =\n"
"right_thumb =\n"
"dpad_up =\n"
"dpad_down =\n"
"dpad_left =\n"
"dpad_right =\n"
"left_stick_up =\n"
"left_stick_down =\n"
"left_stick_left =\n"
"left_stick_right =\n"
"right_stick_up =\n"
"right_stick_down =\n"
"right_stick_left =\n"
"right_stick_right =\n"
"walk =\n"
"; Stick throw while walk is held, 0.1-1\n"
"walk_scale =\n"
"; round: a diagonal is no faster than straight; full: square diagonals\n"
"diagonal =\n"
"\n"
"[debug]\n"
"; For play-testing. The log of the last run (the one before it is kept as\n"
"; jsrf.prev.log); empty for none\n"
"log_file = jsrf.log\n"
"; F12 writes a mark in the log and saves a screenshot in this folder\n"
"screenshot_dir = screenshots\n"
"; Log every frame that takes this many milliseconds or more (0: off)\n"
"hitch_ms = 50\n"
"; Log every thread's stack after this many seconds without a frame (0: off)\n"
"hang_dump = 20\n"
"\n"
"; Any runtime switch by its own name, for testing:\n"
"; [env]\n"
"; RECOMP_GPU_SPRITE_CLAMP = 0\n";

/* Keyboard layouts ([input] layout). Names are input_map.h's controls; the
 * [controls] keys (RECOMP_KEY_*) apply over the chosen one. JSRF's controls:
 * A jump, B boost dash, X trick, Y turn around, L3 shuffle, RT spray/talk,
 * LT lock-on, right stick first-person look. */
static const char *const k_layout_keyboard_mouse[] = {
    "left_stick_up=W", "left_stick_down=S", "left_stick_left=A", "left_stick_right=D",
    "walk=lalt", "diagonal=round",
    "a=space", "b=shift", "x=E", "y=Q", "left_thumb=C", "right_thumb=V",
    "right_trigger=mouse1", "left_trigger=mouse2",
    "black=1", "white=2",
    "start=enter, escape", "back=tab",
    "dpad_up=up", "dpad_down=down", "dpad_left=left", "dpad_right=right",
    "right_stick_up=I", "right_stick_down=K", "right_stick_left=J", "right_stick_right=L",
    NULL
};
static const char *const k_layout_keyboard[] = {   /* as Jet2PC's */
    "left_stick_up=W", "left_stick_down=S", "left_stick_left=A", "left_stick_right=D",
    "walk=lalt", "diagonal=round",
    "a=space", "b=K", "x=J", "y=I", "left_thumb=C", "right_thumb=V",
    "left_trigger=Q", "right_trigger=E",
    "black=1", "white=2",
    "start=enter, escape", "back=backspace",
    "dpad_up=T", "dpad_down=G", "dpad_left=F", "dpad_right=H",
    "right_stick_up=up", "right_stick_down=down", "right_stick_left=left",
    "right_stick_right=right",
    NULL
};

static const char *const k_layouts[] = {
    "keyboard_mouse=keyboard_mouse", "mouse=keyboard_mouse",
    "keyboard=keyboard", "classic=classic", NULL
};
static const char *const k_audio_quality[] = {
    "improved=sinc", "faithful=linear", NULL
};
static const RecompConfigKey k_jsrf_keys[] = {
    { "input", "layout", "JSRF_KEY_LAYOUT", RECOMP_CFG_ENUM, 0, 0, k_layouts },
    { "audio", "music_pack", "JSRF_MUSIC_PACK", RECOMP_CFG_STRING, 0, 0, NULL },
    { "audio", "quality", "RECOMP_APU_RESAMPLER", RECOMP_CFG_ENUM, 0, 0, k_audio_quality },
    { "audio", "reverb", "RECOMP_APU_REVERB", RECOMP_CFG_BOOL, 0, 0, NULL },
};

static void apply_key_layout(void)
{
    extern void xbox_InputKeyboardSetLayout(const char *const *pairs);
    const char *v = getenv("JSRF_KEY_LAYOUT");
    if (!v || !*v || !strcmp(v, "keyboard_mouse"))
        xbox_InputKeyboardSetLayout(k_layout_keyboard_mouse);
    else if (!strcmp(v, "keyboard"))
        xbox_InputKeyboardSetLayout(k_layout_keyboard);
    else
        xbox_InputKeyboardSetLayout(NULL);   /* classic: the toolkit's map */
}

/* Environment (strongest), then jsrf.ini, then k_jsrf_defaults. Before
 * anything reads a switch. */
static void load_settings(void)
{
    const char *path = recomp_config_path("jsrf.ini");
    recomp_config_write_default(path, k_jsrf_ini);
    if (!recomp_config_load(path, recomp_config_std_keys, recomp_config_std_key_count,
                            k_jsrf_keys, sizeof k_jsrf_keys / sizeof k_jsrf_keys[0]))
        fprintf(stderr, "[CONFIG] no %s; using the defaults\n", path);
    recomp_config_defaults(k_jsrf_defaults);
    apply_key_layout();
}

/* ── WinMain ───────────────────────────────────────────────── */

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance,
                   LPSTR lpCmdLine, int nCmdShow)
{
    void *xbe_data = NULL;
    size_t xbe_size = 0;

    (void)hInstance;
    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nCmdShow;

    /* Unbuffered output for immediate visibility during debugging */
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);

    load_settings();
    recomp_config_open_log();

    /* First line of output (jsrf.log): names the build a bug report came from. */
    printf("=== JSRF PC %s, xboxrecomp %s ===\n", JSRF_VERSION_FULL, JSRF_TOOLKIT_COMMIT);
    printf("Loading XBE...\n");

    /* Install VEH handler (first handler in chain) */
    /* Load symbols up front rather than from inside the handler: at fault
     * time the process is already in a bad way, and SymInitialize
     * allocates. Failure is not fatal -- the handler prints no name. */
    SymSetOptions(SYMOPT_DEFERRED_LOADS | SYMOPT_UNDNAME);
    SymInitialize(GetCurrentProcess(), NULL, TRUE);
    AddVectoredExceptionHandler(1, veh_handler);

    /* Step 1: Load XBE */
    if (!load_xbe(JSRF_XBE_PATH, &xbe_data, &xbe_size)) {
        MessageBoxA(NULL, "Failed to load default.xbe.\n"
                    "Place the game files in the 'game' subdirectory.",
                    "Recomp", MB_ICONERROR);
        return 1;
    }
    printf("XBE loaded: %zu bytes\n", xbe_size);

    /* Step 2: Initialize Xbox memory layout */
    printf("Initializing Xbox memory layout...\n");
    /* JSRF_RAM_MB=128 maps devkit-sized RAM (the heap then runs to 128 MB).
     * With the retail 64 MB the 48 MB guest heap runs out loading the GG's
     * Garage after Press Start (ptcl_ply.dat, a 2.4 MB request) and the title
     * writes JSRF_FATAL.ERR. On the console the same data fits in 64 MB
     * together with ~37 MB of contiguous memory, which lives in its own
     * window here, so the emulated heap is using more than the console's
     * does; until that is found, run.sh asks for 128. */
    {
        const char *mb = getenv("JSRF_RAM_MB");
        extern void xbox_SetTotalRam(size_t bytes);
        if (mb && atoi(mb) > 64)
            xbox_SetTotalRam((size_t)atoi(mb) << 20);
    }
    if (!xbox_MemoryLayoutInit(xbe_data, xbe_size)) {
        MessageBoxA(NULL, "Failed to initialize Xbox memory layout.\n"
                    "The required virtual address range may be unavailable.",
                    "Recomp", MB_ICONERROR);
        free(xbe_data);
        return 1;
    }

    g_xbox_mem_offset = xbox_GetMemoryOffset();
    printf("Xbox memory mapped. Offset: 0x%llX\n", (unsigned long long)g_xbox_mem_offset);

    /* --extract-textures <dir> [--check <dump dir>]: write the game files'
     * textures as texture-pack PNGs and exit (tex_extract.c). Needs only
     * guest memory, for the back end's decoder. */
    {
        extern int jsrf_extract_textures(const char *out, const char *check);
        int i;
        for (i = 1; i < __argc; i++)
            if (strcmp(__argv[i], "--extract-textures") == 0) {
                const char *out = i + 1 < __argc ? __argv[i + 1] : "texture_extract";
                const char *check = NULL;
                int k;
                for (k = 1; k + 1 < __argc; k++)
                    if (strcmp(__argv[k], "--check") == 0)
                        check = __argv[k + 1];
                return jsrf_extract_textures(out, check);
            }
    }

    /* USB controllers (RECOMP_USB). JSRF links XAPI's own input stack, which
     * drives the MCPX OHCI host controllers directly: without the model the
     * title finds no pad and "Please press Start" can never be answered. Needs
     * guest memory mapped (it traps the OHCI register blocks). */
    {
        extern void xbox_OhciInit(void);
        xbox_OhciInit();
    }

    /* Bring up the emulated APU.
     *
     * Gated on the same variable that unmaps its registers, because the two
     * halves are useless apart: a trap with no model declines every access,
     * and a model nothing traps into never sees a register. The APU walks
     * Xbox physical RAM to find voice buffers, so it gets the guest RAM
     * base. */
    if (getenv("RECOMP_AC97_READY")) {
        g_apu_state = mcpx_apu_init_standalone((uint8_t *)xbox_GetMemoryBase());
        fprintf(stderr, "[BOOT] emulated APU %s\n",
                g_apu_state ? "up" : "FAILED to initialise");
    }

    /* Step 3: Initialize Xbox kernel */
    printf("Initializing Xbox kernel replacement...\n");
    xbox_kernel_init();

    /* Run file I/O completion routines at the issuing thread's next alertable
     * wait, as the hardware does, not inside NtReadFile. CRI ADX's file
     * server (sub_00140BA0) issues ReadFileEx, then checks its "read pending"
     * flag before its SleepEx; run inline, the completion has already cleared
     * the flag, the advance is skipped, and the stream never leaves the
     * reading state -- title.adx starves, ADX restarts it every 20 s and JSRF
     * ends on its fatal-error screen after "Now Loading". */
    {
        extern void xbox_SetDeferredIoApc(int on);
        xbox_SetDeferredIoApc(1);
    }

    /* Step 4: Set game directory for file I/O path translation */
    {
        extern void xbox_path_init(const char *game_dir, const char *save_dir);
        xbox_path_init(JSRF_GAME_DIR, NULL);
    }

    /* Step 5: Initialize kernel bridge (thunk table in Xbox memory) */
    printf("Initializing kernel bridge...\n");
    xbox_kernel_bridge_init();

    /* Step 6: Initialize stack */
    g_esp = XBOX_STACK_TOP;

    printf("\n=== Initialization complete ===\n");
    printf("Entry point: 0x%08X\n", JSRF_ENTRY_POINT);
    printf("ESP: 0x%08X\n", g_esp);

    /* Build the flat dispatch table before the guest runs.
     *
     * Without this recomp_lookup falls back to a binary search over the
     * whole function table -- roughly log2(n) branches on *every*
     * indirect call, which for a 45,000-function C++ title is about 16
     * every time the game goes through a vtable. Half-Life 2 spent most
     * of its static initialisation inside recomp_lookup for exactly this
     * reason, and it read as a hang.
     *
     * Optional by design: if the allocation fails the search still works,
     * so a failure is worth one line and not a fatal error. */
    if (!recomp_dispatch_init())
        fprintf(stderr, "[BOOT] flat dispatch unavailable; "
                        "indirect calls will use the binary search\n");

    /* Arm the hang watchdog. Does nothing unless RECOMP_WATCHDOG_SECS is set,
     * and must be called from this thread -- the guest registers it samples are
     * thread-local, so it has to be handed the copies belonging to the thread
     * that runs guest code.
     *
     * Not optional boilerplate: without this call RECOMP_WATCHDOG_SECS is
     * silently inert, and the one diagnostic that tells a hang from slowness
     * does nothing while appearing to be set. */
    xbox_WatchdogStart();

    /* RECOMP_GPU=d3d11 draws the NV2A pushbuffers on the host GPU instead of
     * the CPU rasteriser. Before the entry point: the back end must be in
     * place before the first batch, and before the framebuffer window opens
     * (it presents into that window). */
    nv2a_d3d11_install();
    nv2a_d3d11_set_hang_hook(jsrf_hang_hook);

    /* Title bar: the XBE's name, which the loader set, plus the version.
     * Before the entry point, which opens the window. */
    {
        extern void xbox_FramebufferWindowSetTitle(const uint16_t *, int);
        static const char t[] = "Jet Set Radio Future " JSRF_VERSION_FULL;
        uint16_t w[sizeof t];
        int i;
        for (i = 0; i < (int)sizeof t; i++)
            w[i] = (uint16_t)(unsigned char)t[i];
        xbox_FramebufferWindowSetTitle(w, (int)sizeof t);
    }

    /* Step 7: Call the recompiled entry point */
    printf("\nStarting game...\n");
    fflush(stdout);

    xbe_entry_point();

    printf("\nGame returned. Cleaning up...\n");

    /* Cleanup */
    xbox_kernel_shutdown();
    xbox_MemoryLayoutShutdown();
    free(xbe_data);

    return 0;
}

/* ── XBE Loading ───────────────────────────────────────────── */

static BOOL load_xbe(const char *path, void **out_data, size_t *out_size)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "Cannot open XBE: %s\n", path);
        return FALSE;
    }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (size <= 0) {
        fclose(f);
        return FALSE;
    }

    void *data = malloc((size_t)size);
    if (!data) {
        fclose(f);
        return FALSE;
    }

    if (fread(data, 1, (size_t)size, f) != (size_t)size) {
        free(data);
        fclose(f);
        return FALSE;
    }

    fclose(f);
    *out_data = data;
    *out_size = (size_t)size;
    return TRUE;
}

/* Console entry point (for debugging -- lets you see printf output) */
int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return WinMain(GetModuleHandle(NULL), NULL, GetCommandLineA(), SW_SHOW);
}
