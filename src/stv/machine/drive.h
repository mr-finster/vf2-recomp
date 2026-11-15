// The reference runs' scripted inputs (tools/ref/drive.lua), in C++, so a run here gets the same presses on the same
// frames. Ours. Lua's frame_done runs in MAME's video frame_update (after VBLANK for the ST-V), and a field's new value
// reaches its port in the same frame_update; step() is called at the same place (emu::screen::on_frame_update).
#pragma once
#include <cstdint>
#include <string>

namespace stv {

struct drive_script
{
	enum mode_t { attract, play, versus, test } mode = attract;
	int pick = 0;
	uint32_t seed = 1;
	uint64_t n = 0;           // frame_done count (Lua's n)

	static bool parse_mode(const std::string &s, mode_t &m)
	{
		if (s == "attract") m = attract; else if (s == "play") m = play; else if (s == "versus") m = versus;
		else if (s == "test") m = test; else return false;
		return true;
	}

	// ports: the wanted state of the active-low input ports (0 P1, 1 P2, 2 system); board::set_inputs applies it
	void step(uint8_t *ports)
	{
		n++;
		auto pulse_window = [&](uint64_t at, uint64_t len) { return n >= at && n < at + len; };
		if (mode == test)
		{
			set(ports, sys_test, pulse_window(900, 10));
			bool on = false;
			for (int k = 0; k <= 12; k++) if (pulse_window(1200 + k * 120, 6)) on = true;
			set(ports, sys_service1, on);
		}
		else if (mode == play || mode == versus)
		{
			if (n >= 1200 && n < 1206) set(ports, sys_coin1, true); else if (n == 1206) set(ports, sys_coin1, false);
			if (mode == versus) { if (n >= 1220 && n < 1226) set(ports, sys_coin2, true); else if (n == 1226) set(ports, sys_coin2, false); }
			if (n >= 1300 && n < 1306) set(ports, sys_start1, true); else if (n == 1306) set(ports, sys_start1, false);
			bool on = false;
			for (int k = 0; k < pick; k++) if (pulse_window(1500 + k * 20, 6)) on = true;
			set(ports, p1(right), on);
			if (mode == versus && n >= 1330 && n < 3000)
			{
				uint64_t ph = (n - 1330) % 240;
				set(ports, sys_start2, ph < 6);
				bool l = false;
				for (int j = 0; j <= pick; j++) { uint64_t t = 60 + j * 20; if (ph >= t && ph < t + 6) l = true; }
				set(ports, p2(left), l);
				uint64_t bt = 60 + (pick + 1) * 20 + 40;
				set(ports, p2(b1), ph >= bt && ph < bt + 6);
			}
			uint64_t sel = 1500 + pick * 20 + 60;
			if (n >= sel && n < sel + 6) set(ports, p1(b1), true);
			else if (n == sel + 6) set(ports, p1(b1), false);
			else if (n > sel + 120 && n % 8 == 0)
			{
				int players = (mode == versus && n >= 3000) ? 2 : 1;
				for (int p = 0; p < players; p++)
				{
					int d = rand(5), b = rand(8);
					auto at = [&](int bit) { return key{ uint8_t(p), uint8_t(bit) }; };
					set(ports, at(left), d == 1); set(ports, at(right), d == 2); set(ports, at(up), d == 3); set(ports, at(down), d == 4);
					set(ports, at(b1), b % 2 == 1); set(ports, at(b2), (b / 2) % 2 == 1); set(ports, at(b3), (b / 4) % 2 == 1);
				}
				if (n % 1800 == 0) set(ports, sys_coin1, true);
			}
			else if (n % 1800 == 6) set(ports, sys_coin1, false);
			if (n % 2400 == 100) set(ports, sys_start1, true); else if (n % 2400 == 106) set(ports, sys_start1, false);
		}
	}

private:
	struct key { uint8_t port, bit; };
	// player port bits (MAME's STV_PLAYER_INPUTS) and the system port's
	static constexpr int b1 = 0x01, b2 = 0x02, b3 = 0x04, down = 0x10, up = 0x20, right = 0x40, left = 0x80;
	static key p1(int bit) { return { 0, uint8_t(bit) }; }
	static key p2(int bit) { return { 1, uint8_t(bit) }; }
	static constexpr key sys_coin1{ 2, 0x01 }, sys_coin2{ 2, 0x02 }, sys_test{ 2, 0x04 }, sys_service1{ 2, 0x08 },
		sys_start1{ 2, 0x10 }, sys_start2{ 2, 0x20 };
	static void set(uint8_t *ports, key k, bool pressed) { if (pressed) ports[k.port] &= ~k.bit; else ports[k.port] |= k.bit; }
	// drive.lua's rand: rng = (rng * 1103515245 + 12345) % 2^31; floor(rng / 65536) % n
	int rand(int m) { seed = uint32_t((uint64_t(seed) * 1103515245u + 12345u) % 2147483648u); return int((seed / 65536) % uint32_t(m)); }
};

} // namespace stv
