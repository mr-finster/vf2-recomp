// The records the GPU renderer hands its shaders, shared word for word by the C++ side (gpu_vdp1.*, gpu_vdp2.*,
// gpu_render.cpp) and the GLSL kernels (shaders/*.comp). Ours. Every member is a 32-bit int, uint or float, so the C++
// layout and GLSL's std430 layout are the same; the C++ side includes this inside its namespace with `uint` and `int`
// meaning 32-bit integers.
#ifndef STV_GPU_SHARED_H
#define STV_GPU_SHARED_H

// ---------------------------------------------------------------- the MAME quirks (mame_quirks.h), one bit each

#define Q_POLY_COLOUR0_TRANSPARENT 0x00001u
#define Q_USER_CLIP_REPLACES_SYSTEM 0x00002u
#define Q_END_CODE_SKIPS_TEXEL 0x00004u
#define Q_GOURAUD_MAME_TABLE 0x00008u
#define Q_QUAD_EDGE_WALK 0x00010u
#define Q_QUAD_BOTTOM_DROPPED 0x00020u
#define Q_COLOUR_BANK_ADDS_TEXEL 0x00040u
#define Q_HSS_IGNORED 0x00080u
#define Q_VDP1_8BPP_AS_16BPP 0x00100u
#define Q_MSB_ON_WRITES_COLOUR 0x00200u
#define Q_PAINTER_ORDER 0x00400u
#define Q_NBG_TILE_BY_TILE 0x00800u
#define Q_ROZ_BLACK_TRANSPARENT 0x01000u
#define Q_ROZ_PLANE_CACHE 0x02000u
#define Q_ROZ_COEFFICIENT_QUIRKS 0x04000u
#define Q_OFFSET_B_OFF_BY_ONE 0x08000u
#define Q_SPRITE_SHADOW_HALVES_PAINTED 0x10000u
#define Q_LINESCROLL_INTEGER_ONLY 0x20000u

// ---------------------------------------------------------------- VDP1
//
// The framebuffers are words, one a fine pixel: the pixel in bits 0-15 and, above it, the serial number of the
// drawing unit that wrote it. Units of a command list are numbered in the order the CPU renderer draws them (command
// by command; within a command, MAME's rows top to bottom or the hardware's lines from A-D to B-C), so an atomic
// maximum keeps exactly the pixel the last unit wrote, whichever thread gets there first. An erase writes serial 0.

#define V1K_SPRITE 0u          // MAME: a normal sprite's rows (vdp1_draw's normal_sprite)
#define V1K_QUAD 1u            // MAME: rows between two edges (quad: sprites, polygons, lines)
#define V1K_HWQUAD 2u          // hardware: dmax+1 lines from edge A-D to edge B-C (hw_quad)
#define V1K_HWLINE 3u          // hardware: one line (line commands and polyline sides)
#define V1K_P3D 4u             // either path: a command with its 3D known (vdp1_cmd3d), drawn a fine row a unit from
                               // its unrounded corners, perspective-correct (its v1p3d record: prim.line0)

// prim flags
#define V1F_ISPOLY 0x0001u     // MAME: a polygon / polyline / line (colour from the command)
#define V1F_PLAIN_POLY 0x0002u // MAME: written as it is (plain_poly)
#define V1F_USER_OUTSIDE 0x0004u
#define V1F_SHADE_SET 0x0008u  // MAME Gouraud: it sets rows shade_y0 .. of the table (entries from shade0 on)
#define V1F_TEXTURED 0x0010u   // hardware
#define V1F_OPAQUE 0x0020u     // hardware: polygon_opaque
#define V1F_AA 0x0040u         // hardware: the extra pixel on diagonal steps
#define V1F_HINV 0x0080u       // hardware: texture flipped across
#define V1F_CUTS 0x0100u       // 3D: end codes cut its texture rows (cuts from prim.cut0, a texture row each)
#define V1F_SHARP 0x0200u      // 3D, hardware path: its texels' edges anti-aliased (aux word, below)
#define V1F_EDGE 0x0400u       // 3D, hardware path: its outer edges anti-aliased (aux word, below)
#define V1F_SOFT_SHADOW 0x0800u // hardware path, 8-bit framebuffer: a shadow (a flat silhouette in one colour, below),
                               // its pixels marked with bit 8 of the framebuffer word, which an 8-bit pixel leaves free
#define V1F_LIT 0x1000u        // 3D, hardware path, 8-bit framebuffer: lit (Lighting, below)

// Shadows, Smooth (VF1 Recomp's Display > Shadows: Smooth, above 1x): VF Remix and VF Kids draw a fighter's shadow as
// flattened discs on the floor, distorted sprites in a 16-colour bank whose texels are all see-through or one colour,
// first in the list (the fighters drawn over them). VDP2 shows that colour, black, solid. Marked (V1F_SOFT_SHADOW),
// such a dot instead halves what is under it once (a VDP2 normal shadow, whatever SDCTL says) when its colour is
// black: discs over discs are one word, so the floor is halved once, and a fighter drawn over them is left alone. A
// disc the game draws after a fighter's polygon (now and then: one on a fighter's arm, black there in the arcade's
// picture) leaves the pixels that polygon drew: such discs get a dispatch of their own, after it.

// Lighting (gpu_render.h, set_lighting; above 1x): a lit 3D command (V1F_LIT) carries its brightness at its corners as
// its first Gouraud plane (64 = 1.0), perspective-correct across it, and writes it with each pixel in bits 9-15 of the
// (8-bit) framebuffer's word (1-127: up to 1.98). VDP2 multiplies the dot's colour by it before anything else is done
// with the colour (colour calculation, shadows, the post pass's blends); 0, the word of anything else, leaves it be.
// A lit command its 3D can't draw (a sliver: drawn as VDP1 does) carries one brightness for all of it in pad1.

// A 3D primitive's pixel can ask VDP2 to blend it with the picture's neighbouring dots, after the composition (VDP1's
// pixels are palette words: the colours are VDP2's): anti-aliased nearest ("sharp", V1F_SHARP: across a texel edge,
// the neighbouring texel being in the next dot) and edge anti-aliasing (V1F_EDGE: across the polygon's outer edge).
// The aux word beside each framebuffer word carries the drawing unit's serial (as the framebuffer word, so VDP2 can
// tell it belongs to the pixel that won) and four 4-bit weights, fifteenths, toward the dots left,
// right, above and below. Erases leave it be (serial 0 never matches); renumbering (erase mode 3) keeps the ones that
// matched, at serial 1, and clears the rest.
#define V1A_L(a) (((a) >> 12) & 0xfu)
#define V1A_R(a) (((a) >> 8) & 0xfu)
#define V1A_U(a) (((a) >> 4) & 0xfu)
#define V1A_D(a) ((a) & 0xfu)

// rows y0 .. y0+rows-1 of a MAME primitive: span() ends as handed to it (first, second) at row y0, and their steps
// a row (16.16, wrapping)
struct v1seg
{
	int y0, rows;
	int x1, u1, v1, x2, u2, v2;
	int dx1, du1, dv1, dx2, du2, dv2;
};

struct v1prim
{
	uint kind, flags, unit0, units;       // units: MAME rows, hardware lines, in the list's numbering
	uint ctrl, pmod, colr, pattern;       // the command's words; pattern: MAME's texture byte address
	int xsize, ysize, dir, local;         // texture size; DIR bits
	int clip_x0, clip_x1, clip_y0, clip_y1;   // MAME: the clip in fine pixels. Hardware: the system clip.
	int user_x0, user_x1, user_y0, user_y1;   // the user clip, fine
	int spr_x, spr_y, spr_x0, spr_x1;     // MAME normal sprite: its fine origin and drawn columns
	int spr_y0, seg0, nseg, shade0;       // MAME: first drawn row (sprite), its segments, its Gouraud entries
	int shade_y0, shade_n, first_row, cut0;   // MAME: the table rows it sets; its first drawn row; 3D: its first cut
	// hardware (hw_state and hw_quad)
	uint hmode;                           // hw bits, see V1H_*
	int cm, tex_base, cb_or;
	uint clut[8];                         // mode 1's 16 colours, two a word
	int px[4], py[4];                     // fine vertices (quads: after hw_corners); lines: the two ends in 0, 1
	uint pg[4];                           // Gouraud colours of the vertices
	int dmax, w, ht, tv0;
	int tv1, stride_w, brush, line0;      // line0: its first line record (hardware quads), its v1p3d (3D)
	uint lanes, thread0, pad1, pad2;      // hardware path: threads a unit (3D rows: a stretch of columns each), and
	                                      // the first of its threads in the list's numbering
};
#define V1_LANE 64                        // a 3D row's columns a thread (hardware path)

// a 3D primitive (V1K_P3D): positions in fine pixels from the origin (corner A), pixel centres at x + 0.5. Its outer
// edges are pushed out half a native pixel, as VDP1 draws a polygon's edge pixels whole. Each of its two triangles
// (A-B-C, A-C-D) carries 1/w, u/w, v/w and the three Gouraud channels / w as planes, which screen space keeps linear.
struct v1p3d
{
	float ox, oy, x0, x1;                 // the origin; the columns it may draw (fine, the clips and the framebuffer)
	float ex[4], ey[4], e0[4];            // edge i (corner i to i+1): inside where ex x + ey y + e0 >= 0
	float dx, dy, d0, pad;                // the diagonal A-C: >= 0 on A-B-C's side
	float q[36];                          // triangle t, quantity k: q[t * 18 + k * 3 + 0..2] = d/dx, d/dy, at the origin
};

#define V1H_ECD 0x0001u
#define V1H_SPD 0x0002u
#define V1H_MESH 0x0004u
#define V1H_MSB_ON 0x0008u
#define V1H_GOURAUD 0x0010u
#define V1H_HALF_FG 0x0020u
#define V1H_HALF_BG 0x0040u
#define V1H_USER_EN 0x0080u
#define V1H_USER_OUTSIDE 0x0100u
#define V1H_HSS 0x0200u
#define V1H_PCD 0x0400u

// one line of a hardware quad, as hw_quad's edge steppers give it: its ends and the texture row's start
struct v1line
{
	int ax, ay, bx, by;
	uint ag, bg;
	int tex_base, pad;
};

// MAME's Gouraud table entry for one row (x in 16.16, colours in 16.16): as a primitive's shading sets it, and the
// table itself (one entry a fine row, kept on the GPU from list to list as vdp1_draw keeps m_shade)
struct v1shade
{
	int x0, b0, g0, r0, db, dg, dr, pad;
};

// what a dispatch over a range of units needs (a uniform block)
struct v1params
{
	int n, wide, stride, lines;           // scale, n-1, the fine framebuffer's line length and count
	int xlim, ylim, bpp8, eos;
	uint quirks, prim0, prim1, unit0;     // the primitives [prim0, prim1) and their units from unit0
	int xoff, cap, hw, thread0;           // widescreen: x 0 is stored xoff fine dots into each line (cap native);
	                                      // hw: the hardware's path (the 3D end-code pass); thread0: the first thread
	                                      // of the dispatch, threads: how many (hardware path: lanes)
	uint units, serial0, serial_mode, threads; // serial0: the serial of unit0; serial_mode 1: one thread does them in
	                                      // order; 2 (MAME, lists with Gouraud): a thread a row walks them all
};

// erase and renumbering
struct v1erase
{
	int sx, sy, ex, ey;
	int wrap_x, wrap_y, n, split;
	int xoff, cap, stride, pad0;          // widescreen: the margin left of x 0 (fine, native), the line length
	uint ewdr, cells, mode, pad;          // mode 0: erase; 1: clear the serials of `cells` words; 2: zero them;
	                                      // 3: as 1 with the aux words (serials to 1, those not matching cleared)
};

// ---------------------------------------------------------------- VDP2

// one tile layer (vdp2_draw's tile_layer, with prepare's derived values)
struct v2layer
{
	int name, enabled, opaque, blend;
	int alpha, cc, depth, tile_size;
	int bitmap, map_count, pnd, cnsm;
	int splt, spcn, plane_size, caos;
	int fade, pal_fade, incy, fracy;
	uint win;                             // window_ctl: logic in bit 0, en 1-3, area 4-6
	int prio, ratio, priomode;
	int ccmode, sfcode, flags;
	uint pattern_bits;
	int pgtiles, pgsize_dwords, mapw, maph;
	int mptiles_x, mptiles_y, plsize_bytes, lines;   // lines: its per-line scroll table in the line buffer
	int hud, rc_base, rc_span, cc_base;   // hud, widescreen: kept to the 4:3 middle. rc: its dots at the arcade's
	                                      // resolution (the row cache, in the plane buffer from word rc_base, a native
	                                      // line each: its first map column, then rc_span dots from it; 0: none).
	                                      // cc: its dots a fine column and native line (the column cache, from word
	                                      // cc_base: two lines of out_w a native line, its first fine line's and its
	                                      // last's; 0: none)
	int sm_base, sm_u0, sm_v0, sm_w;      // the background filter (Smooth, as VF2 Recomp's): the layer's map softened, in
	int sm_h, cc_w, sm_pad1, sm_pad2;     // the plane buffer from word sm_base, sm_w x sm_h map dots from (sm_u0, sm_v0)
	                                      // (wrapping with the map); 0: none. cc_w: the column cache's line, out_w, or the
	                                      // native width (ml + width + mr) when every line steps whole map dots from a
	                                      // whole one (a fine dot's dot is then its native dot's)
	int base[16];
};

// one rotation parameter as drawn (vdp2_draw's rot_layer); its tile layer is v2frame's layer[4 + its index]
struct v2rot
{
	int rp, rotated, mode3, prx;
	int pry, clipxmask, clipymask, use_coeff;
	int coeff_mode, coeff_size, coeff_offset, coeff_cram;
	int dx, dy, xp, yp;
	int blend, plane, win_x0, win_x1;     // plane: the pre-drawn plane's first word in the plane buffer, or -1
	int win_y0, win_y1, skip, fallback;
	uint roz_win, rp_win;
	int dkax, kstep_lo, kstep_hi, rows;   // kstep: per-dot coefficient step a fine dot (64-bit); rows: its per-fine-line states
	int fp, ss, pad1, pad2;               // ss: the floor as one plane, each dot the mean of the plane under it (rot_box);
	                                      // anti-aliased nearest: its footprints (plane buffer word fp: two a fine line,
	                                      // the plane's dots across a picture dot along x and along y, 16.16; 0: none)
};

// a rotation parameter's state on one fine line (rot_begin), in the line buffer
struct v2rotline
{
	int line_off, xsp, ysp, kx;
	int ky, xp, kline, xs;
	int ys, dxs, dys, per_dot;
	int sx64_lo, sx64_hi, sy64_lo, sy64_hi;
};

struct v2sprite
{
	int prio[8], ccr[8];
	int type, colormask, pshift, pmask;
	int cshift, cmask, shadow, offset_pal;
	int color_mode, interlace_fb, double_x, fb_which;
	uint win;
	int fb_stride, fb_lines, fb_cap;      // the displayed framebuffer's fine line length and count; its margin (native)
	int soft_shadow;                      // 1: Shadows Smooth (V1F_SOFT_SHADOW): bit 8 of the (8-bit) framebuffer's word
	                                      // taken off the dot, and a marked black dot halves what is under it
	int lit;                              // 1: Lighting (V1F_LIT): bits 9-15 of the (8-bit) framebuffer's word taken off
	                                      // the dot, its colour multiplied by them / 64
};

struct v2frame
{
	int n, width, height, out_w;          // out_w: (ml + width + mr) * n
	int out_h, ml, lsmd, hres;            // ml, mr: widescreen, native dots drawn left of 0 and right of width-1
	int hw_mix, disp, rbg1, nrot;
	uint quirks, track_owner, wl, back;   // wl: windows' per-line table; back: back screen / line colour table
	int prin[4];
	int r0pri, hstep_lo, hstep_hi, sharp; // bit 0: anti-aliased nearest on the rotation planes; bit 1: the blends VDP1's
	                                      // 3D asks for (aux words, the post pass)
	int fb_word0, debug, mr, aux_cells;   // aux_cells: the aux words there are (beside fb words 0 .. aux_cells - 1)
	// widescreen wings (vdp2_draw.cpp, "widescreen wings"): the kept layers that are shown (layer numbers, nhud of
	// them, NBG3 first), and the per-line scratch: wtotal fine dots of the panel's edge region, wstride of wing
	int nhud, wtotal, wdet, wstride;
	int hud_k[4];     // (fb_word0: the displayed framebuffer's first word in its buffer; debug: tests)
	v2layer layer[6];                     // NBG0-3, then the rotation parameters' tile layers
	v2rot rot[2];
	v2sprite spr;
};

// a wing plan (one a fine line and side, in the plan buffer): on, the panel's kept layer (index into hud_k, or -1),
// layer (its dots carry on), period (fine dots of a repeating edge pattern), the layer's own edge colour, the plan
// whose pattern this one uses, the composed edge's channel sums and dot count
#define V2_WP_WORDS 12
#define WP_ON 0
#define WP_BEST 1
#define WP_LAYER 2
#define WP_PERIOD 3
#define WP_LAYER_EDGE 4
#define WP_SRC 5
#define WP_R 6
#define WP_G 7
#define WP_B 8
#define WP_CNT 9
#define WP_FLAT 10

// per native line in the windows table: W0 and W1's spans, and whether the line is inside each
#define V2_WL_WORDS 5
// per native line in the back table: back colour with offset, without, line colour
#define V2_BACK_WORDS 3
// per native line in a layer's scroll table: sx, sy, ix, mx (x16 masked to the map), my (y16 masked), then MAME's
// tile walk for the line (tiles_mame at scale 1): skip, tsx, dx0, first_c, ty, suby, hy, ky, incy; then the 16.32 map
// step a fine dot, low and high words (tiles_fine's (incx << 16) / n)
#define V2_LS_WORDS 16

#endif
