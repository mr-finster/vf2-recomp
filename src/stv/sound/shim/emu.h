// license:BSD-3-Clause
// copyright-holders:Olivier Galibert, Aaron Giles
// Stand-in for MAME's emu.h, for MAME 0.289's SCSP (third_party/mame/scsp, unchanged) only: the device framework
// the chip's files use, reduced to what they call. The machine's services (scheduler time and timers, the sound
// RAM, machine().rand(), the interrupt lines) come from an scsp_host the board provides (see ../scsp_port.h).
// Behaviour kept from MAME: emu_timer is our port of MAME's scheduler timer; a stream update makes the samples
// up to the scheduler's current time, by sound_stream::update's rule; device_rom_interface's reads are its
// cache's (16-bit words at even addresses, big-endian).
#pragma once
#include "../../emu/attotime.h"
#include "../../emu/sched.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using u8 = uint8_t;   using s8 = int8_t;
using u16 = uint16_t; using s16 = int16_t;
using u32 = uint32_t; using s32 = int32_t;
using u64 = uint64_t; using s64 = int64_t;
using offs_t = uint32_t;

constexpr int CLEAR_LINE = 0, ASSERT_LINE = 1, HOLD_LINE = 2;
#define ATTR_COLD
#define NAME(x) x, #x
#define FUNC(x) &x, #x
#define TIMER_CALLBACK_MEMBER(name) void name(s32 param)
#define COMBINE_DATA(varptr) (*(varptr) = (*(varptr) & ~mem_mask) | (data & mem_mask))
#define DECLARE_DEVICE_TYPE(Type, Class)
#define DEFINE_DEVICE_TYPE(Type, Class, ShortName, FullName)
template <typename T, typename U> constexpr T BIT(T x, U n) noexcept { return (x >> n) & T(1); }
namespace util {
template <typename T, typename U> constexpr std::make_signed_t<T> sext(T value, U width) noexcept
{ return std::make_signed_t<T>(value << (8 * sizeof(value) - width)) >> (8 * sizeof(value) - width); }
}
template <typename... A> void popmessage(const char *, A...) {}
enum endianness_t { ENDIANNESS_LITTLE, ENDIANNESS_BIG };
using emu_timer = emu::timer;

struct device_t;

// what the board gives the SCSP
struct scsp_host
{
	emu::scheduler *sched = nullptr;
	std::vector<uint8_t> *ram = nullptr;          // the 1 MB sound RAM, big-endian bytes
	std::function<u32()> rand;                    // running_machine::rand
	std::function<void(int, const float *, const float *)> samples;   // made samples (left, right), if wanted
	std::function<void(const char *)> unsupported;                     // a path not ported was taken
};

struct machine_config { scsp_host *host = nullptr; };

struct feature { enum type { SOUND = 1 }; };
using feature_type = feature::type;

struct running_machine
{
	scsp_host *host = nullptr;
	u32 rand() { return host->rand(); }
	std::string describe_context() const { return "scsp"; }
	attotime time() const { return host->sched->time(); }
};

// the 16-bit space the SCSP's DSP and DMA use: the sound RAM, aligned words
struct address_space
{
	scsp_host *host = nullptr;
	u16 read_word(offs_t a) { a &= 0xffffe; auto &r = *host->ram; return u16(r[a] << 8 | r[a + 1]); }
	void write_word(offs_t a, u16 d) { a &= 0xffffe; auto &r = *host->ram; r[a] = u8(d >> 8); r[a + 1] = u8(d); }
};

struct device_t
{
	device_t(const machine_config &mconfig, int, const char *tag, device_t *, u32 clock) : m_machine{ mconfig.host }, m_tag(tag), m_clock(clock) {}
	virtual ~device_t() = default;
	u32 clock() const { return m_clock; }
	const char *tag() const { return m_tag; }
	running_machine &machine() { return m_machine; }
	template <typename T> emu_timer *timer_alloc(void (T::*cb)(s32), const char *name, T *obj)
	{ return m_machine.host->sched->timer_alloc([obj, cb](int32_t p) { (obj->*cb)(p); }, name); }
	template <typename... A> void logerror(const char *, A...) const {}
	template <typename T> void save_item(T &&, const char *, int = 0) {}
	void start() { device_start(); }
	void reset() { device_reset(); }
protected:
	virtual void device_start() {}
	virtual void device_reset() {}
	virtual void device_post_load() {}
	virtual void device_clock_changed() {}
	running_machine m_machine;
	const char *m_tag;
	u32 m_clock;
};
constexpr int SCSP = 0;

// devcb_write8 / devcb_write_line: a function the board binds
struct devcb_write8
{
	explicit devcb_write8(device_t &) {}
	std::function<void(offs_t, u8)> fn;
	struct binder { devcb_write8 *t; void set(std::function<void(offs_t, u8)> f) { t->fn = std::move(f); } };
	binder bind() { return { this }; }   // irq_cb() returns it by value: it must point back
	bool isunset() const { return !fn; }
	void operator()(offs_t offset, u8 data) { if (fn) fn(offset, data); }
};
struct devcb_write_line
{
	explicit devcb_write_line(device_t &) {}
	std::function<void(int)> fn;
	struct binder { devcb_write_line *t; void set(std::function<void(int)> f) { t->fn = std::move(f); } };
	binder bind() { return { this }; }   // irq_cb() returns it by value: it must point back
	bool isunset() const { return !fn; }
	void operator()(int state) { if (fn) fn(state); }
};

// sound_stream: the update rule of MAME 0.289's sound_stream::update (an output-only stream: the SCSP's two inputs
// are unrouted on the ST-V, so they read as silence)
class sound_stream
{
public:
	using sample_t = float;
	sound_stream(device_t &d, scsp_host *h, u32 inputs, u32 outputs, u32 rate, std::function<void(sound_stream &)> cb)
		: m_host(h), m_inputs(inputs), m_outputs(outputs), m_sample_rate(rate), m_callback(std::move(cb)) {}
	void update()
	{
		attotime now = m_host->sched->time();
		if (!is_active() || m_in_update || now.is_zero()) return;
		u64 idx = get_current_sample_index(now);
		m_samples_to_update = s32(idx - m_write_sample + 1);   // MAME: include the current sample
		if (m_samples_to_update > 0)
		{
			m_in_update = true;
			m_out.assign(m_outputs, std::vector<float>(size_t(m_samples_to_update), 0.0f));
			m_callback(*this);
			if (m_host->samples) m_host->samples(m_samples_to_update, m_out[0].data(), m_out[1].data());
			m_write_sample += u64(m_samples_to_update);
			m_in_update = false;
		}
		m_samples_to_update = 0;
	}
	void set_sample_rate(u32 r) { if (r != m_sample_rate) { if (m_host->unsupported) m_host->unsupported("stream sample rate change"); m_sample_rate = r; } }
	u32 sample_rate() const { return m_sample_rate; }
	bool is_active() const { return m_sample_rate != 0; }
	s32 samples() const { return m_samples_to_update; }
	u64 start_index() const { return m_write_sample; }
	void put(s32 output, s32 index, sample_t sample) { m_out[output][index] = sample; }
	void put_int(s32 output, s32 index, s32 sample, s32 max) { put(output, index, sample_t(double(sample) / max)); }
	void put_int_clamp(s32 output, s32 index, s32 sample, s32 maxclamp) { put_int(output, index, std::clamp(sample, -maxclamp, maxclamp - 1), maxclamp); }
	sample_t get(s32, s32) const { return 0.0f; }
	u64 write_sample() const { return m_write_sample; }
private:
	u64 get_current_sample_index(const attotime &now) const
	{
		// now.m_seconds * rate + muldivu_64(now.m_attoseconds, rate, ATTOSECONDS_PER_SECOND)
		unsigned __int128 p = (unsigned __int128)(u64)now.attoseconds() * m_sample_rate;
		return u64(now.seconds()) * m_sample_rate + u64(p / (u64)ATTOSECONDS_PER_SECOND);
	}
	scsp_host *m_host;
	[[maybe_unused]] u32 m_inputs;
	u32 m_outputs, m_sample_rate;
	std::function<void(sound_stream &)> m_callback;
	std::vector<std::vector<float>> m_out;
	u64 m_write_sample = 0;
	s32 m_samples_to_update = 0;
	bool m_in_update = false;
};

class device_sound_interface
{
public:
	device_sound_interface(const machine_config &mconfig, device_t &d) : m_host(mconfig.host), m_dev(d) {}
	virtual ~device_sound_interface() = default;
	void set_output_gain(int, double) {}   // the mix only; no effect on the chip
	// the sound manager's periodic update (sound_manager::streams_update: update_nodeps on every stream)
	void update_streams() { for (auto &s : m_streams) s->update(); }
	sound_stream *stream_alloc(u32 inputs, u32 outputs, u32 rate)
	{
		m_streams.emplace_back(new sound_stream(m_dev, m_host, inputs, outputs, rate, [this](sound_stream &s) { sound_stream_update(s); }));
		return m_streams.back().get();
	}
protected:
	virtual void sound_stream_update(sound_stream &stream) = 0;
private:
	scsp_host *m_host;
	device_t &m_dev;
	std::vector<std::unique_ptr<sound_stream>> m_streams;
};
