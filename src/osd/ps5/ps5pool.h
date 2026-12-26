// license:BSD-3-Clause
//============================================================
//
//  ps5pool.h - a few threads that share out one job
//
//============================================================
#ifndef MAME_OSD_PS5_PS5POOL_H
#define MAME_OSD_PS5_PS5POOL_H

#pragma once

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
		std::unique_lock<std::mutex> lock(m_mutex);
		m_work = &what;
		m_next = 0;
		m_count = count;
		m_left = count;
		m_wake.notify_all();
		while (m_next < m_count)
			do_one(lock, 0);
		m_done.wait(lock, [this] () { return !m_left; });
	}

private:
	void do_one(std::unique_lock<std::mutex> &lock, unsigned worker)
	{
		unsigned const item = m_next++;
		work const &what = *m_work;
		lock.unlock();
		what(item, worker);
		lock.lock();
		if (!--m_left)
			m_done.notify_all();
	}

	void serve(unsigned worker)
	{
		std::unique_lock<std::mutex> lock(m_mutex);
		for (;;)
		{
			m_wake.wait(lock, [this] () { return m_quit || (m_next < m_count); });
			if (m_quit)
				return;
			do_one(lock, worker);
		}
	}

	std::mutex m_mutex;
	std::condition_variable m_wake;
	std::condition_variable m_done;
	work const *m_work = nullptr;
	unsigned m_next = 0;
	unsigned m_count = 0;
	unsigned m_left = 0;
	bool m_quit = false;
	std::vector<std::thread> m_threads; // last: they use all of the above
};

#endif // MAME_OSD_PS5_PS5POOL_H
