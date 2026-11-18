// Game > Customize's preview for the screen (customise_preview.h)
#include "customise_preview.h"
#include "look_preview.h"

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
	int fighter = 0, costume = 0, stage = 0;
	looks::Look look;
	float yaw = look_preview::YAW, distance = look_preview::DISTANCE, height = 0, ax = 0, ay = 0, aspect = 16.0f / 9;
	int scale = 2;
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

uint64_t Preview::want(int fighter, int costume, const looks::Look &look)
{
	std::lock_guard<std::mutex> lk(d->mx);
	d->fighter = fighter;
	d->costume = costume;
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

void Preview::shape(float aspect, int scale)
{
	std::lock_guard<std::mutex> lk(d->mx);
	if (aspect == d->aspect && scale == d->scale) return;
	d->aspect = aspect, d->scale = scale, d->shape_new = true;
}

bool Preview::picture(std::vector<uint32_t> &px, int &w, int &h, uint64_t &seq)
{
	std::lock_guard<std::mutex> lk(d->mx);
	if (d->seq == seq || d->px.empty()) return false;
	px = d->px;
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
	auto publish = [&](const bitmap_rgb32 &b) {
		std::lock_guard<std::mutex> lk(d->mx);
		d->w = b.width(), d->h = b.height();
		d->px.assign(b.data(), b.data() + size_t(d->w) * size_t(d->h));
		for (uint32_t &p : d->px) p &= 0x00ffffff;
		d->seq++;
	};
	bool started = false;
	auto next = clock_::now();
	for (;;) {
		uint64_t g;
		int f, c, st;
		looks::Look l;
		float yaw, dist, height, ax, ay, aspect;
		int scale;
		uint64_t shown;
		bool reshape, demo_opponent;
		std::string demo;
		{
			std::unique_lock<std::mutex> lk(d->mx);
			d->cv.wait(lk, [&] { return d->quit || (!d->held && d->gen > 0); });
			if (d->quit) return;
			g = d->gen, f = d->fighter, c = d->costume, st = d->stage, l = d->look;
			yaw = d->yaw, dist = d->distance, height = d->height, ax = d->ax, ay = d->ay;
			aspect = d->aspect, scale = d->scale, shown = d->shown;
			reshape = d->shape_new;
			d->shape_new = false;
			demo = d->demo, demo_opponent = d->demo_opponent;
		}
		if (reshape) {   // (the window's shape: the board's widescreen; its scale)
			pv->board().set_aspect(aspect);
			pv->board().set_render_scale(scale);
		}
		pv->camera(yaw, dist, height);
		pv->across(ax, ay);
		pv->set_stage(st);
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
		publish(pv->step());
	}
}

} // namespace customise_preview
