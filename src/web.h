// SPDX-License-Identifier: GPL-3.0-or-later
// What the browser asks of the network.
#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace browser {

struct Ask {
	std::string url;
	size_t bytes_max = 0; // past this it fails
	bool post = false;
	std::string body = {}; // of a form that's posted
};

struct Answer {
	int status = 0;    // 0 if none came, and error says why
	std::string url;   // where it was in the end
	std::string type;  // as in "text/html; charset=utf-8"
	std::string body;
	std::string error;
	bool clock = false; // it failed because the console's date is wrong
};

class Web {
public:
	virtual ~Web() = default;
	// Asks for all of them together. Each answer is given on this thread as it comes; setting stop from another ends it.
	virtual void fetch(const std::vector<Ask> &asks, const std::function<void(size_t, Answer)> &on_answer, const std::atomic<bool> &stop) = 0;
};

// Over HTTP and HTTPS, for one thread. All of them share the cookies, which are forgotten when the program ends.
std::unique_ptr<Web> open_web(std::string_view authorities);

} // namespace browser
