// license:BSD-3-Clause
// copyright-holders:Aaron Giles
// MAME 0.289's attotime (emu/attotime.h, attotime.cpp) and the eminline.h helpers it uses, ported: seconds plus
// attoseconds, with MAME's exact integer arithmetic, so every time the scheduler computes is the reference's.
#pragma once
#include <cstdint>

using attoseconds_t = int64_t;
using seconds_t = int32_t;

constexpr attoseconds_t ATTOSECONDS_PER_SECOND_SQRT = 1'000'000'000;
constexpr attoseconds_t ATTOSECONDS_PER_SECOND = ATTOSECONDS_PER_SECOND_SQRT * ATTOSECONDS_PER_SECOND_SQRT;
constexpr attoseconds_t ATTOSECONDS_PER_MILLISECOND = ATTOSECONDS_PER_SECOND / 1'000;
constexpr attoseconds_t ATTOSECONDS_PER_MICROSECOND = ATTOSECONDS_PER_SECOND / 1'000'000;
constexpr attoseconds_t ATTOSECONDS_PER_NANOSECOND = ATTOSECONDS_PER_SECOND / 1'000'000'000;
constexpr seconds_t ATTOTIME_MAX_SECONDS = 1'000'000'000;

// eminline.h
constexpr uint64_t mulu_32x32(uint32_t a, uint32_t b) { return uint64_t(a) * uint64_t(b); }
constexpr int64_t mul_32x32(int32_t a, int32_t b) { return int64_t(a) * int64_t(b); }
constexpr uint32_t divu_64x32(uint64_t a, uint32_t b) { return uint32_t(a / b); }
constexpr uint32_t divu_64x32_rem(uint64_t a, uint32_t b, uint32_t &remainder)
{
	const uint64_t res = a / b;
	remainder = uint32_t(a - res * b);
	return uint32_t(res);
}

// HZ_TO_ATTOSECONDS for an integer frequency (the CPUs' clocks are integers in MAME)
constexpr attoseconds_t HZ_TO_ATTOSECONDS(uint32_t hz) { return attoseconds_t(ATTOSECONDS_PER_SECOND / hz); }
// ... and for an XTAL value (MAME divides by the double)
inline attoseconds_t HZ_TO_ATTOSECONDS_XTAL(double hz) { return attoseconds_t(double(ATTOSECONDS_PER_SECOND) / hz); }

class attotime
{
public:
	constexpr attotime() noexcept : m_seconds(0), m_attoseconds(0) {}
	constexpr attotime(seconds_t secs, attoseconds_t attos) noexcept : m_seconds(secs), m_attoseconds(attos) {}

	constexpr bool is_zero() const noexcept { return m_seconds == 0 && m_attoseconds == 0; }
	constexpr bool is_never() const noexcept { return m_seconds >= ATTOTIME_MAX_SECONDS; }
	constexpr attoseconds_t attoseconds() const noexcept { return m_attoseconds; }
	constexpr seconds_t seconds() const noexcept { return m_seconds; }
	constexpr attoseconds_t as_attoseconds() const noexcept
	{
		return (m_seconds == 0) ? m_attoseconds
			: (m_seconds == -1) ? (m_attoseconds - ATTOSECONDS_PER_SECOND)
			: (m_seconds > 0) ? ATTOSECONDS_PER_SECOND : -ATTOSECONDS_PER_SECOND;
	}
	double as_double() const noexcept { return double(m_seconds) + double(m_attoseconds) * 1e-18; }

	static constexpr attotime from_seconds(int32_t s) { return attotime(s, 0); }
	static constexpr attotime from_msec(int64_t ms) { return attotime(seconds_t(ms / 1000), (ms % 1000) * (ATTOSECONDS_PER_SECOND / 1000)); }
	static constexpr attotime from_usec(int64_t us) { return attotime(seconds_t(us / 1000000), (us % 1000000) * (ATTOSECONDS_PER_SECOND / 1000000)); }
	static constexpr attotime from_nsec(int64_t ns) { return attotime(seconds_t(ns / 1000000000), (ns % 1000000000) * (ATTOSECONDS_PER_SECOND / 1000000000)); }
	static attotime from_hz(uint32_t f) { return f > 1 ? attotime(0, HZ_TO_ATTOSECONDS(f)) : f == 1 ? attotime(1, 0) : never; }
	static attotime from_ticks(uint64_t ticks, uint32_t frequency)
	{
		if (frequency == 0) return never;
		attoseconds_t attos_per_tick = HZ_TO_ATTOSECONDS(frequency);
		if (ticks < frequency) return attotime(0, attoseconds_t(ticks) * attos_per_tick);
		uint32_t remainder;
		int32_t secs = int32_t(divu_64x32_rem(ticks, frequency, remainder));
		return attotime(secs, attoseconds_t(uint64_t(remainder) * uint64_t(attos_per_tick)));
	}
	uint64_t as_ticks(uint32_t frequency) const
	{
		attotime frac(0, m_attoseconds);
		frac *= frequency;
		uint32_t fracticks = uint32_t(frac.m_seconds);
		return mulu_32x32(uint32_t(m_seconds), frequency) + fracticks;
	}

	static const attotime zero;     // MAME: attotime::zero, attotime::never
	static const attotime never;

	attotime &operator+=(const attotime &r) noexcept
	{
		if (m_seconds >= ATTOTIME_MAX_SECONDS || r.m_seconds >= ATTOTIME_MAX_SECONDS) return *this = never;
		m_attoseconds += r.m_attoseconds;
		m_seconds += r.m_seconds;
		if (m_attoseconds >= ATTOSECONDS_PER_SECOND) { m_attoseconds -= ATTOSECONDS_PER_SECOND; m_seconds++; }
		if (m_seconds >= ATTOTIME_MAX_SECONDS) return *this = never;
		return *this;
	}
	attotime &operator-=(const attotime &r) noexcept
	{
		if (m_seconds >= ATTOTIME_MAX_SECONDS) return *this = never;
		m_attoseconds -= r.m_attoseconds;
		m_seconds -= r.m_seconds;
		if (m_attoseconds < 0) { m_attoseconds += ATTOSECONDS_PER_SECOND; m_seconds--; }
		return *this;
	}
	attotime &operator*=(uint32_t factor)
	{
		if (m_seconds >= ATTOTIME_MAX_SECONDS) return *this = never;
		if (factor == 0) return *this = zero;
		uint32_t attolo;
		uint32_t attohi = divu_64x32_rem(uint64_t(m_attoseconds), ATTOSECONDS_PER_SECOND_SQRT, attolo);
		uint64_t temp = mulu_32x32(attolo, factor);
		uint32_t reslo;
		temp = divu_64x32_rem(temp, ATTOSECONDS_PER_SECOND_SQRT, reslo);
		temp += mulu_32x32(attohi, factor);
		uint32_t reshi;
		temp = divu_64x32_rem(temp, ATTOSECONDS_PER_SECOND_SQRT, reshi);
		temp += mulu_32x32(uint32_t(m_seconds), factor);
		if (temp >= uint64_t(ATTOTIME_MAX_SECONDS)) return *this = never;
		m_seconds = seconds_t(temp);
		m_attoseconds = attoseconds_t(reslo) + mul_32x32(int32_t(reshi), int32_t(ATTOSECONDS_PER_SECOND_SQRT));
		return *this;
	}
	attotime &operator/=(uint32_t factor)
	{
		if (m_seconds >= ATTOTIME_MAX_SECONDS) return *this = never;
		if (factor == 0) return *this;
		uint32_t attolo;
		uint32_t attohi = divu_64x32_rem(uint64_t(m_attoseconds), ATTOSECONDS_PER_SECOND_SQRT, attolo);
		uint32_t remainder;
		m_seconds = seconds_t(divu_64x32_rem(uint64_t(m_seconds), factor, remainder));
		uint64_t temp = uint64_t(int64_t(attohi)) + mulu_32x32(remainder, ATTOSECONDS_PER_SECOND_SQRT);
		uint32_t reshi = divu_64x32_rem(temp, factor, remainder);
		temp = attolo + mulu_32x32(remainder, ATTOSECONDS_PER_SECOND_SQRT);
		uint32_t reslo = divu_64x32_rem(temp, factor, remainder);
		m_attoseconds = attoseconds_t(reslo) + attoseconds_t(mulu_32x32(reshi, ATTOSECONDS_PER_SECOND_SQRT));
		if (remainder >= factor / 2)
			if (++m_attoseconds >= ATTOSECONDS_PER_SECOND) { m_attoseconds = 0; m_seconds++; }
		return *this;
	}

	seconds_t m_seconds;
	attoseconds_t m_attoseconds;
};
inline const attotime attotime::zero(0, 0);
inline const attotime attotime::never(ATTOTIME_MAX_SECONDS, 0);

inline attotime operator+(const attotime &l, const attotime &r) noexcept
{
	attotime res;
	if (l.m_seconds >= ATTOTIME_MAX_SECONDS || r.m_seconds >= ATTOTIME_MAX_SECONDS) return attotime::never;
	res.m_attoseconds = l.m_attoseconds + r.m_attoseconds;
	res.m_seconds = l.m_seconds + r.m_seconds;
	if (res.m_attoseconds >= ATTOSECONDS_PER_SECOND) { res.m_attoseconds -= ATTOSECONDS_PER_SECOND; res.m_seconds++; }
	if (res.m_seconds >= ATTOTIME_MAX_SECONDS) return attotime::never;
	return res;
}
inline attotime operator-(const attotime &l, const attotime &r) noexcept
{
	attotime res;
	if (l.m_seconds >= ATTOTIME_MAX_SECONDS) return attotime::never;
	res.m_attoseconds = l.m_attoseconds - r.m_attoseconds;
	res.m_seconds = l.m_seconds - r.m_seconds;
	if (res.m_attoseconds < 0) { res.m_attoseconds += ATTOSECONDS_PER_SECOND; res.m_seconds--; }
	return res;
}
inline attotime operator*(const attotime &l, uint32_t f) { attotime r = l; r *= f; return r; }
inline attotime operator/(const attotime &l, uint32_t f) { attotime r = l; r /= f; return r; }
inline bool operator==(const attotime &l, const attotime &r) noexcept { return l.m_seconds == r.m_seconds && l.m_attoseconds == r.m_attoseconds; }
inline bool operator!=(const attotime &l, const attotime &r) noexcept { return !(l == r); }
inline bool operator<(const attotime &l, const attotime &r) noexcept { return l.m_seconds < r.m_seconds || (l.m_seconds == r.m_seconds && l.m_attoseconds < r.m_attoseconds); }
inline bool operator<=(const attotime &l, const attotime &r) noexcept { return l.m_seconds < r.m_seconds || (l.m_seconds == r.m_seconds && l.m_attoseconds <= r.m_attoseconds); }
inline bool operator>(const attotime &l, const attotime &r) noexcept { return r < l; }
inline bool operator>=(const attotime &l, const attotime &r) noexcept { return r <= l; }
