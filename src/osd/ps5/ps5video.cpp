// license:BSD-3-Clause
//============================================================
//
//  ps5video.cpp - PS5 VideoOut presentation
//
//  MAME's software renderer draws the UI target into a linear
//  frame in cached memory; the frame is then swizzled into the
//  display's tiled layout with streaming stores and flipped at
//  vertical blank.  Two scan-out buffers are used and at most
//  one flip is outstanding at any time.
//
//============================================================

#include "ps5video.h"
#include "osdps5.h"

#include "emu.h"
#include "render.h"
#include "rendersw.hxx"

#include "modules/monitor/monitor_module.h"
#include "modules/osdwindow.h"

#include <immintrin.h>
#include <sys/types.h>
#include <sys/event.h>

#include <algorithm>
#include <cstring>


// global video settings shared with the common window code
osd_video_config video_config;


//============================================================
//  ps5_video
//============================================================

ps5_video::ps5_video(running_machine &machine)
	: m_machine(machine)
	, m_display(nullptr)
	, m_target(nullptr)
{
}


ps5_video::~ps5_video()
{
	if (m_target)
		m_machine.render().target_free(m_target);
}


bool ps5_video::init(unsigned width, unsigned height)
{
	m_display = ps5_display::open(width, height);
	if (!m_display)
		return false;

	m_frame = std::make_unique<std::uint32_t[]>(std::size_t(m_display->width()) * m_display->height());

	// the render target MAME draws into; the first one becomes the UI target
	m_target = m_machine.render().target_alloc();
	m_target->set_bounds(m_display->width(), m_display->height(), 1.0f);
	return true;
}


void ps5_video::update(bool skip_redraw)
{
	if (skip_redraw || !m_target)
		return;

	unsigned const width = m_display->width();
	unsigned const height = m_display->height();
	m_target->set_bounds(width, height, 1.0f);

	// draw the primitives into the linear frame (A8B8G8R8 in memory order R, G, B, A)
	render_primitive_list &primitives = m_target->get_primitives();
	std::fill_n(m_frame.get(), std::size_t(width) * height, 0U);
	primitives.acquire_lock();
	software_renderer<std::uint32_t, 0,0,0, 0,8,16>::draw_primitives(primitives, m_frame.get(), width, height, width);
	primitives.release_lock();

	m_display->present(m_frame.get());
}


//============================================================
//  monitor module - the single display
//============================================================

namespace osd {

namespace {

class ps5_monitor_info : public osd_monitor_info
{
public:
	ps5_monitor_info(monitor_module &module, int width, int height) :
		osd_monitor_info(module, 0, "PS5 display", 16.0f / 9.0f)
	{
		m_pos_size = osd_rect(0, 0, width, height);
		m_usuable_pos_size = m_pos_size;
		m_is_primary = true;
	}

	virtual void refresh() override { }
};


class ps5_monitor_module : public monitor_module
{
public:
	ps5_monitor_module() : monitor_module(OSD_MONITOR_PROVIDER, "ps5")
	{
	}

	virtual int init(osd_interface &osd, const osd_options &options) override
	{
		auto const &ps5opts = dynamic_cast<ps5_options const &>(options);
		m_monitor = std::make_shared<ps5_monitor_info>(*this, ps5opts.video_width(), ps5opts.video_height());
		list().push_back(m_monitor);
		return 0;
	}

	virtual void exit() override
	{
		list().clear();
		m_monitor.reset();
	}

	virtual std::shared_ptr<osd_monitor_info> monitor_from_handle(std::uint64_t handle) override { return m_monitor; }
	virtual std::shared_ptr<osd_monitor_info> monitor_from_rect(const osd_rect &rect) override { return m_monitor; }
	virtual std::shared_ptr<osd_monitor_info> monitor_from_window(const osd_window &window) override { return m_monitor; }
	virtual std::shared_ptr<osd_monitor_info> pick_monitor(osd_options &options, int index) override { return m_monitor; }

private:
	std::shared_ptr<osd_monitor_info> m_monitor;
};

} // anonymous namespace

} // namespace osd

MODULE_DEFINITION(MONITOR_PS5, osd::ps5_monitor_module)
