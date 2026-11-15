// Fixes for bugs in the games' own code (patches.h), opt-in: data changes only, so the games' timing is theirs except
// for what the fixed bug changes. docs/fixes.md has the details. Ours.
//
// VF Remix: a master routine keeps a busy flag in the same work-RAM long (0x0609EF84) as the first destination
// address of the slave's palette DMA queue. When the routine runs between the slave queueing a palette and the
// queue being run, that palette goes to address 0 instead of colour RAM, and the fighter is drawn with whatever
// colours are left there (in the first attract demo, the BIOS's: a pale lavender fighter until frame 2023). The fix
// moves the flag to a long nobody else uses.
#pragma once
#include "patches.h"
#include "stv.h"

namespace stv {

// the fixes for game g (empty if none)
patch_set game_fixes(game g);

} // namespace stv
