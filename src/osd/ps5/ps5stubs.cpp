// license:BSD-3-Clause
//============================================================
//
//  ps5stubs.cpp - modules the PS5 build leaves out
//
//  The common OSD code registers every module it knows of.
//  The PS5 build does not link bgfx (and the Dear ImGui copy
//  it carries), so those modules are declared unsupported here.
//
//============================================================

#include "modules/osdmodule.h"
#include "modules/debugger/debug_module.h"
#include "modules/render/render_module.h"

namespace osd {

namespace {

MODULE_NOT_SUPPORTED(video_bgfx, OSD_RENDERER_PROVIDER, "bgfx")
MODULE_NOT_SUPPORTED(debug_imgui, OSD_DEBUG_PROVIDER, "imgui")

} // anonymous namespace

} // namespace osd

MODULE_DEFINITION(RENDERER_BGFX, osd::video_bgfx)
MODULE_DEFINITION(DEBUG_IMGUI, osd::debug_imgui)
