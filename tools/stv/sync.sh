#!/bin/sh
# The ST-V board (VF Remix here, VF Kids in VF2 Recomp): copied as it is from the ST-V working repo, never edited
# here. Both VF apps hold the same tree, as they do src/net. A change goes into the ST-V repo first, then this is run
# again in each app.
#
#   tools/stv/sync.sh [ST-V repo]          (default ~/stv-recomp-private)
#   tools/stv/sync.sh --check [ST-V repo]  (only says whether the copy here is the same as the repo's: exit 1 if not)
#
# What it copies: src/{core,emu,machine,sh2,sound,video} to src/stv/, and MAME's 68000, SCSP and SCU DSP
# (BSD-3-Clause, their licence lines as they are) to third_party/mame/. The ST-V repo's tools and test player stay
# there. src/stv/SOURCE.txt records the commit copied and every file's SHA-256, so the two apps' copies can be
# compared.
set -e
cd "$(dirname "$0")/../.."
check=0
[ "$1" = "--check" ] && { check=1; shift; }
SRC=${1:-$HOME/stv-recomp-private}
[ -f "$SRC/src/machine/stv.h" ] || { echo "no ST-V repo at $SRC"; exit 2; }

DIRS_SRC="core emu machine sh2 sound video"
DIRS_TP="m68000 scsp scudsp"

if [ $check = 1 ]; then
	bad=0
	for d in $DIRS_SRC; do diff -rq "$SRC/src/$d" "src/stv/$d" || bad=1; done
	for d in $DIRS_TP; do diff -rq "$SRC/third_party/mame/$d" "third_party/mame/$d" || bad=1; done
	[ $bad = 0 ] && echo "src/stv and third_party/mame/{m68000,scsp,scudsp}: the same as $SRC" || echo "not the same as $SRC"
	exit $bad
fi

commit=$(git -C "$SRC" rev-parse HEAD 2>/dev/null || echo unknown)
dirty=$(git -C "$SRC" status --porcelain -- src third_party 2>/dev/null | head -1)
[ -n "$dirty" ] && echo "note: $SRC has changes not committed in src or third_party; they are copied as they are"

mkdir -p src/stv third_party/mame
# (by content, not times: a changed file gets the time of the copy, so make rebuilds it; with the ST-V repo's own
# times kept, a file could come in older than its object and the old object would be linked)
for d in $DIRS_SRC; do rsync -rlpD --checksum --delete "$SRC/src/$d/" "src/stv/$d/"; done
for d in $DIRS_TP; do rsync -rlpD --checksum --delete "$SRC/third_party/mame/$d/" "third_party/mame/$d/"; done

# the record, and the list of what was copied
{
	echo "# The ST-V board, copied by tools/stv/sync.sh. Not edited here: change it in the ST-V repo and copy again."
	echo "commit $commit${dirty:+ (with changes not committed)}"
	(cd src/stv && find $DIRS_SRC -type f | LC_ALL=C sort | while read -r f; do printf '%s  src/stv/%s\n' "$(shasum -a 256 "$f" | cut -c1-64)" "$f"; done)
	(cd third_party/mame && find $DIRS_TP -type f | LC_ALL=C sort | while read -r f; do printf '%s  third_party/mame/%s\n' "$(shasum -a 256 "$f" | cut -c1-64)" "$f"; done)
} > src/stv/SOURCE.txt
n=$(grep -c '  ' src/stv/SOURCE.txt)
grep '  ' src/stv/SOURCE.txt | sed 's/^[0-9a-f]*  /copied /'
echo "$n files from $SRC at $(echo $commit | cut -c1-12)"
