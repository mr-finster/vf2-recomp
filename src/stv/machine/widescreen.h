// Widescreen: the code patches that let each game put objects past the 4:3 edges (patches.h). Ours.
#pragma once
#include "patches.h"
#include "stv.h"

namespace stv {

// the patches for a picture `aspect` wide (e.g. 16.0 / 9.0) on the arcade's 4:3 monitor shape; empty for 4:3
patch_set widescreen_patches(game g, double aspect);

} // namespace stv
