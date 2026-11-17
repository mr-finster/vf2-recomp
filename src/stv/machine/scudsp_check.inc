// Checking the SCU DSP's native code against MAME's interpreter (scudsp_port.h), included by scudsp_port.cpp: the
// whole state, a test SCU on each side, made-up vectors and the start-up self-check. No game data: every vector is
// made up here (tools/scudspdiff takes real states from a run and keeps them out of git).
#include <stdexcept>

namespace stv {

bool scudsp_state::operator==(const scudsp_state &o) const { return diff(o).empty(); }

std::string scudsp_state::diff(const scudsp_state &o) const
{
	std::string s;
	char t[96];
	auto f = [&](const char *n, unsigned long long a, unsigned long long b) {
		if (a == b) return;
		snprintf(t, sizeof t, "%s%s %llX/%llX", s.empty() ? "" : ", ", n, a, b);
		s += t;
	};
	f("PC", pc, o.pc); f("RA", ra, o.ra);
	for (int i = 0; i < 4; i++) { char n[8]; snprintf(n, sizeof n, "CT%d", i); f(n, ct[i], o.ct[i]); }
	f("DELAY", delay, o.delay); f("TOP", top, o.top); f("update_mul", update_mul, o.update_mul); f("LOP", lop, o.lop);
	f("flags", flags, o.flags); f("RX", rx, o.rx); f("RY", ry, o.ry); f("PL", pl, o.pl); f("ACL", acl, o.acl);
	f("RA0", ra0, o.ra0); f("WA0", wa0, o.wa0); f("PH", ph, o.ph); f("ACH", ach, o.ach);
	f("MUL", uint64_t(mul), uint64_t(o.mul)); f("ALU", uint64_t(alu), uint64_t(o.alu));
	f("dma.src", dma.src, o.dma.src); f("dma.dst", dma.dst, o.dma.dst); f("dma.add", dma.add, o.dma.add);
	f("dma.size", dma.size, o.dma.size); f("dma.update", dma.update, o.dma.update); f("dma.ex", dma.ex, o.dma.ex);
	f("dma.dir", dma.dir, o.dma.dir); f("dma.count", dma.count, o.dma.count);
	f("icount", uint32_t(icount), uint32_t(o.icount));
	for (int i = 0; i < 256; i++) if (program[i] != o.program[i]) { f("program word", i, i); break; }
	for (int i = 0; i < 256; i++)
		if (data[i] != o.data[i]) {
			snprintf(t, sizeof t, "%sdata[%02X] %08X/%08X", s.empty() ? "" : ", ", i, data[i], o.data[i]);
			s += t;
			break;
		}
	return s;
}

namespace {

uint32_t dsp_mix(uint32_t a, uint32_t b)
{
	uint32_t x = a * 0x9E3779B1u ^ (b * 0x85EBCA6Bu + 0x165667B1u);
	x ^= x >> 15;
	x *= 0x2C1B3C6Du;
	x ^= x >> 12;
	return x;
}

// One side: a DSP on its own scheduler (END's RESET line goes through its queue, as on the board), and a made-up
// SCU: DMA reads a hash of the address and how many accesses came before, every access logged; the end interrupt
// sometimes ends the slice there (as the board's synchronize does)
struct dsp_side
{
	emu::scheduler sched;
	std::unique_ptr<scudsp_port> d = make_scudsp();
	struct ev
	{
		uint32_t kind, a, v;
		bool operator==(const ev &o) const { return kind == o.kind && a == o.a && v == o.v; }
	};
	std::vector<ev> log;
	uint32_t n = 0;
	explicit dsp_side(bool native)
	{
		sched.add_device(d->exec(), ":scudsp", 14318181);
		d->start_device();
		d->set_native(native);
		d->out_irq = [this](int st) {
			log.push_back({ 0, uint32_t(st), 0 });
			if (dsp_mix(0x1234, n++) % 3 == 0) *d->exec().m_icountptr = 0;
		};
		d->in_dma = [this](uint32_t a, uint16_t m) -> uint16_t {
			const uint16_t v = uint16_t(dsp_mix(a, n++));
			log.push_back({ 1, a, uint32_t(v) << 16 | m });
			return v;
		};
		d->out_dma = [this](uint32_t a, uint16_t v, uint16_t m) { n++; log.push_back({ 2, a, uint32_t(v) << 16 | m }); };
	}
	// one slice; the exception's text if MAME's loop threw (the illegal group)
	std::string run()
	{
		try { d->exec().execute_run(); }
		catch (const std::exception &e) { return e.what(); }
		return std::string();
	}
};

struct dsp_pair
{
	dsp_side I{ false }, R{ true };
	uint32_t rnd;
	explicit dsp_pair(uint64_t seed) : rnd(uint32_t(seed * 2654435761u + 1)) {}
	uint32_t next() { rnd ^= rnd << 13; rnd ^= rnd >> 17; rnd ^= rnd << 5; return rnd; }

	// both from s, in slices: the first s.icount long, then `more` random ones; "" if the same throughout
	std::string run(const scudsp_state &s0, int more, uint64_t *cycles, uint64_t *native_runs)
	{
		I.d->put_state(s0);
		R.d->put_state(s0);
		I.log.clear(); R.log.clear(); I.n = R.n = 0;
		const uint64_t i0 = I.d->instructions(), r0 = R.d->instructions();
		scudsp_state a, b;
		for (int k = 0; k <= more; k++) {
			if (k) {
				const int32_t budget = (next() % 4 == 0) ? int32_t(1 + next() % 300) : int32_t(1 + next() % 24);
				*I.d->exec().m_icountptr = budget;
				*R.d->exec().m_icountptr = budget;
			}
			const int32_t before = *I.d->exec().m_icountptr;
			const std::string ei = I.run(), er = R.run();
			if (ei != er) return "slice " + std::to_string(k) + ": thrown '" + ei + "' / '" + er + "'";
			I.d->get_state(a);
			R.d->get_state(b);
			if (!(a == b)) return "slice " + std::to_string(k) + ": " + a.diff(b);
			if (!(I.log == R.log)) return "slice " + std::to_string(k) + ": SCU accesses differ";
			if (I.d->instructions() - i0 != R.d->instructions() - r0) return "slice " + std::to_string(k) + ": instruction counts differ";
			if (cycles) *cycles += uint64_t(int64_t(before) - a.icount);
			if (!ei.empty()) break;
		}
		if (native_runs) (*native_runs)++;
		return std::string();
	}
	void random_state(scudsp_state &s, bool short_dma = false)
	{
		s.ra = uint8_t(next());
		for (int i = 0; i < 4; i++) s.ct[i] = uint8_t(next() & 0x3f);
		s.top = uint8_t(next());
		s.update_mul = uint8_t(next() & 1);
		s.lop = (next() % 4) ? uint16_t(next() % 4) : uint16_t(next());
		s.flags = (next() & 0x00ff8000) | (next() & 0x06000000);
		s.rx = next(); s.ry = next(); s.pl = next(); s.acl = next(); s.ra0 = next(); s.wa0 = next() & 0x3fffff;
		s.ph = uint16_t(next()); s.ach = uint16_t(next());
		s.mul = int64_t(uint64_t(next()) << 32 | next());
		s.alu = int64_t(uint64_t(next()) << 32 | next());
		if (next() % 2) s.alu = (s.alu << 16) >> 16;
		s.dma = { next(), next(), uint16_t(next()), uint16_t(next()), uint16_t(next() & 1), 0, uint16_t(next() & 1), uint16_t(next()) };
		for (auto &w : s.data) w = next();
		if (short_dma && next() % 8) for (auto &w : s.data) w &= 0x1ff;   // (DMA sizes from the RAM: mostly short)
	}
	// a word to fill a program with: mostly ALU, some MVI, DMA of a few words, END
	uint32_t filler()
	{
		const uint32_t r = next() % 16;
		if (r < 10) return next() & 0x3fffffff;
		if (r < 13) return 0x80000000u | (next() & 0x3fffffff);
		if (r < 15) return 0xC0000000u | (next() & 0x0fffdf0f);   // DMA, size from the opcode (<= 15)
		return 0xF0000000u | (next() & 0x0fffffff);
	}
	// a word that changes the flow: JMP (often unconditional), LPS, BTM, MVI to PC
	uint32_t branch()
	{
		switch (next() % 6) {
		case 0: return 0xD0000000u | (next() & 0x0007ffff & ~0x3f80000u);
		case 1: return 0xD0000000u | (next() & 0x03ffffff);
		case 2: return 0xE8000000u | (next() & 0x07ffffff);
		case 3: return 0xE0000000u | (next() & 0x07ffffff);
		case 4: return 0xB0000000u | (next() & 0x01ffffff);
		default: return 0xB2000000u | (next() & 0x01ffffff);
		}
	}
};

// the opcodes of a kind (see scudsp_port.h), every stride-th
std::vector<uint32_t> dsp_kind_ops(int kind, uint32_t stride, dsp_pair &p)
{
	std::vector<uint32_t> v;
	stride = stride ? stride : 1;
	auto each = [&](uint32_t n, auto f) { for (uint32_t i = 0; i < n; i += stride) v.push_back(f(i)); };
	switch (kind) {
	case 0: each(1u << 22, [&](uint32_t i) { return i << 8 | (p.next() & 0xff); }); break;
	case 1: each(1u << 11, [&](uint32_t i) { return 0x80000000u | i << 19 | (p.next() & 0x7ffff); }); break;
	case 2: each(1u << 10, [&](uint32_t i) { return 0xC0000000u | (p.next() & 0x0ffc0000) | i << 8 | (p.next() & 0xff); }); break;
	case 3: each(1u << 7, [&](uint32_t i) { return 0xD0000000u | (p.next() & 0x0c07ffff) | i << 19; }); break;
	case 4: each(1u << 9, [&](uint32_t i) { return 0xE0000000u | (i & 1) << 27 | (p.next() & 0x07ffffff); }); break;
	case 5: each(1u << 9, [&](uint32_t i) { return 0xF0000000u | (i & 1) << 27 | (p.next() & 0x07ffffff); }); break;
	case 6: each(64, [&](uint32_t) { return 0x40000000u | (p.next() & 0x3fffffff); }); break;
	default: break;
	}
	return v;
}

} // namespace

scudsp_counts scudsp_check_kind(int kind, uint32_t stride, int per, uint64_t seed)
{
	scudsp_counts c;
	std::unique_ptr<dsp_pair> p = std::make_unique<dsp_pair>(seed);
	const std::vector<uint32_t> ops = dsp_kind_ops(kind, stride, *p);
	// programs of 85 triples: a branch, the opcode under test (its slot), a filler
	for (size_t g = 0; g < ops.size(); g += 85) {
		if (c.programs % 64 == 63) p = std::make_unique<dsp_pair>(seed + c.programs);   // (fresh sides now and then: END's queued events)
		scudsp_state s{};
		for (auto &w : s.program) w = p->filler();
		const size_t n = std::min<size_t>(85, ops.size() - g);
		for (size_t i = 0; i < n; i++) {
			s.program[3 * i] = p->branch();
			s.program[3 * i + 1] = ops[g + i];
		}
		c.programs++;
		for (size_t i = 0; i < n; i++)
			for (int k = 0; k < per; k++) {
				p->random_state(s, kind == 2);
				const uint32_t at = uint32_t(3 * i + 1);
				switch (k % 3) {
				case 0: s.pc = uint8_t(at); s.delay = 0; break;               // at its own address
				case 1: s.pc = uint8_t(at - 1); s.delay = 0; s.lop |= 1; break;   // after the branch (its slot when taken)
				default: s.pc = uint8_t(p->next()); s.delay = uint8_t(at); break; // entered in the slot
				}
				s.icount = int32_t(1 + p->next() % 24);
				const std::string why = p->run(s, 1 + int(p->next() % 3), &c.cycles, &c.vectors_native);
				if (why.empty()) c.pass++;
				else {
					c.fail++;
					if (c.first_fails.size() < 20) {
						char t[64];
						snprintf(t, sizeof t, "opcode %08X (start %d): ", ops[g + i], k % 3);
						c.first_fails.push_back(t + why);
					}
				}
			}
	}
	return c;
}

void scudsp_check_state(const scudsp_state &s, int cycles, uint64_t seed, scudsp_counts &c)
{
	static std::unique_ptr<dsp_pair> p;
	static uint64_t uses = 0;
	if (!p || ++uses % 256 == 0) p = std::make_unique<dsp_pair>(seed);
	scudsp_state x = s;
	if (x.icount <= 0) x.icount = 1;
	const int more = std::max(0, cycles / 40);
	const std::string why = p->run(x, more, &c.cycles, &c.vectors_native);
	if (why.empty()) c.pass++;
	else {
		c.fail++;
		if (c.first_fails.size() < 20) {
			char t[64];
			snprintf(t, sizeof t, "PC %02X delay %02X: ", s.pc, s.delay);
			c.first_fails.push_back(t + why);
		}
	}
}

bool scudsp_self_check(std::string &why)
{
	static const struct { int kind; uint32_t stride; int per; } plan[] = {
		{ 0, 16411, 3 }, { 1, 31, 3 }, { 2, 63, 3 }, { 3, 7, 3 }, { 4, 31, 3 }, { 5, 31, 3 }, { 6, 16, 3 },
	};
	for (const auto &k : plan) {
		const scudsp_counts c = scudsp_check_kind(k.kind, k.stride, k.per, 7 + uint64_t(k.kind));
		if (c.fail) { why = c.first_fails.empty() ? "a vector differs" : c.first_fails[0]; return false; }
	}
	return true;
}

} // namespace stv
