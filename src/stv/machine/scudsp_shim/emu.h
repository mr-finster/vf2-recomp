// license:BSD-3-Clause
// copyright-holders:Aaron Giles
// Stand-in for MAME's emu.h, for MAME 0.289's SCU DSP (third_party/mame/scudsp, unchanged) only. Its cpu_device is
// a thin layer over our port of MAME's device_execute_interface (src/emu/sched.h): the DSP's icount is the
// scheduler's, and set_input_line goes through the same synchronized input queue as MAME's, so the RESET line the
// DSP and its host raise and drop takes effect when MAME's does. Its program and data spaces are 256 words of RAM
// each (program_map / data_map).
#pragma once
#include "../../emu/sched.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using u8 = uint8_t;   using s8 = int8_t;
using u16 = uint16_t; using s16 = int16_t;
using u32 = uint32_t; using s32 = int32_t;
using u64 = uint64_t; using s64 = int64_t;
using offs_t = uint32_t;

using emu::CLEAR_LINE; using emu::ASSERT_LINE; using emu::INPUT_LINE_RESET;
enum { AS_PROGRAM = 0, AS_DATA = 1 };
enum { STATE_GENPC = -1, STATE_GENPCBASE = -2, STATE_GENFLAGS = -3 };
enum endianness_t { ENDIANNESS_LITTLE, ENDIANNESS_BIG };
#define ATTR_COLD
#define NAME(x) x, #x
#define FUNC(x) &x, #x
#define COMBINE_DATA(varptr) (*(varptr) = (*(varptr) & ~mem_mask) | (data & mem_mask))
#define ACCESSING_BITS_0_15 ((mem_mask & 0x0000ffffU) != 0)
#define ACCESSING_BITS_16_31 ((mem_mask & 0xffff0000U) != 0)
#define DECLARE_DEVICE_TYPE(Type, Class)
#define DEFINE_DEVICE_TYPE(Type, Class, ShortName, FullName)
template <typename T, typename U> constexpr T BIT(T x, U n) noexcept { return (x >> n) & T(1); }
namespace util {
template <typename T, typename U> constexpr std::make_signed_t<T> sext(T value, U width) noexcept
{ return std::make_signed_t<T>(value << (8 * sizeof(value) - width)) >> (8 * sizeof(value) - width); }
class disasm_interface { public: virtual ~disasm_interface() = default; };
}
// eminline.h
constexpr u32 rotl_32(u32 val, int shift) noexcept { shift &= 31; return shift ? (val << shift) | (val >> (32 - shift)) : val; }
constexpr u32 rotr_32(u32 val, int shift) noexcept { shift &= 31; return shift ? (val >> shift) | (val << (32 - shift)) : val; }
template <typename... A> void popmessage(const char *, A...) {}
template <typename... A> [[noreturn]] void fatalerror(const char *fmt, A... a)
{
	char buf[256];
	if constexpr (sizeof...(A) == 0) std::snprintf(buf, sizeof buf, "%s", fmt);
	else std::snprintf(buf, sizeof buf, fmt, a...);
	throw std::runtime_error(buf);
}
template <typename... A> std::string string_format(const char *, A...) { return {}; }
constexpr int SCUDSP = 0;

struct machine_config {};
class device_t;
struct running_machine { bool side_effects_disabled() const { return false; } };

struct address_map_constructor { template <typename... A> address_map_constructor(A...) {} };
struct address_space_config { template <typename... A> address_space_config(A...) {} };
struct address_map { struct entry { void ram() {} }; entry operator()(offs_t, offs_t) { return {}; } };
struct device_state_entry
{
	int index() const { return 0; }
	device_state_entry &formatstr(const char *) { return *this; }
	device_state_entry &noshow() { return *this; }
};
struct device_memory_interface { using space_config_vector = std::vector<std::pair<int, const address_space_config *>>; };

// a space of 256 32-bit words (map(0x00, 0xff).ram())
struct address_space
{
	u32 ram[0x100] = {};
	u32 read_dword(offs_t a) const { return ram[a & 0xff]; }
	void write_dword(offs_t a, u32 d) { ram[a & 0xff] = d; }
};

// devcb: a function the board binds; bind() returns a setter that points back
template <typename F> struct devcb_fn
{
	std::function<F> fn;
	struct binder { devcb_fn *t; void set(std::function<F> f) { t->fn = std::move(f); } };
	binder bind() { return { this }; }
	bool isunset() const { return !fn; }
};
struct devcb_write_line : devcb_fn<void(int)>
{
	explicit devcb_write_line(device_t &) {}
	void operator()(int state) { if (fn) fn(state); }
};
struct devcb_read16 : devcb_fn<u16(offs_t, u16)>
{
	devcb_read16(device_t &, u16 unmap) : m_unmap(unmap) {}
	u16 operator()(offs_t offset) { return fn ? fn(offset, 0xffff) : m_unmap; }
	u16 m_unmap;
};
struct devcb_write16 : devcb_fn<void(offs_t, u16, u16)>
{
	explicit devcb_write16(device_t &) {}
	void operator()(offs_t offset, u16 data) { if (fn) fn(offset, data, 0xffff); }
};

class device_t
{
public:
	virtual ~device_t() = default;
	running_machine &machine() { return m_machine; }
	template <typename... A> void logerror(const char *, A...) const {}
	template <typename T> void save_item(T &&, const char *, int = 0) {}
protected:
	running_machine m_machine;
};

// cpu_device over our execute device
class cpu_device : public device_t, public emu::exec_device
{
public:
	using space_config_vector = device_memory_interface::space_config_vector;
	cpu_device(const machine_config &, int, const char *, device_t *, u32) {}
	void start() { device_start(); }
	void execute_reset() override { device_reset(); }   // device().reset() when RESET is released
	std::function<void(offs_t)> on_instruction;          // the debugger's hook, for traces
	uint64_t instructions_run = 0;                       // (counted here: a call each instruction cost more than the DSP's work)
protected:
	virtual void device_start() {}
	virtual void device_reset() {}
	virtual u32 execute_max_cycles() const noexcept { return 1; }
	virtual space_config_vector memory_space_config() const { return {}; }
	virtual void state_string_export(const device_state_entry &, std::string &) const {}
	virtual std::unique_ptr<util::disasm_interface> create_disassembler() { return nullptr; }
	address_space &space(int n) { return n == AS_DATA ? m_data_space : m_program_space; }
	void set_icountptr(int &icount) { m_icountptr = &icount; }
	void debugger_instruction_hook(offs_t pc) { instructions_run++; if (on_instruction) on_instruction(pc); }
	template <typename T> device_state_entry &state_add(int, const char *, T &) { return m_state; }
private:
	address_space m_program_space, m_data_space;
	device_state_entry m_state;
};
