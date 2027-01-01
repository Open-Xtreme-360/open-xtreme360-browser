// SPDX-License-Identifier: GPL-3.0-or-later
// The pages kept on the home page, in a text file: an address and a name on each line, with a tab between them.
#pragma once

#include <mutex>
#include <string>
#include <vector>

namespace browser {

struct Favorite {
	std::string url, name;
	bool operator==(const Favorite &) const = default;
};

class Favorites {
public:
	Favorites(std::string path, bool portuguese) : path_(std::move(path)), portuguese_(portuguese) {}

	// These two touch the disk. Without a file yet, a few to begin with.
	void load();
	void save() const;

	std::vector<Favorite> all() const;
	bool has(const std::string &url) const;
	// Adds it, or takes it away if it's there.
	void toggle(Favorite favorite);

private:
	const std::string path_;
	const bool portuguese_;
	mutable std::mutex mutex_;
	std::vector<Favorite> list_;
};

} // namespace browser
