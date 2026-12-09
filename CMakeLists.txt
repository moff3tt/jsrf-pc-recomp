cmake_minimum_required(VERSION 3.20)

# ============================================================================
# Jet Set Radio Future - Static Recompilation
#
# Built by regen.sh (setup.sh the first time). Expects the xboxrecomp toolkit
# next to this folder, or XBOXRECOMP_DIR pointing at it.
# ============================================================================

project(jsrf_recomp C RC)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Common definitions
add_compile_definitions(
    WIN32_LEAN_AND_MEAN
    NOMINMAX
)

# Symbols for Release (profiling, crash RIPs). /Z7 keeps debug info in each
# object, so the parallel build never contends for one PDB.
if(MSVC)
    add_compile_options($<$<CONFIG:Release>:/Z7>)
    add_link_options($<$<CONFIG:Release>:/DEBUG> $<$<CONFIG:Release>:/OPT:REF> $<$<CONFIG:Release>:/OPT:ICF>)
endif()

# Static C runtime (/MT) for every target, the toolkit's included: the exe
# then runs on a fresh Windows without the Visual C++ Redistributable.
# Set before add_subdirectory so the toolkit's libraries match the exe.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# ── xboxrecomp toolkit ──────────────────────────────────────────
#
set(XBOXRECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../xboxrecomp" CACHE PATH
    "Path to the xboxrecomp toolkit root directory")

# Add xboxrecomp as a subdirectory -- this builds all 6 runtime libraries
# and provides the 'xboxrecomp' umbrella target to link against.
add_subdirectory(${XBOXRECOMP_DIR} ${CMAKE_BINARY_DIR}/xboxrecomp)

# ── Recompiled game executable ──────────────────────────────────

# Collect generated recompiled code.
# The recomp pipeline outputs files into src/recomp/gen/.
# With --split 1000, you get gen_0000.c, gen_0001.c, etc.
# CONFIGURE_DEPENDS so re-running the recompiler picks up added/removed files
# without a manual re-configure. A plain GLOB is evaluated once at configure
# time, so a newly generated file (an extra chunk, recomp_stubs_unresolved.c)
# is silently left out of the build and shows up as unresolved externals.
file(GLOB RECOMP_GEN_SOURCES CONFIGURE_DEPENDS "src/recomp/gen/*.c")

# Core game sources
set(GAME_SOURCES
    src/main.c
    src/recomp_manual.c
    src/jsrf_overrides.c     # hand-written replacements (regen.sh --exclude-manual)
    src/tex_extract.c        # --extract-textures: game files -> texture-pack PNGs
    src/jsrf_music.c         # [audio] music_pack: HQ music from a player-made pack
    src/jsrf.rc              # version resource (Explorer, launcher title)
    # Add game-specific sources here, e.g.:
    # src/asset_loader.c
    # src/custom_renderer.c
)

# The recomp pipeline also generates a dispatch header and function declarations.
# These are included by the generated .c files:
#   src/recomp/gen/recomp_funcs.h    - extern declarations for all recompiled functions
#   src/recomp/recomp_dispatch.h     - binary search dispatch table
#   src/recomp/recomp_types.h        - register model, ICALL macros, MEM helpers

add_executable(${PROJECT_NAME} WIN32
    ${GAME_SOURCES}
    ${RECOMP_GEN_SOURCES}
)

# Version stamp: VERSION + commit, regenerated on every build (the commit
# changes without CMake noticing) and rewritten only when it differs.
set(JSRF_GEN_DIR "${CMAKE_BINARY_DIR}/generated")
add_custom_target(jsrf_version
    COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_CURRENT_SOURCE_DIR}
            -DTOOLKIT=${XBOXRECOMP_DIR} -DOUT=${JSRF_GEN_DIR}/jsrf_version.h
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/version.cmake
    BYPRODUCTS ${JSRF_GEN_DIR}/jsrf_version.h
    COMMENT "jsrf_version.h"
    VERBATIM)
add_dependencies(${PROJECT_NAME} jsrf_version)

# Link against the xboxrecomp umbrella target (all 6 runtime libraries)
target_link_libraries(${PROJECT_NAME} PRIVATE xboxrecomp)

# Include paths for generated recomp headers
target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/recomp
    ${XBOXRECOMP_DIR}/include
    ${JSRF_GEN_DIR}
)

# Windows SDK libraries needed at link time
target_link_libraries(${PROJECT_NAME} PRIVATE
    d3d11
    dxgi
    dxguid
    $<IF:$<BOOL:${MINGW}>,xinput1_4,xinput>   # see src/input/CMakeLists.txt
    winmm
    # Lets the fault handler resolve the host RIP back to the generated
    # function's symbol, i.e. to the guest function that faulted.
    dbghelp
)

# MSVC-specific: large address aware, increase section limit for big generated files
if(MSVC)
    target_link_options(${PROJECT_NAME} PRIVATE
        /LARGEADDRESSAWARE
    )
    # The generated code files can be very large. Increase object file section limit.
    target_compile_options(${PROJECT_NAME} PRIVATE /bigobj)
endif()
