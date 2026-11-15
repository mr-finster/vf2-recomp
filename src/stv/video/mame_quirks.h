// Places where MAME 0.289's saturn_v.cpp draws differently from the hardware, each behind its own flag. Two
// profiles: mame() turns them all on (the pictures match MAME's snapshots, which is how scale 1 is checked), and
// hardware() turns them all off (what players see). Each flag says where MAME does it and what the hardware does, and
// which source that comes from: Sega's VDP1/VDP2 user manuals, and Mednafen's Saturn VDP1/VDP2 (GPL, read as
// documentation only; nothing copied). Ours.
#pragma once
#include <cstring>

namespace stv {

struct mame_quirks
{
	static mame_quirks mame() { return mame_quirks{}; }
	static mame_quirks hardware()
	{
		mame_quirks q;
		q.poly_colour0_transparent = q.user_clip_replaces_system = q.end_code_skips_texel = q.gouraud_mame_table = false;
		q.quad_edge_walk = q.quad_bottom_on_clip_top_dropped = q.colour_bank_adds_texel = q.high_speed_shrink_ignored = false;
		q.vdp1_8bpp_as_16bpp = q.msb_on_writes_colour = false;
		q.painter_order = q.nbg_tile_by_tile = q.roz_black_transparent = q.roz_plane_cache = q.roz_coefficient_quirks = false;
		q.offset_b_off_by_one = q.sprite_shadow_halves_painted = q.linescroll_integer_only = false;
		return q;
	}

	// a flag by name (for tools), or nullptr
	bool *flag(const char *name)
	{
		struct entry { const char *n; bool mame_quirks::*f; };
		static const entry all[] = {
			{ "poly_colour0_transparent", &mame_quirks::poly_colour0_transparent }, { "user_clip_replaces_system", &mame_quirks::user_clip_replaces_system },
			{ "end_code_skips_texel", &mame_quirks::end_code_skips_texel }, { "gouraud_mame_table", &mame_quirks::gouraud_mame_table },
			{ "quad_edge_walk", &mame_quirks::quad_edge_walk }, { "quad_bottom_on_clip_top_dropped", &mame_quirks::quad_bottom_on_clip_top_dropped },
			{ "colour_bank_adds_texel", &mame_quirks::colour_bank_adds_texel }, { "high_speed_shrink_ignored", &mame_quirks::high_speed_shrink_ignored },
			{ "vdp1_8bpp_as_16bpp", &mame_quirks::vdp1_8bpp_as_16bpp }, { "painter_order", &mame_quirks::painter_order },
			{ "nbg_tile_by_tile", &mame_quirks::nbg_tile_by_tile }, { "roz_black_transparent", &mame_quirks::roz_black_transparent },
			{ "roz_plane_cache", &mame_quirks::roz_plane_cache }, { "roz_coefficient_quirks", &mame_quirks::roz_coefficient_quirks },
			{ "offset_b_off_by_one", &mame_quirks::offset_b_off_by_one }, { "sprite_shadow_halves_painted", &mame_quirks::sprite_shadow_halves_painted },
			{ "linescroll_integer_only", &mame_quirks::linescroll_integer_only }, { "msb_on_writes_colour", &mame_quirks::msb_on_writes_colour },
		};
		for (const entry &e : all)
			if (std::strcmp(e.n, name) == 0) return &(this->*e.f);
		return nullptr;
	}

	// ---- VDP1 (vdp1_draw.cpp)
	// drawpixel_generic: a polygon/polyline/line in colour 0 with SPD clear is skipped like a transparent texel.
	// Hardware (VDP1 manual, transparent pixel processing applies to sprite textures only): colour 0 is drawn.
	bool poly_colour0_transparent = true;
	// vdp1_process_list: with CMOD (user clip) set, only the user clip applies, not also the system clip, and the
	// clip-outside bit (PMOD bit 9) is ignored. Hardware (VDP1 manual, clipping; Mednafen PlotPixel): the system clip
	// always applies too, and bit 9 draws only outside the user rectangle.
	bool user_clip_replaces_system = true;
	// drawpixel_generic: an end code skips that one texel. Hardware (VDP1 manual, end code; Mednafen TexFetch): end
	// codes are transparent, and the second one met on a drawn line ends that line.
	bool end_code_skips_texel = true;
	// vdp1_apply_gouraud_shading / vdp1_setup_shading: Gouraud colour steps once per pixel actually written, the
	// per-line table keeps values from earlier commands for lines a command doesn't set, and a polyline shades only
	// its fourth side. Hardware (VDP1 manual, Gouraud shading; Mednafen Gourauder): the colour is interpolated along
	// the edges and along each drawn line for every pixel, transparent or not, on every side of a polyline.
	bool gouraud_mame_table = true;
	// vdp1_fill_quad / vdp1_draw_line: quads are filled by walking two edges a scanline at a time with 16.16 steps
	// (texels interpolated along screen scanlines), and lines are degenerate quads (one pixel per scanline, so
	// shallow lines come out dotted). Hardware (VDP1 manual, distorted sprite / polygon drawing; Mednafen
	// EdgeStepper + DrawLine): a quad is drawn as dmax+1 lines from points stepped along edge A-D to points stepped
	// along edge B-C, each line Bresenham with an extra pixel on every diagonal step (no holes), texture rows
	// following the lines; lines are continuous; a line leaving the clip area after entering it stops there.
	// Off: the whole VDP1 drawing path is the hardware one, which also does every other VDP1 item below the
	// hardware's way (end codes per line, Gouraud per pixel, user and system clip, colour bank OR, high-speed shrink,
	// 8-bit bytes, MSB on, polygons drawn unless the texel read from the end of VRAM says transparent as Mednafen
	// models it); the other VDP1 flags then only matter with this one on, each switching its item inside MAME's walk.
	bool quad_edge_walk = true;
	// vdp1_fill_quad: a quad whose lowest line lies on the clip's top line is not drawn ("limy <= min_y").
	// Hardware: that line is drawn.
	bool quad_bottom_on_clip_top_dropped = true;
	// drawpixel_generic: in the 64- and 128-colour bank modes MAME adds the whole texel byte to the bank, so texel
	// bits 6-7 (bit 7) spill into the colour bank. Hardware (VDP1 manual, colour modes; Mednafen TexFetch): the
	// texel is masked to 6 (7) bits and ORed with the bank.
	bool colour_bank_adds_texel = true;
	// drawpixel_generic and the sprite commands: the high-speed shrink bit (PMOD bit 12) is ignored. Hardware (VDP1
	// manual, HSS; Mednafen SetupDrawLine): when a line is shorter than its texels, only even (or, with FBCR EOS,
	// odd) texels are read, and end codes don't end the line.
	bool high_speed_shrink_ignored = true;
	// vdp1_clear_framebuffer / drawpixel_*: in the 8-bit framebuffer modes (TVM bit 0) MAME keeps 16-bit pixels:
	// it stores the colour's upper bits, applies Gouraud and the half-luminance/half-transparency/shadow modes, and
	// erases every pixel with the whole EWDR word. Hardware (VDP1 manual, 8-bit frame buffer; Mednafen PlotPixel):
	// a pixel is one byte, no colour calculation happens, MSB-on sets bit 7 of even pixels only, and the erase
	// writes EWDR's upper byte to even pixels and its lower byte to odd ones.
	bool vdp1_8bpp_as_16bpp = true;
	// drawpixel_generic: with MSB on (PMOD bit 15) MAME writes the colour with its MSB set. Hardware (VDP1 manual, MSB
	// on; Mednafen PlotPixel): only the MSB of the pixel already there is set (in 8-bit mode, bit 7 of the even pixel).
	bool msb_on_writes_colour = true;

	// ---- VDP2 (vdp2_draw.cpp)
	// screen_update_vdp2: layers are painted back to front one after another (NBG3, NBG2, NBG1, NBG0, RBG0, sprites
	// for each priority 1-7), colour calculation blending with whatever is already painted; special priority,
	// special colour calculation, per-dot CC by CRAM MSB, colour calculation windows, extended colour calculation
	// and the CC ratio mode are ignored, and colour offset is applied to each layer before blending. Hardware (VDP2
	// manual, priority / colour calculation / colour offset; Mednafen MixIt): per pixel the top layer by priority
	// (ties: sprite > RBG0 > NBG0 > NBG1 > NBG2 > NBG3) is mixed with the one below it if its colour calculation is
	// on, then the top layer's colour offset is applied, then sprite shadow.
	bool painter_order = true;
	// vdp2_draw_basic_tilemap: zoomed NBGs are drawn tile by tile, each tile's screen width rounded separately and
	// its texels stepped from the tile's own left edge, and the fractional scroll (SCXDN/SCYDN) ignored. Hardware
	// (VDP2 manual, coordinate increment; Mednafen DrawNBG): one coordinate per pixel, scroll plus x times the
	// increment, fraction included. (Above scale 1 the continuous coordinate is always used.)
	bool nbg_tile_by_tile = true;
	// vdp2_copy_roz_bitmap: the rotation plane is pre-drawn into a bitmap and any pixel whose colour is pure black
	// counts as transparent. Hardware: transparency comes from the dot (code 0), black is opaque.
	bool roz_black_transparent = true;
	// vdp2_draw_rotation_screen / vdp2_vram_w (RBG0_cache_data): MAME caches the pre-drawn rotation plane and
	// redraws it only when VRAM in the map/tile range it drew from is written or the layer setup changes, so a CRAM
	// (palette) change alone leaves the plane in the old colours. The renderer keeps the same cache, taking a change
	// between two packets' VRAM in those ranges as a write. Hardware: the plane always shows the current CRAM.
	bool roz_plane_cache = true;
	// vdp2_copy_roz_bitmap / vdp2_draw_RBG0: with a coefficient read per line, a line whose coefficient has the MSB
	// set is skipped (so what is below shows, even in parameter mode 2); with per-dot coefficients the rotation
	// window is not applied; mode 2 draws parameter B then A over it; colour calculation is always an alpha blend.
	// Hardware (VDP2 manual, coefficient table / rotation parameter mode; Mednafen DrawRBG): an MSB-set coefficient
	// makes those dots transparent, except in mode 2 where those dots use parameter B instead; windows always
	// apply; CCMD selects add or ratio.
	bool roz_coefficient_quirks = true;
	// vdp2_compute_color_offset / vdp2_fade_effects: colour offset B subtracts (0xff - value) for negative values
	// where offset A subtracts (0x100 - value), so B is one too bright. Hardware (VDP2 manual, colour offset: 9-bit
	// two's complement): both alike.
	bool offset_b_off_by_one = true;
	// draw_sprites: sprite shadows halve whatever is painted below whatever its layer, a shadow-coded dot with
	// shadows off draws nothing, and the MSB shadow handling is the guesswork marked in MAME's comments. Hardware
	// (VDP2 manual, shadow; Mednafen DrawSpriteData / MixIt): a normal-shadow dot halves the layer below it only if
	// that layer's SDCTL shadow bit is set; with types 2-7 an MSB-set dot is a self-shadow (halves itself) or, with
	// TPSDSL, a transparent shadow.
	bool sprite_shadow_halves_painted = true;
	// vdp2_check_tilemap_with_linescroll: line scroll uses only the integer part of the table value, and vertical
	// line scroll subtracts line x increment. Hardware (VDP2 manual, line scroll table): the fraction counts.
	bool linescroll_integer_only = true;
};

} // namespace stv
