// license:BSD-3-Clause
// copyright-holders:Aaron Giles
// See sched.h. Each function names its MAME original; the logic is MAME 0.289's, line for line, minus the debugger,
// the profiler and save states.
#include "sched.h"
#include <algorithm>
#include <cassert>

namespace emu {

// ---------------------------------------------------------------- emu_timer

timer &timer::init(scheduler &s, std::function<void(int32_t)> cb, attotime start_delay, int32_t param, bool temporary)
{
	m_scheduler = &s;
	m_next = m_prev = nullptr;
	m_callback = std::move(cb);
	m_param = param;
	m_temporary = temporary;
	m_period = attotime::never;
	m_start = s.time();
	m_expire = m_start + start_delay;
	m_enabled = !m_expire.is_never();
	s.timer_list_insert(*this);
	if (this == s.m_timer_list) s.abort_timeslice();
	return *this;
}

bool timer::enable(bool enable) noexcept
{
	const bool old = m_enabled;
	if (old != enable)
	{
		m_enabled = enable;
		m_scheduler->timer_list_remove(*this);
		m_scheduler->timer_list_insert(*this);
	}
	return old;
}

void timer::adjust(attotime start_delay, int32_t param, const attotime &period) noexcept
{
	if (m_scheduler->m_callback_timer == this) m_scheduler->m_callback_timer_modified = true;
	m_param = param;
	m_enabled = true;
	if (start_delay.seconds() < 0) start_delay = attotime::zero;
	m_start = m_scheduler->time();
	m_expire = m_start + start_delay;
	m_period = period;
	m_scheduler->timer_list_remove(*this);
	m_scheduler->timer_list_insert(*this);
	if (this == m_scheduler->m_timer_list) m_scheduler->abort_timeslice();
}

attotime timer::elapsed() const noexcept { return m_scheduler->time() - m_start; }

attotime timer::remaining() const noexcept
{
	const attotime curtime = m_scheduler->time();
	if (curtime >= m_expire) return attotime::zero;
	return m_expire - curtime;
}

void timer::schedule_next_period() noexcept
{
	m_start = m_expire;
	m_expire += m_period;
	m_scheduler->timer_list_remove(*this);
	m_scheduler->timer_list_insert(*this);
}

// ---------------------------------------------------------------- device_execute_interface

void exec_device::set_clock(uint32_t clock)
{
	// interface_clock_changed(false): a CPU's clocks_to_cycles is the identity for the SH-2 and the 68000
	m_clock = clock;
	if (clock == 0) { suspend(SUSPEND_REASON_CLOCK, true); return; }
	if (suspended(SUSPEND_REASON_CLOCK)) resume(SUSPEND_REASON_CLOCK);
	m_cycles_per_second = clock;
	m_attoseconds_per_cycle = HZ_TO_ATTOSECONDS(m_cycles_per_second);
	int64_t attos = m_attoseconds_per_cycle;
	m_divshift = 0;
	while (attos >= (int64_t(1) << 31)) { m_divshift++; attos >>= 1; }
	m_divisor = uint32_t(attos);
	if (m_scheduler) m_scheduler->compute_perfect_interleave();
}

bool exec_device::executing() const noexcept { return m_scheduler && m_scheduler->m_executing_device == this; }

attotime exec_device::local_time() const noexcept
{
	if (executing())
	{
		int cycles = m_cycles_running - *m_icountptr;
		return m_localtime + cycles_to_attotime(uint64_t(cycles));
	}
	return m_localtime;
}

uint64_t exec_device::total_cycles() const noexcept
{
	if (executing()) return m_totalcycles + uint64_t(m_cycles_running - *m_icountptr);
	return m_totalcycles;
}

void exec_device::abort_timeslice() noexcept
{
	if (!executing()) return;
	if (m_icountptr && *m_icountptr > 0)
	{
		m_cycles_stolen += *m_icountptr;
		m_cycles_running -= *m_icountptr;
		*m_icountptr = 0;
	}
}

void exec_device::suspend_resume_changed()
{
	m_scheduler->suspend_resume_changed();
	abort_timeslice();
}

void exec_device::suspend(uint32_t reason, bool eatcycles)
{
	m_nextsuspend |= reason;
	m_nexteatcycles = eatcycles;
	suspend_resume_changed();
}

void exec_device::resume(uint32_t reason)
{
	m_nextsuspend &= ~reason;
	suspend_resume_changed();
}

void exec_device::suspend_until_trigger(int trigid, bool eatcycles)
{
	suspend(SUSPEND_REASON_TRIGGER, eatcycles);
	m_trigger = trigid;
}

void exec_device::trigger(int trigid)
{
	abort_timeslice();
	if ((m_nextsuspend & SUSPEND_REASON_TRIGGER) != 0 && m_trigger == trigid)
	{
		resume(SUSPEND_REASON_TRIGGER);
		m_trigger = 0;
	}
}

attoseconds_t exec_device::minimum_quantum() const
{
	if (m_clock == 0) return ATTOSECONDS_PER_SECOND - 1;
	attoseconds_t basetick = m_attoseconds_per_cycle;
	if (basetick == 0) basetick = HZ_TO_ATTOSECONDS(m_clock);
	return basetick * execute_min_cycles();
}

void exec_device::device_input::set_state_synced(int state, int vector)
{
	int event_index = m_qindex++;
	if (event_index >= int(std::size(m_queue)))
	{
		m_qindex--;
		empty_event_queue(0);
		event_index = m_qindex++;
	}
	if (event_index < int(std::size(m_queue)))
	{
		if (vector == -1) vector = m_stored_vector;     // USE_STORED_VECTOR
		m_queue[event_index] = (state & 0xff) | (vector << 8);
		if (event_index == 0)
			m_execute->m_scheduler->synchronize([this](int32_t p) { empty_event_queue(p); });
	}
}

void exec_device::device_input::empty_event_queue(int32_t)
{
	for (int curevent = 0; curevent < m_qindex; curevent++)
	{
		int32_t input_event = m_queue[curevent];
		m_curstate = input_event & 0xff;
		m_curvector = input_event >> 8;
		if (m_linenum == INPUT_LINE_RESET)
		{
			if (m_curstate == ASSERT_LINE)
				m_execute->suspend(SUSPEND_REASON_RESET, true);
			else if (m_execute->suspended(SUSPEND_REASON_RESET))
			{
				m_execute->full_reset();     // MAME: device().reset()
				m_execute->resume(SUSPEND_REASON_RESET);
			}
		}
		else if (m_linenum == INPUT_LINE_HALT)
		{
			if (m_curstate == ASSERT_LINE) m_execute->suspend(SUSPEND_REASON_HALT, true);
			else if (m_curstate == CLEAR_LINE) m_execute->resume(SUSPEND_REASON_HALT);
		}
		else
		{
			switch (m_curstate)
			{
			case HOLD_LINE:
			case ASSERT_LINE: m_execute->execute_set_input(m_linenum, ASSERT_LINE); break;
			case CLEAR_LINE: m_execute->execute_set_input(m_linenum, CLEAR_LINE); break;
			}
			// MAME: signal_interrupt_trigger, "unsuspend any devices waiting on the interrupt"
			if (m_curstate != CLEAR_LINE) m_execute->trigger(m_execute->m_inttrigger);
		}
	}
	m_qindex = 0;
}

int exec_device::device_input::default_irq_callback()
{
	int const vector = m_curvector;
	if (m_curstate == HOLD_LINE)
	{
		m_execute->execute_set_input(m_linenum, CLEAR_LINE);
		m_curstate = CLEAR_LINE;
	}
	return vector;
}

// ---------------------------------------------------------------- device_scheduler

scheduler::scheduler()
{
	// a single never-expiring timer so there is always one in the list
	timer *t = alloc_timer();
	t->init(*this, nullptr, attotime::never, 0, true);
	m_timer_list = &timer_list_remove(*t);
	t->m_next = t->m_prev = nullptr;
}

scheduler::~scheduler() { for (auto *t : m_all_timers) delete t; }

void scheduler::add_device(exec_device &d, const std::string &tag, uint32_t clock)
{
	d.m_scheduler = this;
	d.m_tag = tag;
	d.m_inttrigger = int(m_devices.size()) + 1 + 1000000;   // TRIGGER_INT + device index (unique per device)
	d.m_suspend = SUSPEND_REASON_RESET;                      // interface_pre_start
	for (int line = 0; line < MAX_INPUT_LINES; line++) { d.m_input[line].m_execute = &d; d.m_input[line].m_linenum = line; d.m_input[line].reset(); }
	m_devices.push_back(&d);
	d.set_clock(clock);
}

timer *scheduler::alloc_timer()
{
	if (!m_free_timers.empty()) { timer *t = m_free_timers.back(); m_free_timers.pop_back(); return t; }
	timer *t = new timer;
	m_all_timers.push_back(t);
	return t;
}

void scheduler::reclaim(timer *t) { t->m_callback = nullptr; m_free_timers.push_back(t); }

timer *scheduler::timer_alloc(std::function<void(int32_t)> cb, const std::string &name)
{
	timer *t = alloc_timer();
	t->name = name;
	return &t->init(*this, std::move(cb), attotime::never, 0, false);
}

void scheduler::timer_set(const attotime &duration, std::function<void(int32_t)> cb, int32_t param)
{
	alloc_timer()->init(*this, std::move(cb), duration, param, true).name = "timer_set";
}

void scheduler::synchronize(std::function<void(int32_t)> cb, int32_t param)
{
	alloc_timer()->init(*this, std::move(cb), attotime::zero, param, true).name = "synchronize";
}

attotime scheduler::time() const noexcept
{
	if (m_callback_timer) return m_callback_timer_expire_time;
	return m_executing_device ? m_executing_device->local_time() : m_basetime;
}

void scheduler::trigger(int trigid, const attotime &after)
{
	if (!m_execute_list) rebuild_execute_list();
	if (after != attotime::zero)
		timer_set(after, [this](int32_t id) { trigger(id); }, trigid);
	else
		for (exec_device *e = m_execute_list; e; e = e->m_nextexec) e->trigger(trigid);
}

void scheduler::add_quantum(const attotime &quantum, const attotime &duration)
{
	attotime curtime = time();
	attotime expire = curtime + duration;
	const attoseconds_t quantum_attos = quantum.attoseconds();
	// expire out-of-date quanta; find where to insert (after the last one with requested <= ours)
	int insert_after = -1;
	for (size_t i = 0; i < m_quantum_list.size();)
	{
		if (curtime >= m_quantum_list[i].m_expire) { m_quantum_list.erase(m_quantum_list.begin() + i); continue; }
		if (m_quantum_list[i].m_requested <= quantum_attos) insert_after = int(i);
		i++;
	}
	if (insert_after >= 0 && m_quantum_list[insert_after].m_requested == quantum_attos)
		m_quantum_list[insert_after].m_expire = std::max(m_quantum_list[insert_after].m_expire, expire);
	else
	{
		quantum_slot q;
		q.m_requested = quantum_attos;
		q.m_actual = std::max(quantum_attos, m_quantum_minimum);
		q.m_expire = expire;
		m_quantum_list.insert(m_quantum_list.begin() + (insert_after + 1), q);
	}
}

void scheduler::compute_perfect_interleave()
{
	if (m_devices.empty()) return;
	attoseconds_t smallest = m_devices[0]->minimum_quantum();
	attoseconds_t perfect = ATTOSECONDS_PER_SECOND - 1;
	for (size_t i = 1; i < m_devices.size(); i++)
	{
		attoseconds_t cur = m_devices[i]->minimum_quantum();
		if (cur < smallest) { perfect = smallest; smallest = cur; }
		else if (cur < perfect) perfect = cur;
	}
	if (m_quantum_minimum != perfect)
	{
		m_quantum_minimum = perfect;
		for (auto &q : m_quantum_list) q.m_actual = std::max(q.m_requested, m_quantum_minimum);
	}
}

void scheduler::rebuild_execute_list()
{
	if (m_quantum_list.empty())
		add_quantum(m_max_quantum, attotime::never);
	exec_device **active_tail = &m_execute_list;
	*active_tail = nullptr;
	exec_device *suspend_list = nullptr;
	exec_device **suspend_tail = &suspend_list;
	for (exec_device *e : m_devices)
	{
		e->m_nextexec = nullptr;
		if (e->m_suspend == 0) { *active_tail = e; active_tail = &e->m_nextexec; }
		else { *suspend_tail = e; suspend_tail = &e->m_nextexec; }
	}
	*active_tail = suspend_list;
}

void scheduler::apply_suspend_changes()
{
	uint32_t suspendchanged = 0;
	for (exec_device *e = m_execute_list; e; e = e->m_nextexec)
	{
		suspendchanged |= e->m_suspend ^ e->m_nextsuspend;
		e->m_suspend = e->m_nextsuspend;
		e->m_nextsuspend &= ~SUSPEND_REASON_TIMESLICE;
		e->m_eatcycles = e->m_nexteatcycles;
	}
	if (suspendchanged != 0) rebuild_execute_list();
	else m_suspend_changes_pending = false;
}

void scheduler::timeslice()
{
	if (!m_execute_list) rebuild_execute_list();
	while (m_basetime >= m_quantum_list.front().m_expire)
		m_quantum_list.erase(m_quantum_list.begin());
	while (m_basetime < m_timer_list->m_expire)
	{
		attotime target(m_basetime + attotime(0, m_quantum_list.front().m_actual));
		if (m_timer_list->m_expire < target) target = m_timer_list->m_expire;
		if (m_suspend_changes_pending) apply_suspend_changes();
		for (exec_device *e = m_execute_list; e; e = e->m_nextexec)
		{
			if ((e->m_suspend == 0 || e->m_eatcycles) && target.seconds() >= e->m_localtime.seconds())
			{
				attoseconds_t delta = target.attoseconds() - e->m_localtime.attoseconds();
				if (delta < 0 && target.seconds() > e->m_localtime.seconds()) delta += ATTOSECONDS_PER_SECOND;
				if (e->m_attoseconds_per_cycle == 0)
					e->m_localtime = target;
				else if (delta >= e->m_attoseconds_per_cycle)
				{
					int ran = e->m_cycles_running = int(divu_64x32(uint64_t(delta) >> e->m_divshift, e->m_divisor));
					if (e->m_suspend == 0)
					{
						e->m_cycles_stolen = 0;
						m_executing_device = e;
						*e->m_icountptr = e->m_cycles_running;
						e->execute_run();
						ran -= *e->m_icountptr;
						ran -= e->m_cycles_stolen;
					}
					e->m_totalcycles += uint64_t(ran);
					attotime deltatime;
					if (uint32_t(ran) < e->m_cycles_per_second)
						deltatime = attotime(0, e->m_attoseconds_per_cycle * ran);
					else
					{
						uint32_t remainder;
						int32_t secs = int32_t(divu_64x32_rem(uint64_t(ran), e->m_cycles_per_second, remainder));
						deltatime = attotime(secs, attoseconds_t(uint64_t(remainder) * uint64_t(e->m_attoseconds_per_cycle)));
					}
					e->m_localtime += deltatime;
					if (e->m_localtime < target) target = std::max(e->m_localtime, m_basetime);
				}
			}
		}
		m_executing_device = nullptr;
		m_basetime = target;
	}
	execute_timers();
}

timer &scheduler::timer_list_insert(timer &t)
{
	if (!t.m_expire.is_never() && t.m_enabled)
	{
		timer *prev = nullptr;
		for (timer *cur = m_timer_list; cur; prev = cur, cur = cur->m_next)
		{
			if (cur->m_expire > t.m_expire)
			{
				t.m_prev = prev;
				t.m_next = cur;
				if (prev) prev->m_next = &t; else m_timer_list = &t;
				cur->m_prev = &t;
				return t;
			}
		}
		if (prev) prev->m_next = &t; else m_timer_list = &t;
		t.m_prev = prev;
		t.m_next = nullptr;
	}
	else
	{
		if (m_inactive_timers) m_inactive_timers->m_prev = &t;
		t.m_next = m_inactive_timers;
		t.m_prev = nullptr;
		m_inactive_timers = &t;
	}
	return t;
}

timer &scheduler::timer_list_remove(timer &t)
{
	if (t.m_prev) t.m_prev->m_next = t.m_next;
	else if (&t == m_timer_list) m_timer_list = t.m_next;
	else m_inactive_timers = t.m_next;
	if (t.m_next) t.m_next->m_prev = t.m_prev;
	return t;
}

void scheduler::execute_timers()
{
	while (m_timer_list->m_expire <= m_basetime)
	{
		timer &t = *m_timer_list;
		bool was_enabled = t.m_enabled;
		if (t.m_period.is_zero() || t.m_period.is_never()) t.m_enabled = false;
		m_callback_timer_modified = false;
		m_callback_timer = &t;
		m_callback_timer_expire_time = t.m_expire;
		if (was_enabled && t.m_callback) t.m_callback(t.m_param);
		if (!m_callback_timer_modified)
		{
			if (!t.m_temporary) t.schedule_next_period();
			else reclaim(&timer_list_remove(t));
		}
	}
	m_callback_timer = nullptr;
}

} // namespace emu
