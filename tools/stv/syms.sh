#!/bin/sh
# The names the ST-V board's objects and VF2's own both define, after a build (make, or make stv and the game): the
# check that the two boards are kept apart after tools/stv/sync.sh copies a new ST-V tree in. A name defined on both
# sides is one class to the linker, which keeps one copy of its code: fine for the few that are one class (the 68000,
# built once, and its framework stand-in, the same file in both trees), wrong for any other, which a rename in the
# Makefile's ST-V section then keeps apart (as the SCSP's are).
#
#   tools/stv/syms.sh [OBJ dir]   (default build/obj; exit 1 if a name other than those is on both sides)
cd "$(dirname "$0")/../.."
O=${1:-build/obj}
[ -d "$O/src/stv" ] || { echo "no ST-V objects in $O: make stv first"; exit 2; }
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
defs() { for o in "$@"; do nm -g --defined-only "$o" 2>/dev/null | awk 'NF >= 2 { print $NF }'; done | sort -u; }
defs $(find "$O/src/stv" "$O/third_party/mame/scsp" "$O/third_party/mame/scudsp" -name '*.o' 2>/dev/null) > "$T/stv"
defs $(find "$O" -name '*.o' | grep -v "^$O/src/stv/\|^$O/third_party/mame/scsp/\|^$O/third_party/mame/scudsp/\|^$O/tools/\|^$O/build/\|^$O/src/host/stv_board\.o\|^$O/src/host/kids\.o") > "$T/vf2"
# (the C++ library's own templates and the compiler's helpers are the same code wherever they're made)
comm -12 "$T/stv" "$T/vf2" | c++filt | grep -v '^std::\|std::__1::\|std::__cxx11::\|^void std::\|^bool std::\|^operator new\|^operator delete\|^___clang\|^__clang\|^__gnu_cxx::\|^typeinfo for std::\|^typeinfo name for std::\|^vtable for std::\|^guard variable for std::\|^DW\.ref\.__gxx_personality\|^\.refptr\._*ZN*St' > "$T/both"
# the one class each, by design: the 68000's framework stand-in (cpu_device, util::disasm_interface) and its bus
grep -v -E '(^| )cpu_device(::|$)|util::disasm_interface|m68000_bus' "$T/both" > "$T/left"
echo "$(wc -l < "$T/both" | tr -d ' ') names on both sides, $(grep -c . "$T/left") not the shared 68000's"
[ -s "$T/left" ] && { cat "$T/left"; exit 1; }
exit 0
