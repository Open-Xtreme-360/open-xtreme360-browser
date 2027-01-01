// SPDX-License-Identifier: GPL-3.0-or-later
// A controller's buttons, as the console numbers them.
#pragma once

#include <cstdint>

namespace browser {

enum : uint16_t {
	BUTTON_UP = 0x0001,
	BUTTON_DOWN = 0x0002,
	BUTTON_LEFT = 0x0004,
	BUTTON_RIGHT = 0x0008,
	BUTTON_START = 0x0010,
	BUTTON_BACK = 0x0020,
	BUTTON_LB = 0x0100,
	BUTTON_RB = 0x0200,
	BUTTON_A = 0x1000,
	BUTTON_B = 0x2000,
	BUTTON_X = 0x4000,
	BUTTON_Y = 0x8000,
};

// The first controller that's in use. Sticks go from -1 to 1, with down positive, and triggers from 0 to 1.
struct Pad {
	uint16_t held = 0;
	float left_x = 0, left_y = 0, right_y = 0;
	float left_trigger = 0, right_trigger = 0;
};

} // namespace browser
