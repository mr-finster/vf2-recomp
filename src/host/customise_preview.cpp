// Game > Customize's preview for the screen (customise_preview.h)
#include "customise_preview.h"
#include "look_preview.h"
#include "../machine/parallel.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>

namespace customise_preview {

struct Preview::Impl
{
	std::thread th;
	std::mutex mx;
	std::condition_variable cv;
	bool quit = false, held = false;
	const romset::result *roms = nullptr;   // (the game's: copied by the thread for its board)
	// (asked for: the newest look, the stage, the camera, the shape)
	uint64_t gen = 0, shown = 0;
	int fighter = 0, costume = 0, side = 0, stage = 0;
	looks::Look look;
	float yaw = look_preview::YAW, distance = look_preview::DISTANCE, height = 0, ax = 0, ay = 0, aspect = 16.0f / 9;
	float zoom = 1, zx = 0.5f, zy = 0.5f;
	int scale = 2, average = 1;
	bool edge_aa = false, backdrop_filter = false;
	bool shape_new = true;
	std::string demo;
	bool demo_opponent = false;
	bool paced = false;
	int ticks = 0;
	// (made: the newest picture)
	std::vector<uint32_t> px;
	int w = 0, h = 0;
	uint64_t seq = 0;
	double change_ms = 0;
	int change_frames = 0;
	bool replayed = false;
	double step_ms = 0;   // (a showroom picture's time at this shape, of late; step_n: how many it's from, the first left out)
	int step_n = 0;
};

Preview::Preview() : d(std::make_unique<Impl>()) {}

Preview::~Preview()
{
	{
		std::lock_guard<std::mutex> lk(d->mx);
		d->quit = true;
	}
	d->cv.notify_all();
	if (d->th.joinable()) d->th.join();
}

void Preview::open(const romset::result &roms)
{
	if (d->th.joinable()) return;
	d->roms = &roms;
	state_ = State::booting;
	d->th = std::thread([this] { run(); });
}

uint64_t Preview::want(int fighter, int costume, const looks::Look &look, int side)
{
	std::lock_guard<std::mutex> lk(d->mx);
	d->fighter = fighter;
	d->costume = costume;
	d->side = side & 1;
	d->look = look;
	d->cv.notify_all();
	return ++d->gen;
}

uint64_t Preview::stage(int number)
{
	std::lock_guard<std::mutex> lk(d->mx);
	d->stage = number;
	d->cv.notify_all();
	return ++d->gen;
}

void Preview::camera(float yaw, float distance, float height)
{
	std::lock_guard<std::mutex> lk(d->mx);
	d->yaw = yaw, d->distance = distance, d->height = height;
}

void Preview::across(float x, float y)
{
	std::lock_guard<std::mutex> lk(d->mx);
	d->ax = x, d->ay = y;
}

void Preview::shape(float aspect, int scale, int average, bool edge_aa, bool backdrop_filter)
{
	std::lock_guard<std::mutex> lk(d->mx);
	scale = std::clamp(scale, 1, 8), average = std::clamp(average, 1, 8 / scale);
	if (aspect == d->aspect && scale == d->scale && average == d->average && edge_aa == d->edge_aa && backdrop_filter == d->backdrop_filter) return;
	d->aspect = aspect, d->scale = scale, d->average = average, d->edge_aa = edge_aa, d->backdrop_filter = backdrop_filter, d->shape_new = true;
	d->step_ms = 0, d->step_n = 0;
}

void Preview::zoom(float z, float x, float y)
{
	std::lock_guard<std::mutex> lk(d->mx);
	d->zoom = std::max(z, 1.0f), d->zx = x, d->zy = y;
}

bool Preview::picture(std::vector<uint32_t> &px, int &w, int &h, uint64_t &seq)
{
	std::lock_guard<std::mutex> lk(d->mx);
	if (d->seq == seq || d->px.empty()) return false;
	px.swap(d->px);   // (handed over, not copied; the caller's last one taken back for a later picture: nothing allocated or cleared a picture)
	w = d->w, h = d->h, seq = d->seq;
	return true;
}

void Preview::demo(const std::string &script, bool opponent)
{
	std::lock_guard<std::mutex> lk(d->mx);
	d->demo = script, d->demo_opponent = opponent;
}

void Preview::paced(bool on) { std::lock_guard<std::mutex> lk(d->mx); d->paced = on; d->cv.notify_all(); }
void Preview::tick(int frames)
{
	{
		std::lock_guard<std::mutex> lk(d->mx);
		d->ticks += frames;
	}
	d->cv.notify_all();
}

void Preview::hold(bool on)
{
	{
		std::lock_guard<std::mutex> lk(d->mx);
		d->held = on;
	}
	d->cv.notify_all();
}

double Preview::step_ms() const { std::lock_guard<std::mutex> lk(d->mx); return d->step_n > 8 ? d->step_ms : 0; }
double Preview::last_change_ms() const { std::lock_guard<std::mutex> lk(d->mx); return d->change_ms; }
int Preview::last_change_frames() const { std::lock_guard<std::mutex> lk(d->mx); return d->change_frames; }
bool Preview::last_change_replayed() const { std::lock_guard<std::mutex> lk(d->mx); return d->replayed; }
uint64_t Preview::shown() const { std::lock_guard<std::mutex> lk(d->mx); return d->shown; }

// The thread: the board loaded, then (once a look's asked for) the showroom started; each newer request shown (the
// screen's spinner meanwhile), else a frame of the showroom at the arcade's pace, its picture handed over
void Preview::run()
{
	using clock_ = std::chrono::steady_clock;
	auto pv = std::make_unique<look_preview>(romset::result(*d->roms));
	if (!pv->ok()) { state_ = State::failed; return; }
	pv->stop_if([this] { std::lock_guard<std::mutex> lk(d->mx); return d->quit; });   // (its boot and replays end at once when asked to quit)
	int average = 1;   // (antialiasing 2x, 3x: the picture drawn that much larger, averaged down here as the match's is)
	std::vector<uint32_t> made;
	auto hand_over = [&](int w, int h) {
		std::lock_guard<std::mutex> lk(d->mx);
		d->w = w, d->h = h;
		d->px.swap(made);
		d->seq++;
	};
	auto publish = [&](const bitmap_rgb32 &b) {
		const int a = average, w = b.width() / a, h = b.height() / a;
		made.resize(size_t(w) * size_t(h));
		if (a == 1)
			std::memcpy(made.data(), b.data(), made.size() * sizeof(uint32_t));
		else   // (averaged down on every core, as the picture's drawn: one core's took as long as a small picture's drawing)
			parallel_rows(h, [&](int y0, int y1) {
				for (int y = y0; y < y1; y++)
					for (int x = 0; x < w; x++) {
						uint32_t r = 0, g = 0, bl = 0;
						for (int j = 0; j < a; j++) {
							const uint32_t *s = &b.pix(y * a + j, x * a);
							for (int i = 0; i < a; i++) r += s[i] >> 16 & 255, g += s[i] >> 8 & 255, bl += s[i] & 255;
						}
						const uint32_t n = uint32_t(a * a);
						made[size_t(y) * size_t(w) + size_t(x)] = (r + n / 2) / n << 16 | (g + n / 2) / n << 8 | (bl + n / 2) / n;
					}
			});
		hand_over(w, h);
	};
	bool started = false;
	auto next = clock_::now();
	for (;;) {
		uint64_t g;
		int f, c, sd, st;
		looks::Look l;
		float yaw, dist, height, ax, ay, aspect, zoom, zx, zy;
		int scale, avg;
		bool edge_aa, bd_filter;
		uint64_t shown;
		bool reshape, demo_opponent;
		std::string demo;
		{
			std::unique_lock<std::mutex> lk(d->mx);
			d->cv.wait(lk, [&] { return d->quit || (!d->held && d->gen > 0); });
			if (d->quit) return;
			g = d->gen, f = d->fighter, c = d->costume, sd = d->side, st = d->stage, l = d->look;
			yaw = d->yaw, dist = d->distance, height = d->height, ax = d->ax, ay = d->ay;
			aspect = d->aspect, scale = d->scale, shown = d->shown;
			avg = d->average, edge_aa = d->edge_aa, bd_filter = d->backdrop_filter;
			zoom = d->zoom, zx = d->zx, zy = d->zy;
			reshape = d->shape_new;
			d->shape_new = false;
			if (reshape) d->step_ms = 0, d->step_n = 0;   // (a picture's time: this shape's from here)
			demo = d->demo, demo_opponent = d->demo_opponent;
		}
		if (reshape) {   // (the window's shape: the board's widescreen; the match's render settings)
			pv->board().set_aspect(aspect);
			// (the stage whole from every side: the game draws a stage's scenery by its own camera's heading, and the
			// preview's looks from anywhere round the fighter. set_aspect leaves that on for a 4:3 picture: in a 4:3 window
			// the default view had the floor and the far trees only, the towers behind the fighter gone)
			pv->board().set_scenery_culling(2);
			pv->board().set_render_scale(scale * avg);
			pv->board().set_edge_aa(edge_aa);
			pv->board().set_backdrop_filter(bd_filter);
			average = avg;
		}
		pv->board().set_view_zoom(zoom, zx * float(pv->board().width()), zy * float(model2a::HEIGHT));
		pv->camera(yaw, dist, height);
		pv->across(ax, ay);
		pv->set_stage(st);
		pv->set_side(sd);
		if (started) pv->demo(demo, demo_opponent);
		if (!started || g != shown) {
			state_ = started ? State::loading : State::booting;
			const auto t0 = clock_::now();
			look_preview::timing t;
			if (!started) started = pv->start(f, c, l), t.replayed = true;
			else t = pv->show(f, c, l);
			if (pv->stopped()) return;   // (quitting: no picture made, nothing said)
			if (!started) { state_ = State::failed; return; }
			{
				std::lock_guard<std::mutex> lk(d->mx);
				d->shown = g;
				d->change_ms = std::chrono::duration<double, std::milli>(clock_::now() - t0).count();
				d->change_frames = t.complete_frame;
				d->replayed = t.replayed;
			}
			publish(pv->picture());
			state_ = State::showing;
			next = clock_::now();
			continue;
		}
		// the showroom's next frame, at the arcade's pace (57.5 a second), or paced: one a tick
		bool paced_now;
		{
			std::unique_lock<std::mutex> lk(d->mx);
			paced_now = d->paced;
			if (paced_now) {
				d->cv.wait(lk, [&] { return d->quit || d->ticks > 0 || d->gen != g; });
				if (d->quit) return;
				if (d->ticks <= 0) continue;
				d->ticks--;
			}
		}
		if (!paced_now) {
			next += std::chrono::microseconds(17391);
			const auto now = clock_::now();
			if (next > now) std::this_thread::sleep_until(next);
			else if (now - next > std::chrono::milliseconds(100)) next = now;
		}
		const auto ts = clock_::now();
		if (average == 1) {   // (drawn straight into the picture handed over: no copy of it here)
			const int w = pv->board().width() * pv->board().render_scale(), h = model2a::HEIGHT * pv->board().render_scale();
			made.resize(size_t(w) * size_t(h));
			pv->step(made.data(), size_t(w));
			hand_over(w, h);
		} else publish(pv->step());
		{   // (what it took: the first at a shape left out, its pictures made anew)
			const double took = std::chrono::duration<double, std::milli>(clock_::now() - ts).count();
			std::lock_guard<std::mutex> lk(d->mx);
			if (d->step_n++ > 0) d->step_ms = d->step_n == 2 ? took : d->step_ms * 0.8 + took * 0.2;
		}
	}
}

} // namespace customise_preview
