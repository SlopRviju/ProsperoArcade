// license:BSD-3-Clause
//============================================================
//
//  ps5pool.h - a few threads that share out one job
//
//============================================================
#ifndef MAME_OSD_PS5_PS5POOL_H
#define MAME_OSD_PS5_PS5POOL_H

#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <system_error>
#include <thread>
#include <vector>


class ps5_pool
{
public:
	// gets the number of the item, and that of who is doing it
	using work = std::function<void (unsigned item, unsigned worker)>;

	// [workers] includes the thread that calls run()
	explicit ps5_pool(unsigned workers)
	{
		try
		{
			while (m_threads.size() + 1 < workers)
				m_threads.emplace_back([this, number = unsigned(m_threads.size()) + 1] () { serve(number); });
		}
		catch (std::system_error const &)
		{
			// those there are will do
		}
	}

	~ps5_pool()
	{
		{
			std::lock_guard<std::mutex> const lock(m_mutex);
			m_quit = true;
		}
		m_wake.notify_all();
		for (std::thread &thread : m_threads)
			thread.join();
	}

	unsigned workers() const { return unsigned(m_threads.size()) + 1; }

	// does items 0 to [count] - 1 and returns once all of them are done; a
	// thread that wakes up late finds nothing left and holds nobody up
	void run(unsigned count, work const &what)
	{
		{
			std::lock_guard<std::mutex> const lock(m_mutex);
			m_work = &what;
			m_count = count;
			m_next.store(0, std::memory_order_relaxed);
			m_turn++;
			m_open = true;
		}
		m_wake.notify_all();
		do_some(what, count, 0);
		std::unique_lock<std::mutex> lock(m_mutex);
		m_open = false;                 // nobody else joins in
		m_done.wait(lock, [this] () { return !m_busy; });
	}

private:
	// the lock is only for coming and going, not for every item: when many
	// are short, waiting for it takes longer than they do
	void do_some(work const &what, unsigned count, unsigned worker)
	{
		for (unsigned item; (item = m_next.fetch_add(1, std::memory_order_relaxed)) < count; )
			what(item, worker);
	}

	void serve(unsigned worker)
	{
		std::unique_lock<std::mutex> lock(m_mutex);
		for (unsigned turn = 0; ; )
		{
			m_wake.wait(lock, [this, &turn] () { return m_quit || (m_open && (m_turn != turn)); });
			if (m_quit)
				return;
			turn = m_turn;
			work const &what = *m_work;
			unsigned const count = m_count;
			m_busy++;
			lock.unlock();
			do_some(what, count, worker);
			lock.lock();
			if (!--m_busy)
				m_done.notify_all();
		}
	}

	std::mutex m_mutex;
	std::condition_variable m_wake;
	std::condition_variable m_done;
	work const *m_work = nullptr;
	std::atomic<unsigned> m_next{ 0 };
	unsigned m_count = 0;
	unsigned m_turn = 0;                // which run this is
	unsigned m_busy = 0;                // threads at work on it, without the one that asked
	bool m_open = false;
	bool m_quit = false;
	std::vector<std::thread> m_threads; // last: they use all of the above
};

#endif // MAME_OSD_PS5_PS5POOL_H
