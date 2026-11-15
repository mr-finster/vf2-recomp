// Parallax: code patches that make each game's scenery (the VDP2 backdrop) turn with the camera at the rate a distant
// backdrop should, matching the floor and the 3D (patches.h; docs/parallax.md). Ours.
//
// Both games scroll their panorama 1024 map pixels per full turn of the camera, which on screen is a fifth (VF Remix)
// to a third (VF Kids) of the rate the floor's horizon and the 3D turn at. With these patches on, the scenery moves
// by the camera's turn times the focal length (in screen dots per radian) times the layer's zoom (map pixels per
// dot); everything else the games do with the scenery (VF Kids' sideways travel and zoom) is left as it was.
#pragma once
#include "patches.h"
#include "stv.h"

namespace stv {

patch_set parallax_patches(game g);

} // namespace stv
