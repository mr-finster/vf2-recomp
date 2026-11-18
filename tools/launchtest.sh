#!/bin/bash
# launchtest: Game > Customize's preview starts however the player gives the game its ROM. Each layout is made in a
# folder of its own (the program copied there, its assets beside it), the game run hidden from an empty folder with
# Customize opened (VF2_TEST_CUSTOMIZE) until its preview shows its first picture (VF2_TEST_PREVIEW), or says it has
# none. The preview used to load the zip named on the command line only, so the player's own game (every layout but
# the last) showed "No preview" (19 Nov); it now copies the set the game was made from (customise_preview::open).
#   tools/launchtest.sh path/to/vf2.zip [build/bin/vf2]
# Layouts: the first start's data folder (SDL's, XDG_DATA_HOME here), a roms folder beside the program (the Steam
# Deck's), VF2_ROMS, --roms, settings.ini's roms_folder, portable.txt beside the program, the command line's zip.
# Needs the ROM, so it isn't part of `make test`. Prints a line a layout; exits 1 if any has no preview.
set -u
ZIP=$(realpath "${1:?usage: tools/launchtest.sh path/to/vf2.zip [build/bin/vf2]}")
GAME=$(realpath "${2:-build/bin/vf2}")
SRC=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d)
trap 'rm -rf "${T:?}"' EXIT
failed=0

# a folder with the program in it (its own copy: the program's folder is where it's run from) and the assets beside it
program_in() {
	mkdir -p "$1"
	ln "$GAME" "$1/vf2" 2>/dev/null || cp "$GAME" "$1/vf2"
	ln -s "$SRC/assets" "$1/assets"
}

# run NAME FOLDER [ENV...] -- [ARGS...]: the game hidden, from an empty folder, its home and data folders in $T
run() {
	local name=$1 folder=$2
	shift 2
	local envs=()
	while [ $# -gt 0 ] && [ "$1" != "--" ]; do envs+=("$1"); shift; done
	[ $# -gt 0 ] && shift
	mkdir -p "$T/cwd-$name" "$T/home-$name"
	local log="$T/$name.log"
	touch "$T/.mark"
	(cd "$T/cwd-$name" && env HOME="$T/home-$name" XDG_DATA_HOME="$T/xdg-$name" XDG_CONFIG_HOME="$T/home-$name/.config" \
		SDL_VIDEO_DRIVER=offscreen SDL_RENDER_DRIVER=software VF2_3D=cpu VF2_HIDDEN=1 VF2_QUIT_AFTER=100000000 VF2_TEST_CUSTOMIZE=200 VF2_TEST_PREVIEW=1 \
		${envs[@]+"${envs[@]}"} timeout 300 "$folder/vf2" "$@" > "$log" 2>&1)
	# (without a console its messages go to the data folder's log.txt: this layout's, the one written since)
	find "$T" -name log.txt -newer "$T/.mark" -exec cat {} + >> "$log" 2>/dev/null
	if grep -q "customize: the preview shows its first picture" "$log"; then
		printf 'ok   %-40s %s\n' "$name" "$(grep -m1 -E '^ROM folder|^the game from' "$log")"
	else
		printf 'FAIL %-40s %s\n' "$name" "$(grep -m1 -E 'customize:|ROM folder|no vf2.zip' "$log")"
		tail -5 "$log" | sed 's/^/     /'
		failed=1
	fi
}

# 1. the first start's data folder (SDL's own place for it): the zip copied into its roms/ (as the picker does)
program_in "$T/p1"
mkdir -p "$T/xdg-data_folder/Virtua Fighter 2 Recomp/roms"
cp "$ZIP" "$T/xdg-data_folder/Virtua Fighter 2 Recomp/roms/vf2.zip"
run data_folder "$T/p1"

# 2. a roms folder beside the program (the Steam Deck's)
program_in "$T/p2"
mkdir -p "$T/p2/roms"
cp "$ZIP" "$T/p2/roms/vf2.zip"
run roms_beside_program "$T/p2"

# 3. VF2_ROMS
program_in "$T/p3"
mkdir -p "$T/romsdir"
cp "$ZIP" "$T/romsdir/vf2.zip"
run VF2_ROMS "$T/p3" VF2_ROMS="$T/romsdir"

# 4. --roms
run roms_option "$T/p3" -- --roms "$T/romsdir"

# 5. settings.ini's roms_folder
mkdir -p "$T/xdg-settings_roms_folder/Virtua Fighter 2 Recomp"
printf 'roms_folder = %s\n' "$T/romsdir" > "$T/xdg-settings_roms_folder/Virtua Fighter 2 Recomp/settings.ini"
run settings_roms_folder "$T/p3"

# 6. portable.txt beside the program, the zip in its roms/
program_in "$T/p6"
touch "$T/p6/portable.txt"
mkdir -p "$T/p6/roms"
cp "$ZIP" "$T/p6/roms/vf2.zip"
run portable "$T/p6"

# 7. the command line's zip (a copy: its data folder, vf2_data, is made beside it)
mkdir -p "$T/zipdir"
cp "$ZIP" "$T/zipdir/vf2.zip"
run command_line_zip "$T/p3" -- "$T/zipdir/vf2.zip"

[ $failed = 0 ] && echo "launchtest: the preview starts in every layout" || echo "launchtest: FAILED"
exit $failed
