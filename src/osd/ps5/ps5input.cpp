// license:BSD-3-Clause
//============================================================
//
//  ps5input.cpp - PS5 controller input module
//
//  One MAME joystick device per signed-in user's DualSense,
//  in sign-in order, so player N plays with the pad of the
//  N-th user.  Default assignments follow MAME's gamepad
//  conventions, plus:
//
//    OPTIONS          start
//    touch pad click  coin (select)
//    L3 + R3          show/hide the MAME menu
//    OPTIONS + touch  pause menu: another game, picture, leave
//    L2 + R2          in a menu: on-screen keyboard (ps5text.cpp)
//
//============================================================

#include "input_module.h"

#include "modules/osdmodule.h"

#if defined(OSD_PS5)

#include "assignmenthelper.h"
#include "input_common.h"

#include "osdps5.h"
#include "ps5sys.h"

#include "emu.h"
#include "inpttype.h"

#include <algorithm>
#include <cstring>
#include <iterator>


namespace {

// the first player's pad, for the on-screen keyboard (ps5text.cpp)
int s_primary_pad = -1;
int s_primary_user = -1;

} // anonymous namespace


int ps5_primary_pad_handle() { return s_primary_pad; }
int ps5_primary_user() { return s_primary_user; }


// the frontend and MAME take turns with the pads, and MAME starts anew for
// every system it runs, but the libraries are initialised once per process
void ps5_prepare_pads()
{
	static bool ready = false;
	if (ready)
		return;
	ready = true;

	int result = sceUserServiceInitialize(nullptr);
	if (result && (unsigned(result) != SCE_USER_SERVICE_ERROR_ALREADY_INITIALIZED))
		ps5_log("PS5 input: sceUserServiceInitialize returned 0x%08x\n", unsigned(result));
	result = scePadInit();
	if (result)
		ps5_log("PS5 input: scePadInit returned 0x%08x\n", unsigned(result));
}


namespace osd {

namespace {

// item IDs the device gives its buttons, in order; the menu and quit
// combinations in customize_input_type_list rely on them
constexpr input_item_id L3_ITEM = ITEM_ID_BUTTON7;
constexpr input_item_id R3_ITEM = ITEM_ID_BUTTON8;


class ps5_pad_device : public device_info, protected joystick_assignment_helper
{
public:
	ps5_pad_device(std::string &&name, std::string &&id, input_module &module, int handle) :
		device_info(std::move(name), std::move(id), module),
		m_handle(handle)
	{
		std::fill(std::begin(m_switches), std::end(m_switches), 0);
		std::fill(std::begin(m_axes), std::end(m_axes), 0);
	}

	virtual ~ps5_pad_device()
	{
		if (m_handle == s_primary_pad)
			s_primary_pad = s_primary_user = -1;
		if (m_handle >= 0)
			scePadClose(m_handle);
	}

	virtual void poll(bool relative_reset) override;
	virtual void reset() override;
	virtual void configure(input_device &device) override;

private:
	enum
	{
		SWITCH_CROSS,       // numbered buttons, in order
		SWITCH_CIRCLE,
		SWITCH_SQUARE,
		SWITCH_TRIANGLE,
		SWITCH_L1,
		SWITCH_R1,
		SWITCH_L3,
		SWITCH_R3,

		SWITCH_OPTIONS,
		SWITCH_TOUCHPAD,

		SWITCH_DPAD_UP,
		SWITCH_DPAD_DOWN,
		SWITCH_DPAD_LEFT,
		SWITCH_DPAD_RIGHT,

		SWITCH_TOTAL
	};

	enum
	{
		AXIS_L2,            // half axes for the triggers
		AXIS_R2,

		AXIS_LX,
		AXIS_LY,
		AXIS_RX,
		AXIS_RY,

		AXIS_TOTAL
	};

	static inline constexpr std::uint32_t SWITCH_BITS[] =
	{
		SCE_PAD_BUTTON_CROSS,
		SCE_PAD_BUTTON_CIRCLE,
		SCE_PAD_BUTTON_SQUARE,
		SCE_PAD_BUTTON_TRIANGLE,
		SCE_PAD_BUTTON_L1,
		SCE_PAD_BUTTON_R1,
		SCE_PAD_BUTTON_L3,
		SCE_PAD_BUTTON_R3,
		SCE_PAD_BUTTON_OPTIONS,
		SCE_PAD_BUTTON_TOUCH_PAD,
		SCE_PAD_BUTTON_UP,
		SCE_PAD_BUTTON_DOWN,
		SCE_PAD_BUTTON_LEFT,
		SCE_PAD_BUTTON_RIGHT
	};

	static inline char const *const BUTTON_NAMES[] =
	{
		"Cross", "Circle", "Square", "Triangle", "L1", "R1", "L3", "R3"
	};

	static inline char const *const HAT_NAMES[] =
	{
		"D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right"
	};

	int m_handle;
	u8 m_switches[SWITCH_TOTAL];
	s32 m_axes[AXIS_TOTAL];
};


void ps5_pad_device::poll(bool relative_reset)
{
	ScePadData data;
	std::memset(&data, 0, sizeof(data));
	// the on-screen keyboard and the pause menu read the first player's pad themselves
	if (scePadReadState(m_handle, &data) || !data.connected || ((m_handle == s_primary_pad) && (ps5_keyboard_active() || ps5_pause_active())))
	{
		reset();
		return;
	}

	for (unsigned i = 0; std::size(SWITCH_BITS) > i; ++i)
		m_switches[i] = (data.buttons & SWITCH_BITS[i]) ? 0xff : 0x00;

	// both together open the pause menu (ps5main.cpp): neither a start nor a
	// coin, nor MAME's own way to leave
	if ((m_handle == s_primary_pad) && !ps5_menu_active() && m_switches[SWITCH_OPTIONS] && m_switches[SWITCH_TOUCHPAD])
		m_switches[SWITCH_OPTIONS] = m_switches[SWITCH_TOUCHPAD] = 0;

	// sticks report 0..255 with up/left at 0, which is MAME's direction
	m_axes[AXIS_LX] = normalize_absolute_axis(data.left_x, 0, 255);
	m_axes[AXIS_LY] = normalize_absolute_axis(data.left_y, 0, 255);
	m_axes[AXIS_RX] = normalize_absolute_axis(data.right_x, 0, 255);
	m_axes[AXIS_RY] = normalize_absolute_axis(data.right_y, 0, 255);

	// triggers go on the negative side of their axes
	m_axes[AXIS_L2] = -normalize_absolute_axis(data.l2, -255, 255);
	m_axes[AXIS_R2] = -normalize_absolute_axis(data.r2, -255, 255);

	// L2 + R2 over a menu opens the on-screen keyboard (ps5text.cpp), so the
	// menu must not also see them as previous/next group
	std::uint32_t const keyboard_combo = SCE_PAD_BUTTON_L2 | SCE_PAD_BUTTON_R2;
	if ((m_handle == s_primary_pad) && ps5_menu_active() && ((data.buttons & keyboard_combo) == keyboard_combo))
		m_axes[AXIS_L2] = m_axes[AXIS_R2] = 0;
}


void ps5_pad_device::reset()
{
	std::fill(std::begin(m_switches), std::end(m_switches), 0);
	std::fill(std::begin(m_axes), std::end(m_axes), 0);
}


void ps5_pad_device::configure(input_device &device)
{
	input_device::assignment_vector assignments;
	input_item_id switch_ids[SWITCH_TOTAL];
	input_item_id axis_ids[AXIS_TOTAL];
	std::fill(std::begin(switch_ids), std::end(switch_ids), ITEM_ID_INVALID);

	// sticks
	static char const *const stick_names[] = { "LSX", "LSY", "RSX", "RSY" };
	static input_item_id const stick_ids[] = { ITEM_ID_XAXIS, ITEM_ID_YAXIS, ITEM_ID_ZAXIS, ITEM_ID_RZAXIS };
	for (unsigned i = 0; 4 > i; ++i)
	{
		axis_ids[AXIS_LX + i] = device.add_item(
				stick_names[i],
				std::string_view(),
				stick_ids[i],
				generic_axis_get_state<s32>,
				&m_axes[AXIS_LX + i]);
	}

	// D-pad
	for (unsigned i = 0; 4 > i; ++i)
	{
		switch_ids[SWITCH_DPAD_UP + i] = device.add_item(
				HAT_NAMES[i],
				std::string_view(),
				input_item_id(ITEM_ID_HAT1UP + i),
				generic_button_get_state<u8>,
				&m_switches[SWITCH_DPAD_UP + i]);
	}

	// numbered buttons
	unsigned numbered_buttons[SWITCH_R3 - SWITCH_CROSS + 1];
	unsigned button_count = 0;
	for (unsigned i = SWITCH_CROSS; SWITCH_R3 >= i; ++i)
	{
		switch_ids[i] = device.add_item(
				BUTTON_NAMES[i],
				std::string_view(),
				input_item_id(ITEM_ID_BUTTON1 + i),
				generic_button_get_state<u8>,
				&m_switches[i]);
		numbered_buttons[button_count] = i;
		assignments.emplace_back(
				ioport_type(IPT_BUTTON1 + button_count++),
				SEQ_TYPE_STANDARD,
				input_seq(make_code(ITEM_CLASS_SWITCH, ITEM_MODIFIER_NONE, switch_ids[i])));
	}

	// start and select
	switch_ids[SWITCH_OPTIONS] = device.add_item(
			"Options",
			std::string_view(),
			ITEM_ID_START,
			generic_button_get_state<u8>,
			&m_switches[SWITCH_OPTIONS]);
	add_button_assignment(assignments, IPT_START, { switch_ids[SWITCH_OPTIONS] });
	switch_ids[SWITCH_TOUCHPAD] = device.add_item(
			"Touch Pad",
			std::string_view(),
			ITEM_ID_SELECT,
			generic_button_get_state<u8>,
			&m_switches[SWITCH_TOUCHPAD]);
	add_button_assignment(assignments, IPT_SELECT, { switch_ids[SWITCH_TOUCHPAD] });

	// analog triggers
	axis_ids[AXIS_L2] = device.add_item("L2", std::string_view(), ITEM_ID_SLIDER1, generic_axis_get_state<s32>, &m_axes[AXIS_L2]);
	axis_ids[AXIS_R2] = device.add_item("R2", std::string_view(), ITEM_ID_SLIDER2, generic_axis_get_state<s32>, &m_axes[AXIS_R2]);

	// primary movement on the left stick and D-pad
	input_item_id directional_axes[2][2];
	choose_primary_stick(
			directional_axes,
			axis_ids[AXIS_LX],
			axis_ids[AXIS_LY],
			axis_ids[AXIS_RX],
			axis_ids[AXIS_RY]);
	add_directional_assignments(
			assignments,
			directional_axes[0][0],
			directional_axes[0][1],
			switch_ids[SWITCH_DPAD_LEFT],
			switch_ids[SWITCH_DPAD_RIGHT],
			switch_ids[SWITCH_DPAD_UP],
			switch_ids[SWITCH_DPAD_DOWN]);

	// secondary stick for joystick Z, or the triggers combined
	bool const stick_z = add_assignment(
			assignments,
			IPT_AD_STICK_Z,
			SEQ_TYPE_STANDARD,
			ITEM_CLASS_ABSOLUTE,
			ITEM_MODIFIER_NONE,
			{ directional_axes[1][1], directional_axes[1][0] });
	if (!stick_z)
	{
		assignments.emplace_back(
				IPT_AD_STICK_Z,
				SEQ_TYPE_STANDARD,
				input_seq(
						make_code(ITEM_CLASS_ABSOLUTE, ITEM_MODIFIER_NONE, axis_ids[AXIS_L2]),
						make_code(ITEM_CLASS_ABSOLUTE, ITEM_MODIFIER_REVERSE, axis_ids[AXIS_R2])));
	}

	// pedals on the triggers
	assignments.emplace_back(IPT_PEDAL, SEQ_TYPE_STANDARD, input_seq(make_code(ITEM_CLASS_ABSOLUTE, ITEM_MODIFIER_NEG, axis_ids[AXIS_R2])));
	assignments.emplace_back(IPT_PEDAL2, SEQ_TYPE_STANDARD, input_seq(make_code(ITEM_CLASS_ABSOLUTE, ITEM_MODIFIER_NEG, axis_ids[AXIS_L2])));

	// twin stick games: both sticks, or D-pad and the face buttons
	add_twin_stick_assignments(
			assignments,
			axis_ids[AXIS_LX],
			axis_ids[AXIS_LY],
			axis_ids[AXIS_RX],
			axis_ids[AXIS_RY],
			switch_ids[SWITCH_DPAD_LEFT],
			switch_ids[SWITCH_DPAD_RIGHT],
			switch_ids[SWITCH_DPAD_UP],
			switch_ids[SWITCH_DPAD_DOWN],
			switch_ids[SWITCH_SQUARE],
			switch_ids[SWITCH_CIRCLE],
			switch_ids[SWITCH_TRIANGLE],
			switch_ids[SWITCH_CROSS]);

	// UI: cross selects, circle goes back, square clears, triangle is help
	add_button_assignment(assignments, IPT_UI_SELECT, { switch_ids[SWITCH_CROSS] });
	add_button_assignment(assignments, IPT_UI_BACK, { switch_ids[SWITCH_CIRCLE] });
	add_button_assignment(assignments, IPT_UI_CLEAR, { switch_ids[SWITCH_SQUARE] });
	add_button_assignment(assignments, IPT_UI_HELP, { switch_ids[SWITCH_TRIANGLE] });

	// UI groups on the triggers, paging on the right stick
	consume_trigger_pair(assignments, IPT_UI_PREV_GROUP, IPT_UI_NEXT_GROUP, axis_ids[AXIS_L2], axis_ids[AXIS_R2]);
	consume_axis_pair(assignments, IPT_UI_PAGE_UP, IPT_UI_PAGE_DOWN, directional_axes[1][1]);

	// focus on the shoulder buttons, zoom on the right stick
	add_button_pair_assignment(assignments, IPT_UI_FOCUS_PREV, IPT_UI_FOCUS_NEXT, switch_ids[SWITCH_L1], switch_ids[SWITCH_R1]);
	if (add_axis_pair_assignment(assignments, IPT_UI_ZOOM_OUT, IPT_UI_ZOOM_IN, directional_axes[1][0]))
		add_button_assignment(assignments, IPT_UI_ZOOM_DEFAULT, { switch_ids[SWITCH_R3] });

	device.set_default_assignments(std::move(assignments));
}


//============================================================
//  ps5_joystick_module
//============================================================

class ps5_joystick_module : public input_module_impl<ps5_pad_device, ps5_osd_interface>
{
public:
	ps5_joystick_module() :
		input_module_impl<ps5_pad_device, ps5_osd_interface>(OSD_JOYSTICKINPUT_PROVIDER, "ps5")
	{
	}

	virtual int init(osd_interface &osd, const osd_options &options) override
	{
		int result = input_module_impl<ps5_pad_device, ps5_osd_interface>::init(osd, options);
		if (result)
			return result;

		ps5_prepare_pads();
		return 0;
	}

	virtual void input_init(running_machine &machine) override
	{
		input_module_impl<ps5_pad_device, ps5_osd_interface>::input_init(machine);

		int users[SCE_USER_SERVICE_MAX_LOGIN_USERS];
		std::fill(std::begin(users), std::end(users), SCE_USER_SERVICE_USER_ID_INVALID);
		if (sceUserServiceGetLoginUserIdList(users))
		{
			osd_printf_error("PS5 input: unable to list signed-in users\n");
			return;
		}

		for (int i = 0; SCE_USER_SERVICE_MAX_LOGIN_USERS > i; ++i)
		{
			if (users[i] == SCE_USER_SERVICE_USER_ID_INVALID)
				continue;

			int const handle = scePadOpen(users[i], SCE_PAD_PORT_TYPE_STANDARD, 0, nullptr);
			if (handle < 0)
			{
				osd_printf_verbose("PS5 input: scePadOpen for user 0x%08x failed (0x%08x)\n", users[i], unsigned(handle));
				continue;
			}

			char username[32];
			std::memset(username, 0, sizeof(username));
			sceUserServiceGetUserName(users[i], username, sizeof(username) - 1);
			std::string name = util::string_format("DualSense %d (%s)", i + 1, username);
			std::string id = util::string_format("ps5pad%08x", users[i]);
			create_device<ps5_pad_device>(DEVICE_CLASS_JOYSTICK, std::move(name), std::move(id), handle);
			if (s_primary_pad < 0)
			{
				s_primary_pad = handle;
				s_primary_user = users[i];
			}
			ps5_log("PS5 input: pad for user %d opened\n", i + 1);
		}
	}
};

} // anonymous namespace

} // namespace osd


//============================================================
//  customize_input_type_list
//============================================================

void ps5_osd_interface::customize_input_type_list(std::vector<input_type_entry> &typelist)
{
	using namespace osd;

	auto const pad_code =
			[] (input_item_id item)
			{
				return input_code(DEVICE_CLASS_JOYSTICK, 0, ITEM_CLASS_SWITCH, ITEM_MODIFIER_NONE, item);
			};

	for (input_type_entry &entry : typelist)
	{
		switch (entry.type())
		{
		case IPT_UI_MENU:
			// keyboard Tab, or L3 + R3 on the first pad
			entry.defseq(SEQ_TYPE_STANDARD) |= pad_code(L3_ITEM);
			entry.defseq(SEQ_TYPE_STANDARD) += pad_code(R3_ITEM);
			break;

		case IPT_UI_CANCEL:
			// keyboard Esc, or OPTIONS + touch pad on the first pad
			entry.defseq(SEQ_TYPE_STANDARD) |= pad_code(ITEM_ID_START);
			entry.defseq(SEQ_TYPE_STANDARD) += pad_code(ITEM_ID_SELECT);
			break;

		default:
			break;
		}
	}
}

#else // defined(OSD_PS5)

namespace osd { namespace { MODULE_NOT_SUPPORTED(ps5_joystick_module, OSD_JOYSTICKINPUT_PROVIDER, "ps5") } }

#endif // defined(OSD_PS5)

MODULE_DEFINITION(JOYSTICKINPUT_PS5, osd::ps5_joystick_module)
