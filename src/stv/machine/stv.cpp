// See stv.h. Ours; the behaviour follows MAME 0.289's stv.cpp, saturn_m.cpp and saturn_v.cpp, read as
// documentation. Comments name the MAME function whose behaviour each piece reproduces.
#include "stv.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace stv {

namespace {
// the clocks, as MAME's XTAL values reduce them to integers (XTAL::value() is the double + 0.001, truncated)
constexpr uint32_t SH2_CLOCK_352 = 28636362;     // MASTER_CLOCK_352 / 2 = 14318181 * 4 / 2
constexpr uint32_t SH2_CLOCK_320 = 26846589;     // MASTER_CLOCK_320 / 2 = 14318181 * 3.75 / 2
constexpr uint32_t MASTER_352 = 57272724, MASTER_320 = 53693178;
constexpr uint32_t SCREEN_PIXCLOCK = 6711647;    // MASTER_CLOCK_320 / 8
constexpr uint32_t M68K_CLOCK = 11289600;
constexpr uint32_t SCUDSP_CLOCK = 14318181;      // XTAL(57'272'727) / 4
}

board::board(std::vector<uint8_t> b, std::vector<uint8_t> c, std::vector<uint8_t> ee, game g)
	: which_game(g), bios(std::move(b)), cart(std::move(c)), eeprom_default(std::move(ee))
{
	for (int i = 0; i < 2; i++) { bus[i].b = this; bus[i].which = i; cpu[i] = std::make_unique<sh2::sh7604>(bus[i], sched, i); }
	// execute devices in MAME's device order: maincpu, slave, audiocpu, scu:scudsp
	sched.add_device(*cpu[0], ":maincpu", SH2_CLOCK_352);
	sched.add_device(*cpu[1], ":slave", SH2_CLOCK_352);
	sbus.b = this;
	sched.add_device(m68k, ":audiocpu", M68K_CLOCK);
	sched.add_device(scudsp->exec(), ":scu:scudsp", SCUDSP_CLOCK);
	scu_dev = std::make_unique<scu>(sched, *cpu[0], bus[0], *scudsp);
	smpc_dev = std::make_unique<smpc>(sched, scr);
	scr.set_raw(SCREEN_PIXCLOCK, 427, 0, 352, 263, 0, 224);
	// init_stv / init_vfremix: the MINIT/SINIT interleave boost
	minit_boost_us = sinit_boost_us = 400;
	minit_boost_timeslice = sinit_boost_timeslice = attotime::zero;
	if (g == game::vfremix) minit_boost_timeslice = sinit_boost_timeslice = attotime::from_usec(20);

	// the SMPC's lines, as the driver wires them
	auto &s = *smpc_dev;
	s.set_region_code(1);
	s.mshres = [this](int st) { cpu[0]->set_input_line(emu::INPUT_LINE_RESET, st ? emu::ASSERT_LINE : emu::CLEAR_LINE); };
	s.mshnmi = [this](int st) { cpu[0]->set_input_line(emu::INPUT_LINE_NMI, st ? emu::ASSERT_LINE : emu::CLEAR_LINE); };
	s.sshres = [this](int st) { cpu[1]->set_input_line(emu::INPUT_LINE_RESET, st ? emu::ASSERT_LINE : emu::CLEAR_LINE); };
	s.sysres = [this](int st) { system_reset_w(st); };
	s.syshalt = [this](int st) { system_halt_w(st); };
	s.dotsel = [this](int st) { dot_select_w(st); };
	s.irq_line = [this](int st) { scu_dev->smpc_irq_w(st); };
	// stv_state::pdr1_input_r / pdr2_input_r with the input ports at their defaults (PDR1 0x40, PDR2 0x67) and the
	// EEPROM's data out
	s.pdr1_read = []() { return uint8_t((0x40 & 0x40) | 0x3f); };
	s.pdr2_read = [this]() { return uint8_t((0x67 & ~0x19) | 0x18 | (eeprom.do_read() << 0)); };
	// stv_state::pdr1_output_w: the EEPROM's clock, data in and chip select (and the cart select, a no-op here)
	s.pdr1_write = [this](uint8_t d) {
		eeprom.clk_write((d & 0x08) ? emu::ASSERT_LINE : emu::CLEAR_LINE);
		eeprom.di_write((d >> 4) & 1);
		eeprom.cs_write((d & 0x04) ? emu::ASSERT_LINE : emu::CLEAR_LINE);
	};
	s.pdr2_write = [this](uint8_t d) {
		// stv_state::pdr2_output_w: bit 4 is the 68000's reset
		m68k.set_input_line(emu::INPUT_LINE_RESET, (d & 0x10) ? emu::ASSERT_LINE : emu::CLEAR_LINE);
		en_68k = ((d & 0x10) >> 4) ^ 1;
	};
	// the 68000's RESET instruction (saturn_state::m68k_reset_callback)
	m68k.reset_instruction = [this](int) { smpc_dev->m68k_reset_trigger(); };
	// the SCSP's lines: saturn_state::scsp_irq to the 68000, main_irq to the SCU's sound request
	scsp.irq = [this](uint32_t offset, uint8_t data) {
		if (!en_68k) return;   // don't bother the 68k if it's off
		if (offset != 0)
		{
			if (data == emu::ASSERT_LINE) scsp_last_line = offset;
			m68k.set_input_line(int(offset), data);
		}
		else
			m68k.set_input_line(int(scsp_last_line), data);
	};
	scsp.main_irq = [this](int st) { scu_dev->sound_req_w(st); };
	scsp.key_on = [this](int slot) {
		const uint32_t m = 1u << slot;
		if (tagged & m) voices[scsp.slot_group(slot) & 1]++; else voices_untagged++;
		tagged &= ~m;
	};
}

void board::note(const char *dev, uint32_t a, bool w, int c)
{
	if (seen[dev]) return;
	seen[dev] = true;
	firsts.push_back({ dev, a, w, c, cpu[c]->m_sh2_state->pc });
}

void board::start()
{
	if (const char *e = getenv("STV_REC")) rec_wanted = rec_wanted || atoi(e) != 0;
	if (rec_wanted && getenv("STV_INTERP")) {   // (as VF2_INTERP and VF3_INTERP: the interpreter, whatever the host asked)
		rec_wanted = false;
		fprintf(stderr, "SH-2s on the interpreter (STV_INTERP)\n");
	}
	if (rec_wanted && !rec) {
		// the start-up self-check, once a process: a host makes a board again at a power cycle and to write its
		// settings into the NVRAM, and the check's answer can't change in between
		struct check { bool ok; std::string why; double ms; };
		static const check sc = [] {
			check c;
			const auto t0 = std::chrono::steady_clock::now();
			c.ok = sh2rec::self_check(c.why);
			c.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
			if (c.ok) fprintf(stderr, "SH-2 recompiler: start-up self-check passed (%.0f ms)\n", c.ms);
			return c;
		}();
		if (sc.ok) {
			rec = std::make_unique<sh2rec::Rec>();
			rec->report = true;
			cpu[0]->m_rec = cpu[1]->m_rec = rec.get();
		} else
			fprintf(stderr, "SH-2 recompiler: the start-up self-check failed (%s): running it on the slower interpreter instead\n", sc.why.c_str());
	}
	// the SCU DSP's program as native code, with the SH-2s' (STV_SCUDSP_INTERP=1: on MAME's interpreter), after its
	// own start-up self-check, once a process
	if (rec_wanted && getenv("STV_SCUDSP_INTERP")) fprintf(stderr, "SCU DSP on the interpreter (STV_SCUDSP_INTERP)\n");
	else if (rec_wanted && !scudsp->native()) {
		static const bool dsp_ok = [] {
			std::string why;
			const auto t0 = std::chrono::steady_clock::now();
			const bool ok = scudsp_self_check(why);
			const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
			if (ok) fprintf(stderr, "SCU DSP native code: start-up self-check passed (%.0f ms)\n", ms);
			else fprintf(stderr, "SCU DSP native code: the start-up self-check failed (%s): running it on the slower interpreter instead\n", why.c_str());
			return ok;
		}();
		if (dsp_ok) {
			scudsp->set_native(true);
			scudsp->report = true;
		}
	}
	// the sound manager's periodic update, made before the devices start (running_machine::start)
	sound_update_timer = sched.timer_alloc([this](int32_t) { scsp.update_stream(); }, "sound_manager update");
	sound_update_timer->adjust(attotime::from_hz(50), 0, attotime::from_hz(50));
	// device_start in device order
	cpu[0]->device_start();
	scantimer[0] = sched.timer_alloc([this](int32_t p) { scanline(0, p); }, ":scantimer");
	cpu[1]->device_start();
	scantimer[1] = sched.timer_alloc([this](int32_t p) { scanline(1, p); }, ":slave_scantimer");
	m68k.device_start();
	scu_dev->device_start();
	scudsp->start_device();   // scu:scudsp, the SCU's child
	smpc_dev->device_start();
	smpc_dev->rtc_clock_updated(1996, 1, 1, 2, 12, 0, 0);   // the reference's pinned clock
	eeprom.device_start();
	eeprom.load_default(eeprom_default);                    // nvram_default from the "eeprom" region
	scr.start();
	scsp.device_start();
	v1.start();             // video_start, after the devices
}

void board::reset()
{
	// devices in order: an execute device's reset resumes it (interface_pre_reset), resets it, resets its inputs
	auto exec_reset = [](emu::exec_device &d, auto &&dev_reset) { d.pre_reset(); dev_reset(); d.post_reset(); };
	exec_reset(*cpu[0], [this] { cpu[0]->device_reset(); });
	scan_first[0] = true; scantimer[0]->adjust(attotime::zero, 0);
	exec_reset(*cpu[1], [this] { cpu[1]->device_reset(); });
	scan_first[1] = true; scantimer[1]->adjust(attotime::zero, 0);
	exec_reset(m68k, [this] { m68k.execute_reset(); });
	scu_dev->device_reset();
	exec_reset(scudsp->exec(), [this] { scudsp->exec().execute_reset(); });
	scu_dev->device_reset_after_children();
	smpc_dev->device_reset();
	eeprom.device_reset();
	scsp.device_reset();
	// stv_state::machine_reset
	scsp_last_line = 0;
	cpu[1]->set_input_line(emu::INPUT_LINE_RESET, emu::ASSERT_LINE);
	m68k.set_input_line(emu::INPUT_LINE_RESET, emu::ASSERT_LINE);
	en_68k = 0;
	cpu[0]->set_clock(SH2_CLOCK_320);
	cpu[1]->set_clock(SH2_CLOCK_320);
	vdp2.old_crmd = -1;
	vdp2.old_tvmd = -1;
}

// ---------------------------------------------------------------- the memory map (stv_mem, with its mirrors)

namespace {
// big-endian loads and stores for the fast paths (the SH-2's accesses are aligned)
inline uint32_t be_load(const uint8_t *p, int size)
{
	return size == 4 ? uint32_t(p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]) : size == 2 ? uint32_t(p[0] << 8 | p[1]) : p[0];
}
inline void be_store(uint8_t *p, uint32_t d, int size)
{
	if (size == 4) { p[0] = uint8_t(d >> 24); p[1] = uint8_t(d >> 16); p[2] = uint8_t(d >> 8); p[3] = uint8_t(d); }
	else if (size == 2) { p[0] = uint8_t(d >> 8); p[1] = uint8_t(d); }
	else p[0] = uint8_t(d);
}
} // namespace

uint32_t board::read(int c, uint32_t a, int size)
{
	// fast paths, the same addresses as the general rules below: WRAM-H (0x06000000, mirrored to 0x07FFFFFF, and
	// through the 0x20000000 cache-through view), WRAM-L (0x00200000-0x003FFFFF) and the BIOS
	if ((a & 0xde000000) == 0x06000000) return be_load(wram_h.data() + (a & 0xfffff), size);
	if ((a & 0xdfe00000) == 0x00200000) return be_load(wram_l.data() + (a & 0xfffff), size);
	if ((a & 0xdff80000) == 0x00000000) return be_load(bios.data() + (a & 0x7ffff), size);
	auto &cp = *cpu[c];
	if (a >= 0xfffffe00) return cp.internal_read(a, size);
	if (a >= 0x40000000 && a <= 0xbfffffff)
	{
		uint32_t v = 0xa5a5a5a5;   // sh2_internal_a5
		return size == 4 ? v : size == 2 ? (v & 0xffff) : (v & 0xff);
	}
	if (a >= 0xc0000000 && a <= 0xc00007ff)
	{
		uint32_t v = 0;
		for (int i = 0; i < size; i++) v = v << 8 | cache_ram[c][(a + i) & 0x7ff];
		return v;
	}
	uint32_t m = a & 0x1fffffff;    // the 0x20000000 mirror where the map has one; checked per region below
	bool hi = (a & 0xe0000000) != 0;
	// polled every frame by both games (VDP2 status about 2,200 times a frame, the SCU), so tested first; the ranges
	// overlap nothing below
	if (!hi && a >= 0x05f80000 && a < 0x05fc0000)
	{
		uint32_t off = (a - 0x05f80000) >> 1;
		if (size == 4) return uint32_t(vdp2_regs_r(off)) << 16 | vdp2_regs_r(off + 1);
		uint16_t v = vdp2_regs_r(off);
		return size == 2 ? v : ((a & 1) ? (v & 0xff) : (v >> 8));
	}
	if (!hi && a >= 0x05fe0000 && a < 0x05fe00d0) return scu_dev->read(a - 0x05fe0000, size);
	auto mem = [&](const std::vector<uint8_t> &v, uint32_t off) {
		uint32_t r = 0;
		for (int i = 0; i < size; i++) r = r << 8 | v[(off + i) % v.size()];
		return r;
	};
	if (m < 0x00080000 && (!hi || (a & 0xe0000000) == 0x20000000)) return mem(bios, m);
	if (m >= 0x00100000 && m < 0x00180000 && (!hi || (a & 0xe0000000) == 0x20000000))   // SMPC, mirror 0x2007FF80
	{
		uint32_t r = 0;
		for (int i = 0; i < size; i++) r = r << 8 | smpc_dev->read((m + i) & 0x7f);
		return r;
	}
	if (!hi && a >= 0x00180000 && a < 0x00190000)
	{
		uint32_t r = 0;
		for (int i = 0; i < size; i++) { uint32_t o = (a + i) & 0xffff; r = r << 8 | ((o & 1) ? backupram[(o >> 1) & 0x7fff] : 0); }
		return r;
	}
	if ((m & ~0x00100000) >= 0x00200000 && (m & ~0x00100000) < 0x00300000 && (!hi || (a & 0xe0000000) == 0x20000000)) return mem(wram_l, m & 0xfffff);
	if (!hi && a >= 0x00400000 && a < 0x00400040)
	{
		uint32_t r = 0;
		for (int i = 0; i < size; i++) { uint32_t o = a + i; r = r << 8 | (((o & 3) == 1 || (o & 3) == 3) ? ioga_r((o - 0x00400000) >> 1) : 0); }
		return r;
	}
	if (m >= 0x02000000 && m < 0x05000000 && (!hi || (a & 0xe0000000) == 0x20000000)) return mem(cart, m - 0x02000000);
	if (!hi && a >= 0x05a00000 && a < 0x05b00000) return mem(sound_ram, a & 0xfffff);
	if (!hi && a >= 0x05b00000 && a < 0x05b01000)
	{
		// scsp_device::read, a 16-bit handler on the 32-bit bus
		uint32_t off = (a & 0xfff) >> 1;
		if (size == 4) { uint32_t hi16 = scsp.read(off); return hi16 << 16 | scsp.read(off + 1); }
		uint16_t v = scsp.read(off);
		return size == 2 ? v : ((a & 1) ? (v & 0xff) : (v >> 8));
	}
	if (!hi && a >= 0x05c00000 && a < 0x05c80000) return mem(v1.vram, a & 0x7ffff);
	if (!hi && a >= 0x05c80000 && a < 0x05cc0000)
	{
		// vdp1_framebuffer0_r, a 32-bit handler
		note("vdp1_fb", a, false, c);
		uint32_t lane = (a & 3) * 8, mask = size == 4 ? 0xffffffffu : size == 2 ? (0xffff0000u >> lane) : (0xff000000u >> lane);
		uint32_t v = v1.fb_r((a & 0x3ffff) >> 2, mask);
		return size == 4 ? v : size == 2 ? ((v >> (16 - lane)) & 0xffff) : ((v >> (24 - lane)) & 0xff);
	}
	if (!hi && a >= 0x05d00000 && a < 0x05d00020)
	{
		// vdp1_regs_r, a 16-bit handler
		uint32_t off = (a & 0x1f) >> 1;
		if (size == 4) return uint32_t(v1.regs_r(off)) << 16 | v1.regs_r(off + 1);
		uint16_t v = v1.regs_r(off);
		return size == 2 ? v : ((a & 1) ? (v & 0xff) : (v >> 8));
	}
	if (!hi && a >= 0x05e00000 && a < 0x05f00000) return mem(vdp2_vram, a & 0x7ffff);
	if (!hi && a >= 0x05f00000 && a < 0x05f80000) return mem(vdp2_cram, a & 0xfff);
	if ((m & ~0x01f00000) >= 0x06000000 && (m & ~0x01f00000) < 0x06100000 && (!hi || (a & 0xe0000000) == 0x20000000)) return mem(wram_h, m & 0xfffff);
	return 0;   // unmapped
}

void board::write(int c, uint32_t a, uint32_t data, int size)
{
	if ((a & 0xde000000) == 0x06000000)   // as in read
	{
		be_store(wram_h.data() + (a & 0xfffff), data, size);
		if (rec) rec->written(a & 0xfffff, size);
		return;
	}
	if ((a & 0xdfe00000) == 0x00200000) { be_store(wram_l.data() + (a & 0xfffff), data, size); return; }
	auto &cp = *cpu[c];
	if (a >= 0xfffffe00) { cp.internal_write(a, data, size); return; }
	if (a >= 0xc0000000 && a <= 0xc00007ff)
	{
		for (int i = 0; i < size; i++) cache_ram[c][(a + i) & 0x7ff] = uint8_t(data >> (8 * (size - 1 - i)));
		return;
	}
	if (a >= 0x40000000) return;    // the cache purge area, and 0x60000000 nopw
	uint32_t m = a & 0x1fffffff;
	bool hi = (a & 0xe0000000) != 0;
	bool hi_ok = !hi || (a & 0xe0000000) == 0x20000000;
	auto mem = [&](std::vector<uint8_t> &v, uint32_t off) {
		for (int i = 0; i < size; i++) v[(off + i) % v.size()] = uint8_t(data >> (8 * (size - 1 - i)));
	};
	if (m >= 0x00100000 && m < 0x00180000 && hi_ok)
	{
		for (int i = 0; i < size; i++) smpc_dev->write((m + i) & 0x7f, uint8_t(data >> (8 * (size - 1 - i))));
		return;
	}
	if (!hi && a >= 0x00180000 && a < 0x00190000)
	{
		for (int i = 0; i < size; i++) { uint32_t o = (a + i) & 0xffff; if (o & 1) backupram[(o >> 1) & 0x7fff] = uint8_t(data >> (8 * (size - 1 - i))); }
		return;
	}
	if ((m & ~0x00100000) >= 0x00200000 && (m & ~0x00100000) < 0x00300000 && hi_ok) { mem(wram_l, m & 0xfffff); return; }
	if (!hi && a >= 0x00400000 && a < 0x00400040)
	{
		for (int i = 0; i < size; i++) { uint32_t o = a + i; if ((o & 3) == 1 || (o & 3) == 3) ioga_w((o - 0x00400000) >> 1, uint8_t(data >> (8 * (size - 1 - i)))); }
		return;
	}
	if (!hi && a >= 0x01000000 && a < 0x01800000) { minit_w(); return; }
	if (!hi && a >= 0x01800000 && a < 0x02000000) { sinit_w(); return; }
	if (!hi && a >= 0x05a00000 && a < 0x05b00000) { if (scsp_watch) scsp_watch(c | 0x10, a & 0xfffff, uint16_t(data), uint16_t(size)); mem(sound_ram, a & 0xfffff); return; }
	if (!hi && a >= 0x05b00000 && a < 0x05b01000)
	{
		uint32_t off = (a & 0xfff) >> 1;
		if (scsp_watch) scsp_watch(c, off, uint16_t(size == 4 ? data >> 16 : data), 0xffff);
		if (size == 4) { scsp.write(off, uint16_t(data >> 16), 0xffff); scsp.write(off + 1, uint16_t(data), 0xffff); }
		else if (size == 2) scsp.write(off, uint16_t(data), 0xffff);
		else scsp.write(off, (a & 1) ? uint16_t(data & 0xff) : uint16_t(data << 8), (a & 1) ? 0x00ff : 0xff00);
		return;
	}
	if (!hi && a >= 0x05c00000 && a < 0x05c80000) { mem(v1.vram, a & 0x7ffff); return; }
	if (!hi && a >= 0x05c80000 && a < 0x05cc0000)
	{
		note("vdp1_fb", a, true, c);
		uint32_t lane = (a & 3) * 8, mask = size == 4 ? 0xffffffffu : size == 2 ? (0xffff0000u >> lane) : (0xff000000u >> lane);
		uint32_t d = size == 4 ? data : size == 2 ? (data & 0xffff) << (16 - lane) : (data & 0xff) << (24 - lane);
		v1.fb_w((a & 0x3ffff) >> 2, d, mask);
		return;
	}
	if (!hi && a >= 0x05d00000 && a < 0x05d00020)
	{
		uint32_t off = (a & 0x1f) >> 1;
		if (size == 4) { v1.regs_w(off, uint16_t(data >> 16), 0xffff); v1.regs_w(off + 1, uint16_t(data), 0xffff); }
		else if (size == 2) v1.regs_w(off, uint16_t(data), 0xffff);
		else v1.regs_w(off, (a & 1) ? uint16_t(data & 0xff) : uint16_t(data << 8), (a & 1) ? 0x00ff : 0xff00);
		return;
	}
	if (!hi && a >= 0x05e00000 && a < 0x05f00000) { mem(vdp2_vram, a & 0x7ffff); return; }
	if (!hi && a >= 0x05f00000 && a < 0x05f80000) { mem(vdp2_cram, a & 0xfff); return; }
	if (!hi && a >= 0x05f80000 && a < 0x05fc0000)
	{
		uint32_t off = (a - 0x05f80000) >> 1;
		if (size == 4) { vdp2_regs_w(off, uint16_t(data >> 16), 0xffff); vdp2_regs_w(off + 1, uint16_t(data), 0xffff); }
		else if (size == 2) vdp2_regs_w(off, uint16_t(data), 0xffff);
		else vdp2_regs_w(off, (a & 1) ? uint16_t(data & 0xff) : uint16_t(data << 8), (a & 1) ? 0x00ff : 0xff00);
		return;
	}
	if (!hi && a >= 0x05fe0000 && a < 0x05fe00d0) { scu_dev->write(a - 0x05fe0000, data, size); return; }
	if ((m & ~0x01f00000) >= 0x06000000 && (m & ~0x01f00000) < 0x06100000 && hi_ok) { mem(wram_h, m & 0xfffff); if (rec) rec->code_written(m & 0xfffff, size); return; }
}

// (board timing: an SH-2's read of sound RAM, 0x05A00000-0x05AFFFFF and its cache-through mirror, costs
// sound_ram_read_wait more cycles; DMA's reads don't come through here)
static inline void sound_ram_wait(board *b, int which, uint32_t a)
{
	if (b->sound_ram_read_wait && (a & 0x1ff00000) == 0x05a00000) static_cast<sh2::cpu &>(*b->cpu[which]).adjust_icount(-b->sound_ram_read_wait);
}
uint8_t cpu_bus::read8(uint32_t a) { sound_ram_wait(b, which, a); return uint8_t(b->read(which, a, 1)); }
uint16_t cpu_bus::read16(uint32_t a) { sound_ram_wait(b, which, a); return uint16_t(b->read(which, a, 2)); }
uint32_t cpu_bus::read32(uint32_t a) { sound_ram_wait(b, which, a); return b->read(which, a, 4); }
void cpu_bus::write8(uint32_t a, uint8_t d) { b->write(which, a, d, 1); }
void cpu_bus::write16(uint32_t a, uint16_t d) { b->write(which, a, d, 2); }
void cpu_bus::write32(uint32_t a, uint32_t d) { b->write(which, a, d, 4); }
// stv_state::sound_mem: the shared sound RAM (big-endian words) and the SCSP
uint16_t sound_bus::read(uint32_t a, uint16_t)
{
	if (audiocpu::region_of(a) == audiocpu::SOUND_RAM) { uint32_t o = a & 0xffffe; return uint16_t(b->sound_ram[o] << 8 | b->sound_ram[o + 1]); }
	return b->scsp.read((a & 0xfff) >> 1);
}
void sound_bus::write(uint32_t a, uint16_t data, uint16_t mem_mask)
{
	if (audiocpu::region_of(a) == audiocpu::SOUND_RAM)
	{
		uint32_t o = a & 0xffffe;
		if (mem_mask & 0xff00) b->sound_ram[o] = uint8_t(data >> 8);
		if (mem_mask & 0x00ff) b->sound_ram[o + 1] = uint8_t(data);
		return;
	}
	if (b->scsp_watch) b->scsp_watch(2, (a & 0xfff) >> 1, data, mem_mask);
	// a voice's first register, written as the sound program sets the voice up: its group, for the host's
	// volumes (VF2 Recomp's set_next_group, model2a.cpp), before the write that may key it on
	const uint32_t r = a & 0xfff;
	if (r < 0x400 && (r & 0x1f) == 0)
	{
		const int g = b->voice_group();
		if (g >= 0) { b->scsp.set_next_group(int(r >> 5), g); b->tagged |= 1u << (r >> 5); }
	}
	b->scsp.write(r >> 1, data, mem_mask);
}

// Music or effects, for the host's two volumes (docs/sound-split.md has the measurements).
//
// VF Remix's sound program is Sega's standard sound driver (sequences, a PCM stream, host commands in 16-byte
// entries at 0x700 and in a ring at 0x800-0xFFF, read pointer 0x7854) with its base at 0x6000. It sets every
// sequenced voice up in one routine (0x2CC8, called from the note-on code at 0x2BE0 and 0x2C20), whose first write
// to the slot is its start address at 0x2CF8 (`move.l D5,(A5,D4.w)`); the global key-on at 0x2C8E starts it. The
// PCM stream (host command 0x85, which the master SH-2 fills: the match's music, at 0x6C000-0x6DFFF) is set up
// at 0x1968 (one slot) or 0x186C and 0x189C (a stereo pair). The voice record names the voice's sequence area
// (0x7800 = area * 0x200) but not whether it is music: the game plays its effects as short sequences in areas 1-7
// and the attract's intro music as a sequence in area 1. What does tell them apart is the sound map (host
// command 8, the word at 0x41C): the intro selects map 0, whose one sequence bank (at 0x6CDAC) holds one song,
// the intro's music, so no effect can play under it (the song lookup at 0x1C3C refuses a song number past the
// bank's count); elsewhere in the reference runs the game uses map 2, whose bank holds the effects and voices
// (songs 0x00-0x47).
// So: the stream is music, a sequence under map 0 is music, any other sequence is an effect.
//
// VF Kids' sound program is AM2's, VF2's (on Model 2) in another build, and tells them apart the same way: every
// voice starts in one routine, at 0x9BE (`move.b #$10,(A5,D4.w)`: the slot's KYONEX with its key bit clear,
// before it sets it up and keys it on at 0xD28), with A0 at the channel it plays for (a 32-byte entry of the
// channel table at 0x3C40; byte 1 is the MIDI channel whose notes it plays). The entry's first byte has bit 0
// clear for the tracks of the sound program's sequencer (entries 0-11 on MIDI channels 0-11, and 12 on channel
// 15: the music) and set for the channels the main board's sounds play on (entries 17-19, MIDI channels 12-14).
// The routine itself counts them apart on that bit (0xA14: 0xEE1 and 0xEE3, or 0xEE0 and 0xEE2). One exception
// goes with the music, as VF2 has one (its night stage's weather): entry 17 (MIDI channel 12) is played only by
// songs, the main board's requests 0xAE 0x10 nn, whose table entry starts with 0 and which the handler at 0x179E
// gives to the music player at 0x3300 (the other groups' entries start with 0x8n and go to the effect players at
// 0x3310-0x3370). Its notes are the streamed jingles (sampled music the master SH-2 copies to 0x6E000 through
// 0x0604743E): a 4.6 s one as the first fight is set up (frame 1325 of the reference runs) and later ones (frames
// 6390 of versus 0 31, 6478 and 6673 of play 3 14). The hits, the fighters' voices and the announcer (also
// streamed through 0x6E000) play on entries 18 and 19.
int board::voice_group() const
{
	const uint32_t pc = m68k.pc();
	auto word = [this](uint32_t a) { return uint32_t(sound_ram[a] << 8 | sound_ram[a + 1]); };
	switch (which_game)
	{
	case game::vfremix:
		if (pc == 0x1968 || pc == 0x186c || pc == 0x189c) return 0;   // the PCM stream
		if (pc == 0x2cf8) return word(0x41c) == 0 ? 0 : 1;            // a sequence's voice: map 0 is the intro's music
		return -1;
	case game::vfkids:
	{
		if (pc != 0x9be) return -1;
		const uint32_t a0 = m68k.reg(8);
		if (a0 < 0x3c40 || a0 >= 0x3c40 + 32 * 0x20) return 0;
		if (a0 == 0x3c40 + 17 * 0x20) return 0;                       // channel 17: the songs' streamed jingles
		return sound_ram[a0] & 1;                                     // bit 0 set: the main board's channel
	}
	case game::diehard:
		return -1;                                                    // not told apart yet: one mix, MAME's
	}
	return -1;
}

void board::set_volumes(float music, float effects)
{
	volume[0] = music;
	volume[1] = effects;
	for (int g = 0; g < 2; g++) scsp.set_group_gain(g, volume[g]);
}
// standard_irq_callback: the line's vector, HOLD_LINE cleared on acknowledge
int cpu_bus::irq_vector(int line) { return b->cpu[which]->acknowledge_irq(line); }

// ---------------------------------------------------------------- the I/O gate array (stv_state::ioga_r/w)

uint8_t board::ioga_r(uint32_t offset)
{
	offset &= 0x0f;
	switch (offset * 2 + 1)
	{
	case 0x01: case 0x03: case 0x05: case 0x09: case 0x0b: case 0x0d:
		return ports[offset];               // P1, P2, system, P3, P4, port G (its counter mode isn't used here)
	case 0x07: return system_output;
	case 0x1b: return 0;
	case 0x1d: return ioga_mode;
	}
	return 0xff;
}

void board::ioga_w(uint32_t offset, uint8_t data)
{
	offset &= 0x0f;
	switch (offset * 2 + 1)
	{
	case 0x07: system_output = data; break;
	case 0x0d: ioga_portg = data; break;
	case 0x1d: ioga_mode = data; break;
	}
}

// ---------------------------------------------------------------- MINIT / SINIT (saturn_state::minit_w / sinit_w)

void board::minit_w()
{
	sched.add_quantum(minit_boost_timeslice, attotime::from_usec(minit_boost_us));
	sched.trigger(1000);
	sched.synchronize();
	cpu[1]->pulse_frt_input();
}

void board::sinit_w()
{
	sched.add_quantum(sinit_boost_timeslice, attotime::from_usec(sinit_boost_us));
	sched.synchronize();
	cpu[0]->pulse_frt_input();
}

// ---------------------------------------------------------------- the SMPC's system lines

void board::system_reset_w(int state)
{
	if (!state) return;
	// saturn_state::system_reset_w: the SCU is reset (with its DSP), and the RAMs cleared but backup RAM and SMPC RAM
	scu_dev->device_reset();
	scudsp->exec().full_reset();
	scu_dev->device_reset_after_children();
	std::fill(sound_ram.begin(), sound_ram.begin() + 0x80000, 0);   // MAME clears the first 512 KB of the 1 MB share
	std::fill(wram_h.begin(), wram_h.end(), 0);
	std::fill(wram_l.begin(), wram_l.end(), 0);
	std::fill(vdp2_regs.begin(), vdp2_regs.end(), 0);
	std::fill(vdp2_vram.begin(), vdp2_vram.end(), 0);
	std::fill(vdp2_cram.begin(), vdp2_cram.end(), 0);
	v1.clear_vram();
}

void board::system_halt_w(int state)
{
	int st = state ? emu::ASSERT_LINE : emu::CLEAR_LINE;
	cpu[0]->set_input_line(emu::INPUT_LINE_HALT, st);
	cpu[1]->set_input_line(emu::INPUT_LINE_HALT, st);
	m68k.set_input_line(emu::INPUT_LINE_HALT, st);
}

void board::dot_select_w(int state)
{
	uint32_t clk = state ? SH2_CLOCK_320 : SH2_CLOCK_352;
	cpu[0]->set_clock(clk);
	cpu[1]->set_clock(clk);
	vdp2.dotsel = state ^ 1;
	vdp2_dynamic_res_change();
}

// ---------------------------------------------------------------- VDP2 timing (saturn_v.cpp's helpers)

int board::get_vblank_start_position() const
{
	const int d_vres[4] = { 224, 240, 256, 256 };
	int vres_mask = (vdp2.pal << 1) | 1;
	return d_vres[((TVMD() & 0x0030) >> 4) & vres_mask];
}

int board::get_ystep_count() const
{
	int max_y = scr.height();
	return ((max_y == 263 && vdp2.pal == 0) || (max_y == 313 && vdp2.pal == 1)) ? 1 : 2;
}

int board::get_vblank_duration() const
{
	int res = vdp2.pal ? 313 : 263;
	if (((TVMD() & 0x00c0) >> 6) == 3) res <<= 1;
	if (TVMD() & 4) res = (TVMD() & 1) ? 561 : 525;
	return res;
}

int board::get_hblank_duration() const
{
	int res = (TVMD() & 1) ? 455 : 427;
	if (TVMD() & 2) res <<= 1;
	return res;
}

int board::get_pixel_clock() const
{
	int res = int(vdp2.dotsel ? MASTER_352 : MASTER_320);
	int divider = 8;
	if (TVMD() & 2) divider >>= 1;
	if (((TVMD() & 0x00c0) >> 6) == 3) divider >>= 1;
	if (TVMD() & 4) divider >>= 1;
	return res / divider;
}

void board::vdp2_dynamic_res_change()
{
	const int d_vres[4] = { 224, 240, 256, 256 };
	const int d_hres[4] = { 320, 352, 640, 704 };
	vdp2.odd = 1;
	int vres_mask = (vdp2.pal << 1) | 1;
	int vert_res = d_vres[((TVMD() & 0x0030) >> 4) & vres_mask];
	if (((TVMD() & 0x00c0) >> 6) == 3) vert_res *= 2;
	int horz_res = d_hres[TVMD() & 3];
	if (TVMD() & 4) vert_res = 480;
	int vblank_period = get_vblank_duration();
	int hblank_period = get_hblank_duration();
	attoseconds_t refresh = HZ_TO_ATTOSECONDS(uint32_t(get_pixel_clock())) * hblank_period * vblank_period;
	scr.configure(hblank_period, vblank_period, { 0, horz_res - 1, 0, vert_res - 1 }, refresh);
}

uint16_t board::vdp2_regs_r(uint32_t offset)
{
	switch (offset)
	{
	case 0x002 / 2:
		if (!((vdp2_regs[0x002 / 2] & 0x0200) >> 9))   // !EXLTEN: latch the H/V counters
		{
			note("vdp2_hvlatch", 0x05f80002, false, 0);   // get_hcounter/get_vcounter: not built yet
			vdp2.exltfg |= 1;
		}
		break;
	case 0x004 / 2:
	{
		const auto &va = scr.visible_area();
		int vblank = scr.vpos() >= get_vblank_start_position() * get_ystep_count() ? 1 : 0;
		int hblank = scr.hpos() > va.max_x ? 1 : 0;
		int odd = (TVMD() & 4) ? 1 : vdp2.odd;
		vdp2_regs[offset] = uint16_t((vdp2.exltfg << 9) | (vdp2.exsyfg << 8) | (vblank << 3) | (hblank << 2) | (odd << 1) | (vdp2.pal << 0));
		if (!((TVMD() & 0x8000) >> 15)) vdp2_regs[offset] |= 1 << 3;   // vblank reads 1 while DISP is off
		vdp2.exltfg &= ~1;
		vdp2.exsyfg &= ~1;
		break;
	}
	case 0x006 / 2:
		vdp2_regs[offset] = uint16_t((((vdp2_regs[0x006 / 2] >> 15) & 1) << 15) | 0);   // VRAMSZ, version 0
		break;
	case 0x008 / 2: vdp2_regs[offset] = uint16_t(vdp2.h_count); break;
	case 0x00a / 2: vdp2_regs[offset] = uint16_t(vdp2.v_count); break;
	}
	return vdp2_regs[offset];
}

void board::vdp2_regs_w(uint32_t offset, uint16_t data, uint16_t mem_mask)
{
	vdp2_regs[offset] = uint16_t((vdp2_regs[offset] & ~mem_mask) | (data & mem_mask));
	int crmd = (vdp2_regs[0x00e / 2] & 0x3000) >> 12;
	if (vdp2.old_crmd != crmd) vdp2.old_crmd = crmd;      // refresh_palette_data: drawing only
	if (vdp2.old_tvmd != TVMD())
	{
		vdp2.old_tvmd = TVMD();
		vdp2_dynamic_res_change();
	}
}

// ---------------------------------------------------------------- the scanline timers

// timer_device::scanline_tick (first position 0, increment 1), then the driver's callback
void board::scanline(int c, int32_t)
{
	int next_vpos = 0;
	if (!scan_first[c])
	{
		int vpos = scr.vpos();
		int vblank_line = get_vblank_start_position();
		int y_step = get_ystep_count();
		if (c == 0)
		{
			// saturn_scanline
			if (vpos == 0 * y_step)
				scu_dev->vblank_out_w(1);
			else if (vpos == vblank_line * y_step)
			{
				if (on_frame_end) on_frame_end();
				if (rec) rec_frame();
				frame++;
				scu_dev->vblank_in_w(1);
				vdp2.odd ^= 1;
				v1.video_update();
			}
			else if ((vpos % y_step) == 0 && vpos < vblank_line * y_step)
				scu_dev->hblank_in_w(1);
			if (vpos == (vblank_line + 1) * y_step) v1.vblank_in_plus_one();   // VBE: erase one line after VBLANK-in
			if (vpos == (vblank_line + 8) * y_step)
				scu_dev->vdp1_end_w(1);
			scu_dev->check_scanline_timers(vpos, y_step);
		}
		else
		{
			// saturn_slave_scanline
			if (vpos == vblank_line * y_step)
				cpu[1]->set_input_line_and_vector(0x6, emu::HOLD_LINE, 0x43);
			else if ((vpos % y_step) == 0 && vpos < vblank_line * y_step)
				cpu[1]->set_input_line_and_vector(0x2, emu::HOLD_LINE, 0x41);
		}
		if (vpos + 1 < scr.height()) next_vpos = vpos + 1;
	}
	scan_first[c] = false;
	scantimer[c]->adjust(scr.time_until_pos(next_vpos));
}

// ---------------------------------------------------------------- for renderers

void board::capture(frame_packet &p, uint64_t frame_updates)
{
	p.frame = frame_updates;
	p.vblank_frame = frame;
	p.vdp2_regs.assign(vdp2_regs.begin(), vdp2_regs.begin() + 0x100);
	p.vdp2_vram = vdp2_vram;
	p.vdp2_cram = vdp2_cram;
	p.odd = uint8_t(vdp2.odd);
	p.vdp1_display = uint8_t(v1.display_fb());
	p.vdp1_fb_mode = uint8_t(v1.fb_mode());
	p.vdp1_double_interlace = uint8_t(v1.fb_double_interlace());
	p.vdp1_tvmr = v1.regs[0];
	p.vdp1_fbcr = v1.regs[1];
	// the game's stage (read only): VF Remix's byte 0x0609EA91 (docs/lighting.md), VF Kids' 0x060E0003 (parallax.cpp);
	// none for Die Hard
	p.stage = which_game == game::diehard ? 0 : wram_h[which_game == game::vfremix ? 0x9ea91 : 0xe0003];
	p.vdp1 = std::move(v1.events);
	v1.events.clear();
}

// ---------------------------------------------------------------- what survives power-off

std::vector<uint8_t> board::save_nvram() const
{
	std::vector<uint8_t> d;
	d.reserve(128 + backupram.size());
	for (int i = 0; i < 64; i++) { d.push_back(uint8_t(eeprom.cell(i) >> 8)); d.push_back(uint8_t(eeprom.cell(i))); }
	d.insert(d.end(), backupram.begin(), backupram.end());
	return d;
}

bool board::load_nvram(const std::vector<uint8_t> &d)
{
	if (d.size() != 128 + backupram.size()) return false;
	for (int i = 0; i < 64; i++) eeprom.set_cell(i, uint16_t(d[2 * i] << 8 | d[2 * i + 1]));
	std::copy(d.begin() + 128, d.end(), backupram.begin());
	return true;
}

// ---------------------------------------------------------------- the SH-2 recompiler (docs/step5-recomp.md)

void board::rec_frame()
{
	sh2rec::Rec &r = *rec;
	// each game's map (src/sh2/stv_map.cpp): its program, and the BIOS's boot as it ran before that game
	const bool kids = which_game == game::vfkids, dh = which_game == game::diehard;
	const uint32_t *game_map = dh ? sh2rec::map_diehard : kids ? sh2rec::map_vfkids : sh2rec::map_vfremix;
	const size_t game_count = dh ? sh2rec::map_diehard_count : kids ? sh2rec::map_vfkids_count : sh2rec::map_vfremix_count;
	if (rec_failed) return;
	auto holds = [&](const uint32_t *map, size_t count, size_t short_of = 0) {   // every entry of a map holds an instruction (all but short_of)
		size_t bad = 0;
		for (size_t i = 0; i < count; i++) {
			const uint32_t o = map[i] & 0xfffff;
			if (!sh2rec::valid(uint16_t(wram_h[o] << 8 | wram_h[o + 1])) && ++bad > short_of) return false;
		}
		return true;
	};
	// Which program: the game's once its map's entries all hold instructions (or once it has been made), else the
	// BIOS's boot (its own code in WRAM-H before the game is copied over it), unless STV_REC_NO_BOOT=1
	static const bool no_boot = getenv("STV_REC_NO_BOOT") != nullptr;
	const bool game_in = rec_game || holds(game_map, game_count);
	// the PCs the SH-2s watch (vertex3d's), made into exits to the dispatcher: the code made again when they change
	// (a host turning the 3D models on mid-game). Without it a watch put both CPUs on the interpreter's hooked loop
	// for the whole game: VF Kids and VF Remix with their 3D models crisp ran no native code at all
	{
		std::vector<uint32_t> w;
		for (int c = 0; c < 2; c++)
			if (cpu[c]->watching())
				for (int i = 0; i < 64; i++)
					if (cpu[c]->watched()[i] != 1) w.push_back(cpu[c]->watched()[i]);
		std::sort(w.begin(), w.end());
		w.erase(std::unique(w.begin(), w.end()), w.end());
		if (w != r.hook_pcs) {
			r.hook_pcs = std::move(w);
			if (r.built()) {
				const uint32_t *map = rec_game ? game_map : dh ? sh2rec::map_diehard_boot : kids ? sh2rec::map_vfkids_boot : sh2rec::map_vfremix_boot;
				const size_t count = rec_game ? game_count : dh ? sh2rec::map_diehard_boot_count : kids ? sh2rec::map_vfkids_boot_count : sh2rec::map_vfremix_boot_count;
				sh2rec::Stats st;
				if (r.build(wram_h.data(), map, count, &st))
					fprintf(stderr, "SH-2 recompiler: made again for %zu watched PCs: %zu instructions (%zu native) in %.0f ms (frame %llu)\n",
							r.hook_pcs.size(), st.instructions, st.native, st.ms, (unsigned long long)frame);
				return;
			}
		}
	}
	// the native code against RAM (also catches the host's own writes, which don't come through the bus); made from
	// the boot's program, it is made again from the game's as soon as the game's is in
	if (r.built() && r.recheck() == 0 && (rec_game || !game_in)) return;
	const uint32_t *map = game_in || no_boot ? game_map : dh ? sh2rec::map_diehard_boot : kids ? sh2rec::map_vfkids_boot : sh2rec::map_vfremix_boot;
	const size_t count = game_in || no_boot ? game_count : dh ? sh2rec::map_diehard_boot_count : kids ? sh2rec::map_vfkids_boot_count : sh2rec::map_vfremix_boot_count;
	// not made yet, or the program changed: made once the program's bytes are the same as at the last VBLANK-in
	// (the boot's copies, the test menu's, a patch: finished) and the entries of its map hold instructions
	uint32_t lo = ~0u, hi = 0;
	for (size_t i = 0; i < count; i++) {
		const uint32_t o = map[i] & 0xfffff;
		lo = std::min(lo, o);
		hi = std::max(hi, o);
	}
	hi = std::min<uint32_t>(hi + 0x1000, uint32_t(wram_h.size()));
	uint64_t h = 0x9E3779B97F4A7C15ull ^ uint64_t(map == game_map);
	for (uint32_t o = lo & ~7u; o + 8 <= hi; o += 8) {
		uint64_t v;
		memcpy(&v, &wram_h[o], 8);
		h = (h ^ v) * 0x100000001B3ull;
		h ^= h >> 29;
	}
	const bool same = h == rec_hash;
	rec_hash = h;
	// (the boot's map: all but a twentieth, as two of its entries hold code only later in the boot; a seed that holds
	// none is simply not walked)
	if (!same || (!rec_game && !holds(map, count, map == game_map ? 0 : count / 20))) return;   // (once the game's is made, any program is made again: the code is right for any bytes)
	sh2rec::Stats st;
	const bool again = r.built();
	if (r.build(wram_h.data(), map, count, &st)) {
		fprintf(stderr, "SH-2 recompiler: %s %zu instructions (%zu native) to %zu KB of native code in %.0f ms (frame %llu)\n",
				map != game_map ? "the BIOS's boot recompiled:" : again && rec_game ? "made again (the program changed):" : "recompiled",
				st.instructions, st.native, st.code_bytes / 1024, st.ms, (unsigned long long)frame);
		rec_game = map == game_map;
	} else {
		rec_failed = true;
		fprintf(stderr, "SH-2 recompiler: couldn't recompile the game (no executable memory?): running it on the slower interpreter instead\n");
	}
}

} // namespace stv
