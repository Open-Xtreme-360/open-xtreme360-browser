// SPDX-License-Identifier: GPL-3.0-or-later
#include "request.h"

#include <charconv>

namespace browser {

Request parse_request(std::string_view data)
{
	Request request;
	data = data.substr(0, data.find('\0'));
	while (!data.empty()) {
		const size_t end = data.find('\n');
		const std::string_view line = data.substr(0, end);
		data = end == std::string_view::npos ? std::string_view() : data.substr(end + 1);
		const size_t equals = line.find('=');
		if (equals == std::string_view::npos)
			continue;
		const std::string_view name = line.substr(0, equals), value = line.substr(equals + 1);
		if (name == "back")
			request.back = value;
		else if (name == "language")
			request.language = value;
		else if (name == "accent" && value.size() == 6)
			(void)std::from_chars(value.data(), value.data() + value.size(), request.accent, 16);
	}
	return request;
}

} // namespace browser
