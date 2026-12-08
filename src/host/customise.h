// Game > Customize: a screen of its own (VF4 Recomp's customise.h, by way of VF1 Recomp's port: one family,
// docs/CUSTOMIZE-FAMILY.md in the private repo), the fighter's look on the left (the fighter, the profile and its
// looks, a category, its list or colour chips) and the fighter on the right, live (customise_preview.h, drawn by the
// host into the box with id "picture"). assets/ui/customise.rcss lays it out. VF2's looks are fighter_look::Look
// (looks.h): head, upper body (torso, arms, hands), lower body (hips, legs, feet, the fitted skeleton), colours (skin,
// main colour, costume colours, details, hair) and moves (a preset, then a row each: the stance, eight kinds of moves,
// the win pose, the voice).
#pragma once
#include "menu.h"
#include "looks.h"
#include "../machine/model2a.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace customise {

// The picture's own camera distance (VF4's units, as look_preview's pilot scales them): nearer than this, the 3D camera
// stays here and the picture's enlarged instead, so a close view keeps the head and the shoes there to be seen; from
// this far there's room over the tallest head for the head views to put every fighter's eyes at one height (VF4
// Recomp's 3.6)
inline constexpr float PICTURE_AT = 3.6f;
// The point the preview's camera puts at the box's middle: a fighter's middle, this far over their lowest model (their
// ankles: look_preview's pilot's LOOK_UP), and the view's height: VF4's 45 degrees, tan 22.5 either side (the pilot's
// distance scaled to VF2's own view's so)
inline constexpr float MIDDLE = 0.58f, HALF_VIEW = 0.41421356f;

struct Host
{
	game_menu &menu;
	looks::Book &book;                                             // (the profiles' looks: the one edited, chosen on the screen)
	std::function<void()> changed;                                // a look changed: saved, and the game's
	std::function<void(int fighter, int costume, int side, const looks::Look &look)> show;   // what the picture's to show (side: 1 as player 2)
	std::function<int()> status;                                  // the picture: 0 none yet, 1 loading, 2 showing, 3 none to be had
	std::function<void(SDL_Renderer *, const SDL_FRect &)> picture;
	// the picture's camera (customise_preview.h): nearer than PICTURE_AT the 3D camera stays there and the picture's
	// enlarged PICTURE_AT / distance; height: the point of the picture at the box's middle, 0 its top, 1 its foot
	std::function<void(float yaw, float distance, float height)> camera;
	std::function<float()> shown;    // the part of the picture's height the box shows, unenlarged
	std::function<float()> middle;   // where the fighter's middle (MIDDLE over their ankles) is in the picture, 0 its top, 1 its foot
	// The picture demonstrating a moves row (look_preview::demo's script, the look shown doing it over and over; opponent:
	// the other fighter drawn, for throws and the floor's), "" the showroom again
	std::function<void(const std::string &script, bool opponent)> demo;
	// A recording: each picture this many seconds (the camera's keys turn it by the pictures, not the clock); 0 the clock
	float paced_dt = 0;
	// What would refuse a look on a fighter in a costume (model2a::check_look: arms of another size than the torso's
	// frame, textures with no room): the rows that would make it dimmed, with the reason. None: nothing refused
	std::function<model2a::look_fit(const looks::Look &look, int fighter, int costume)> fit;
	// A record's costume colours, as a swatch (the main colour's brightest: model2a::outfit_colour), 0x00RRGGBB; -1 none
	std::function<int32_t(int record)> swatch;
	// the stage behind the fighter (the game's stage numbers; empty: none to choose), the one shown, and a change to it
	std::vector<int> stages;
	int stage = 0;
	std::function<void(int stage)> stage_changed;
	std::function<std::string(int stage)> stage_name;
};

// The screen (a page to push: menu.push(customise::page(host)))
menu_page page(Host &host);

// A pasted share code's or looks.ini's look made to fit: the parts the game would refuse on this fighter in this
// costume (fit: model2a::check_look's) taken off, one at a time, the one whose loss fits it (or comes nearest) first,
// till nothing's refused; the number taken off (0: it fitted as it was)
int drop_refused(looks::Look &look, int fighter, int costume, const std::function<model2a::look_fit(const looks::Look &, int, int)> &fit);

// A fighter's name as the game's own screens print it ("Akira Yuki"), by number (0-10)
const char *fighter_name(int fighter);

// (tests: the category and tab shown, the fighter and costume, so a screen can be pictured at each)
void test_show(int fighter, int category, int tab, int costume = 0);
// Tests: the clipboard Copy and Paste use (the user's left alone), and what's on it
void test_clipboard(const std::string &text);
std::string test_clipboard();
// Tests: the moves row whose move list is open (0 the stance, 1 the punches, ...), -1 none
int test_listing();
// Tests: the Moves slot whose picker is open (fighter_look's slot), -1 none
int test_picking();
// Tests: the Moves slot selected (its line), and the fighter whose moves the open picker lists
int test_slot();
int test_pick_who();
int test_fighter();   // (tests: the fighter shown)

} // namespace customise
