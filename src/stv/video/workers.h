// A small fixed pool of threads for the renderer: run(n, job) calls job(0) .. job(n-1), spread over the threads, and
// returns when all are done. Each job index always means the same slice of work, so results never depend on timing.
// Ours.
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace stv {

class workers
{
public:
	explicit workers(int threads)
	{
		for (int i = 1; i < threads; i++) m_threads.emplace_back([this] { loop(); });
	}
	~workers()
	{
		{ std::lock_guard<std::mutex> l(m_lock); m_quit = true; m_generation++; m_published.store(m_generation); }
		m_wake.notify_all();
		for (auto &t : m_threads) t.join();
	}
	int threads() const { return int(m_threads.size()) + 1; }

	void run(int jobs, const std::function<void(int)> &job)
	{
		if (jobs <= 0) return;
		if (m_threads.empty() || jobs == 1) { for (int i = 0; i < jobs; i++) job(i); return; }
		uint32_t gen;
		{
			std::lock_guard<std::mutex> l(m_lock);
			gen = uint32_t(++m_generation);
			m_job = &job;
			m_jobs = jobs;
			m_done = 0;
			m_ticket.store(uint64_t(gen) << 32);
			m_published.store(m_generation);
		}
		m_wake.notify_all();
		work(gen, jobs, &job);
		std::unique_lock<std::mutex> l(m_lock);
		m_finished.wait(l, [&] { return m_done == jobs; });
		m_job = nullptr;
	}

private:
	// a ticket is the run's generation and a job index, so a thread late from an earlier run takes nothing
	void work(uint32_t gen, int jobs, const std::function<void(int)> *job)
	{
		for (;;)
		{
			// take the next index only if the ticket still belongs to this run
			uint64_t t = m_ticket.load();
			do
			{
				if (uint32_t(t >> 32) != gen || int(uint32_t(t)) >= jobs) return;
			} while (!m_ticket.compare_exchange_weak(t, t + 1));
			const int i = int(uint32_t(t));
			(*job)(i);
			std::lock_guard<std::mutex> l(m_lock);
			if (++m_done == jobs) m_finished.notify_all();
		}
	}
	void loop()
	{
		uint64_t seen = 0;
		for (;;)
		{
			uint32_t gen;
			int jobs;
			const std::function<void(int)> *job;
			// spin a little first: a frame's jobs come in quick bursts, and waking a sleeping thread is slow
			for (int i = 0; i < 2000 && m_published.load(std::memory_order_relaxed) == seen; i++) std::this_thread::yield();
			{
				std::unique_lock<std::mutex> l(m_lock);
				m_wake.wait(l, [&] { return m_generation != seen; });
				seen = m_generation;
				if (m_quit) return;
				if (!m_job) continue;
				gen = uint32_t(m_generation);
				jobs = m_jobs;
				job = m_job;
			}
			work(gen, jobs, job);
		}
	}

	std::vector<std::thread> m_threads;
	std::mutex m_lock;
	std::condition_variable m_wake, m_finished;
	const std::function<void(int)> *m_job = nullptr;
	int m_jobs = 0, m_done = 0;
	std::atomic<uint64_t> m_ticket{ 0 };
	uint64_t m_generation = 0;
	std::atomic<uint64_t> m_published{ 0 };   // m_generation, readable without the lock
	bool m_quit = false;
};

} // namespace stv
