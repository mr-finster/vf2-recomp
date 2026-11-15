// A hand-written input script, for runs that need particular presses (pictures of chosen fighters and scenes,
// checks of what a button does). Ours. One action a line, on the frame-update count (as drive.h and the reference's
// Lua n):
//   <frame> tap <control>...       press for 6 frames
//   <frame> hold <control>...      press until released
//   <frame> release <control>...
// Controls: p1_up p1_down p1_left p1_right p1_b1 p1_b2 p1_b3 p1_b4 (and p2_...), coin1 coin2 start1 start2 test
// service. '#' starts a comment.
#pragma once
#include <cstdint>
#include <cstdio>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace stv {

struct input_script
{
	struct action { uint64_t frame; int kind; uint8_t port, bit; };   // kind 0 tap, 1 hold, 2 release
	std::vector<action> actions;
	std::map<uint64_t, std::vector<std::pair<uint8_t, uint8_t>>> releases;   // pending tap ends
	uint64_t n = 0;
	std::string error;

	static bool control(const std::string &c, uint8_t &port, uint8_t &bit)
	{
		static const std::map<std::string, std::pair<uint8_t, uint8_t>> sys = {
			{ "coin1", { 2, 0x01 } }, { "coin2", { 2, 0x02 } }, { "test", { 2, 0x04 } }, { "service", { 2, 0x08 } },
			{ "start1", { 2, 0x10 } }, { "start2", { 2, 0x20 } } };
		static const std::map<std::string, uint8_t> pl = {
			{ "b1", 0x01 }, { "b2", 0x02 }, { "b3", 0x04 }, { "b4", 0x08 }, { "down", 0x10 }, { "up", 0x20 }, { "right", 0x40 }, { "left", 0x80 } };
		auto s = sys.find(c);
		if (s != sys.end()) { port = s->second.first; bit = s->second.second; return true; }
		if (c.size() > 3 && c[0] == 'p' && (c[1] == '1' || c[1] == '2') && c[2] == '_')
		{
			auto b = pl.find(c.substr(3));
			if (b != pl.end()) { port = uint8_t(c[1] - '1'); bit = b->second; return true; }
		}
		return false;
	}

	bool load(const std::string &path)
	{
		FILE *f = std::fopen(path.c_str(), "r");
		if (!f) { error = "can't read " + path; return false; }
		char line[512];
		int ln = 0;
		while (std::fgets(line, sizeof line, f))
		{
			ln++;
			std::string s(line);
			if (auto h = s.find('#'); h != std::string::npos) s.resize(h);
			std::istringstream in(s);
			uint64_t frame; std::string verb, c;
			if (!(in >> frame)) continue;
			if (!(in >> verb) || (verb != "tap" && verb != "hold" && verb != "release")) { error = "line " + std::to_string(ln) + ": tap, hold or release"; std::fclose(f); return false; }
			int kind = verb == "tap" ? 0 : verb == "hold" ? 1 : 2;
			while (in >> c)
			{
				action a{ frame, kind, 0, 0 };
				if (!control(c, a.port, a.bit)) { error = "line " + std::to_string(ln) + ": unknown control " + c; std::fclose(f); return false; }
				actions.push_back(a);
			}
		}
		std::fclose(f);
		return true;
	}

	// want: the wanted state of the active-low ports (0 P1, 1 P2, 2 system); board::set_inputs applies it
	void step(uint8_t *want)
	{
		n++;
		if (auto r = releases.find(n); r != releases.end()) { for (auto &[p, b] : r->second) want[p] |= b; releases.erase(r); }
		for (auto &a : actions)
		{
			if (a.frame != n) continue;
			if (a.kind == 2) want[a.port] |= a.bit;
			else want[a.port] &= uint8_t(~a.bit);
			if (a.kind == 0) releases[n + 6].push_back({ a.port, a.bit });
		}
	}
};

} // namespace stv
