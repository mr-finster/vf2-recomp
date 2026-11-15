// license:BSD-3-Clause
// copyright-holders:Aaron Giles
// MAME 0.289's scheduler (emu/schedule.cpp: emu_timer, device_scheduler) and the parts of device_execute_interface
// (emu/diexec.cpp) it drives: local time, slices, abort, suspend/resume, triggers and the synchronized input-line
// queues. Ported so that devices run in the reference's order, for the reference's cycles, and timers fire in its
// order (equal expiry times keep insertion order, as MAME's list does).
#pragma once
#include "attotime.h"
#include <functional>
#include <string>
#include <vector>

namespace emu {

class scheduler;

constexpr int CLEAR_LINE = 0, ASSERT_LINE = 1, HOLD_LINE = 2;
constexpr int MAX_INPUT_LINES = 64 + 3;
constexpr int INPUT_LINE_NMI = MAX_INPUT_LINES - 3;
constexpr int INPUT_LINE_RESET = MAX_INPUT_LINES - 2;
constexpr int INPUT_LINE_HALT = MAX_INPUT_LINES - 1;

constexpr uint32_t SUSPEND_REASON_HALT = 0x0001, SUSPEND_REASON_RESET = 0x0002, SUSPEND_REASON_SPIN = 0x0004,
	SUSPEND_REASON_TRIGGER = 0x0008, SUSPEND_REASON_DISABLE = 0x0010, SUSPEND_REASON_TIMESLICE = 0x0020,
	SUSPEND_REASON_CLOCK = 0x0040, SUSPEND_ANY_REASON = ~0u;

// emu_timer
class timer
{
public:
	void adjust(attotime start_delay, int32_t param = 0, const attotime &period = attotime::never) noexcept;
	void reset() { adjust(attotime::never); }
	bool enable(bool enable = true) noexcept;
	bool enabled() const { return m_enabled; }
	attotime elapsed() const noexcept;
	attotime remaining() const noexcept;
	attotime expire() const { return m_expire; }
	int32_t param() const { return m_param; }

	std::string name;   // for diagnostics

private:
	friend class scheduler;
	timer &init(scheduler &s, std::function<void(int32_t)> cb, attotime start_delay, int32_t param, bool temporary);
	void schedule_next_period() noexcept;
	scheduler *m_scheduler = nullptr;
	timer *m_next = nullptr, *m_prev = nullptr;
	std::function<void(int32_t)> m_callback;
	int32_t m_param = 0;
	bool m_enabled = false, m_temporary = false;
	attotime m_period, m_start, m_expire = attotime::never;
};

// device_execute_interface (the scheduling half)
class exec_device
{
public:
	virtual ~exec_device() = default;
	virtual void execute_run() = 0;                     // runs until *icountptr <= 0
	virtual void execute_set_input(int line, int state) = 0;
	virtual void execute_reset() = 0;                   // the device's reset (RESET line released)
	virtual uint32_t execute_min_cycles() const { return 1; }
	virtual int default_irq_vector(int line) const { return 0; }   // MAME's execute_default_irq_vector
	virtual bool input_edge_triggered(int line) const { return false; }

	void set_clock(uint32_t clock);                     // interface_clock_changed (MAME's set_unscaled_clock path)
	uint32_t clock() const { return m_clock; }
	attotime local_time() const noexcept;
	uint64_t total_cycles() const noexcept;
	bool executing() const noexcept;
	void abort_timeslice() noexcept;
	void adjust_icount(int delta) { *m_icountptr += delta; }
	void eat_cycles(int cycles) { if (executing()) { if (cycles > *m_icountptr) cycles = *m_icountptr; *m_icountptr -= cycles; } }
	void suspend(uint32_t reason, bool eatcycles);
	void resume(uint32_t reason);
	bool suspended(uint32_t reason = SUSPEND_ANY_REASON) const { return (m_nextsuspend & reason) != 0; }
	void suspend_until_trigger(int trigid, bool eatcycles);
	void spin_until_trigger(int trigid) { suspend_until_trigger(trigid, true); }
	void trigger(int trigid);
	attotime cycles_to_attotime(uint64_t cycles) const { return attotime::from_ticks(cycles, m_cycles_per_second); }
	uint64_t attotime_to_cycles(const attotime &d) const { return d.as_ticks(m_cycles_per_second); }
	attoseconds_t minimum_quantum() const;
	// interface_pre_reset / interface_post_reset (a device reset: resume, zero the cycle count; reset the inputs)
	void pre_reset() { m_totalcycles = 0; if (m_clock != 0) resume(SUSPEND_ANY_REASON); }
	void post_reset() { for (auto &in : m_input) in.reset(); }
	void full_reset() { pre_reset(); execute_reset(); post_reset(); }

	// device_execute_interface::set_input_line(_and_vector): goes through the synchronized event queue
	void set_input_line(int line, int state) { m_input[line].set_state_synced(state, -1); }
	void set_input_line_and_vector(int line, int state, int vector) { m_input[line].set_state_synced(state, vector); }
	int input_state(int line) const { return m_input[line].m_curstate; }
	// what the CPU asks when it takes an external interrupt (standard_irq_callback's default part: HOLD_LINE clears)
	int acknowledge_irq(int line) { return m_input[line].default_irq_callback(); }

	std::string m_tag;
	const char *tag() const { return m_tag.c_str(); }
	int *m_icountptr = nullptr;
	scheduler *sched() const { return m_scheduler; }

private:
	friend class scheduler;
	struct device_input
	{
		exec_device *m_execute = nullptr;
		int m_linenum = 0;
		int m_stored_vector = 0, m_curvector = 0, m_curstate = CLEAR_LINE, m_qindex = 0;
		int32_t m_queue[32] = {};
		void reset() { m_curvector = m_stored_vector = m_execute->default_irq_vector(m_linenum); }
		void set_state_synced(int state, int vector);
		void empty_event_queue(int32_t);
		int default_irq_callback();
	};
	scheduler *m_scheduler = nullptr;
	exec_device *m_nextexec = nullptr;
	device_input m_input[MAX_INPUT_LINES];
	uint32_t m_suspend = 0, m_nextsuspend = 0;
	bool m_eatcycles = false, m_nexteatcycles = false;
	int m_trigger = 0;
	int m_inttrigger = 0;
	int m_cycles_running = 0, m_cycles_stolen = 0;
	uint64_t m_totalcycles = 0;
	attotime m_localtime;
	uint32_t m_clock = 0, m_cycles_per_second = 0, m_divisor = 0;
	attoseconds_t m_attoseconds_per_cycle = 0;
	uint8_t m_divshift = 0;
	void suspend_resume_changed();
};

// device_scheduler
class scheduler
{
public:
	scheduler();
	~scheduler();
	// devices in MAME's device-tree order
	void add_device(exec_device &d, const std::string &tag, uint32_t clock);
	void set_maximum_quantum(const attotime &q) { m_max_quantum = q; }

	void timeslice();
	attotime time() const noexcept;
	timer *timer_alloc(std::function<void(int32_t)> cb, const std::string &name = "");
	void timer_set(const attotime &duration, std::function<void(int32_t)> cb, int32_t param = 0);
	void synchronize(std::function<void(int32_t)> cb = nullptr, int32_t param = 0);
	void abort_timeslice() noexcept { if (m_executing_device) m_executing_device->abort_timeslice(); }
	void trigger(int trigid, const attotime &after = attotime::zero);
	void add_quantum(const attotime &quantum, const attotime &duration);
	void perfect_quantum(const attotime &duration) { add_quantum(attotime::zero, duration); }
	void eat_all_cycles() { for (auto *e = m_execute_list; e; e = e->m_nextexec) e->eat_cycles(1000000000); }
	void suspend_resume_changed() { m_suspend_changes_pending = true; }
	void compute_perfect_interleave();
	exec_device *currently_executing() const { return m_executing_device; }
	const timer *first_timer() const { return m_timer_list; }

private:
	friend class timer;
	friend class exec_device;
	struct quantum_slot { attoseconds_t m_actual = 0, m_requested = 0; attotime m_expire; };
	void rebuild_execute_list();
	void apply_suspend_changes();
	void execute_timers();
	timer &timer_list_insert(timer &t);
	timer &timer_list_remove(timer &t);
	timer *alloc_timer();
	void reclaim(timer *t);

	std::vector<exec_device *> m_devices;
	exec_device *m_executing_device = nullptr;
	exec_device *m_execute_list = nullptr;
	attotime m_basetime;
	timer *m_timer_list = nullptr;
	timer *m_inactive_timers = nullptr;
	timer *m_callback_timer = nullptr;
	bool m_callback_timer_modified = false;
	attotime m_callback_timer_expire_time;
	bool m_suspend_changes_pending = true;
	attoseconds_t m_quantum_minimum = ATTOSECONDS_PER_NANOSECOND / 1000;
	std::vector<quantum_slot> m_quantum_list;      // ordered, smallest requested first (MAME's simple_list)
	attotime m_max_quantum = attotime::from_hz(60);
	std::vector<timer *> m_free_timers;
	std::vector<timer *> m_all_timers;
};

} // namespace emu
