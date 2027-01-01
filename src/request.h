// SPDX-License-Identifier: GPL-3.0-or-later
// What the launcher opens the browser with: a line for each thing, as its docs/plugins.md says.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace browser {

struct Request {
	std::string back; // the launcher, to go back to
	std::string language = "en";
	uint32_t accent = 0x3DD68C;
};
Request parse_request(std::string_view data);

} // namespace browser
