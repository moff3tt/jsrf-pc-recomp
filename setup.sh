#!/usr/bin/env bash
# First-time setup from your own copy of the game.
#
#   bash setup.sh path/to/JetSetRadioFuture.iso
#
# Unpacks the disc image into game/, checks that it is the version this
# project is built for, then runs regen.sh (recompile + build). Nothing from
# the disc leaves your machine; game/ and the generated code are gitignored.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
TK="${XBOXRECOMP_DIR:-$HERE/../xboxrecomp}"
ISO="${1:-}"

# The seeds, overrides and patches here are tied to one build of the game:
# Jet Set Radio Future (USA), title ID 0x5345000A, XDK 4134.
EXPECT_SHA1=86ffb4081ffb1a8a5da2e03d3838382ce31d7ae8

if [[ ! -d "$TK/tools" ]]; then
    echo "xboxrecomp not found at $TK; clone it next to this folder or set XBOXRECOMP_DIR." >&2
    exit 1
fi

if [[ ! -f "$HERE/game/default.xbe" ]]; then
    if [[ -z "$ISO" || ! -f "$ISO" ]]; then
        echo "usage: bash setup.sh path/to/your/game.iso" >&2
        exit 1
    fi
    ISO="$(cd "$(dirname "$ISO")" && pwd)/$(basename "$ISO")"
    echo "Unpacking $ISO into game/ ..."
    (cd "$TK" && py -3 -m tools.xiso unpack "$ISO" -o "$HERE/game")
fi

got=$(py -3 -c "import hashlib,sys; print(hashlib.sha1(open(sys.argv[1],'rb').read()).hexdigest())" "$HERE/game/default.xbe")
if [[ "$got" != "$EXPECT_SHA1" ]]; then
    echo "game/default.xbe is not the Jet Set Radio Future (USA) build this project supports." >&2
    echo "  expected SHA-1 $EXPECT_SHA1" >&2
    echo "  got           $got" >&2
    echo "Other regions or revisions need their own seeds and overrides." >&2
    exit 1
fi
echo "default.xbe: Jet Set Radio Future (USA), verified."

exec bash "$HERE/regen.sh"
