// SPDX-License-Identifier: GPL-3.0-or-later
#include "favorites.h"

#include <algorithm>
#include <cstdio>
#include <memory>

namespace browser {
namespace {

constexpr size_t COUNT_MAX = 60, FILE_MAX = 256 * 1024;

} // namespace

void Favorites::load()
{
	std::vector<Favorite> list = {
		{ portuguese_ ? "https://pt.m.wikipedia.org/" : "https://en.m.wikipedia.org/", "Wikipedia" },
		{ "https://news.ycombinator.com/", "Hacker News" },
		{ "https://lite.cnn.com/", "CNN Lite" },
	};
	if (const std::unique_ptr<FILE, int (*)(FILE *)> file{ fopen(path_.c_str(), "rb"), fclose }) {
		std::string text(FILE_MAX, '\0');
		text.resize(fread(text.data(), 1, text.size(), file.get()));
		list.clear();
		for (size_t at = 0; at < text.size() && list.size() < COUNT_MAX;) {
			const size_t end = std::min(text.find('\n', at), text.size()), tab = text.find('\t', at);
			if (tab < end)
				list.push_back({ text.substr(at, tab - at), text.substr(tab + 1, end - tab - 1) });
			at = end + 1;
		}
	}
	const std::lock_guard lock(mutex_);
	list_ = std::move(list);
}

void Favorites::save() const
{
	std::string text;
	for (const Favorite &favorite : all())
		text += favorite.url + "\t" + favorite.name + "\n";
	// The old one stays until the new one is whole.
	const std::string part = path_ + ".part";
	FILE *const file = fopen(part.c_str(), "wb");
	if (!file)
		return;
	const bool written = fwrite(text.data(), 1, text.size(), file) == text.size();
	if (fclose(file) || !written) {
		(void)remove(part.c_str());
		return;
	}
	(void)remove(path_.c_str());
	(void)rename(part.c_str(), path_.c_str());
}

std::vector<Favorite> Favorites::all() const
{
	const std::lock_guard lock(mutex_);
	return list_;
}

bool Favorites::has(const std::string &url) const
{
	const std::lock_guard lock(mutex_);
	return std::any_of(list_.begin(), list_.end(), [&](const Favorite &one) { return one.url == url; });
}

void Favorites::toggle(Favorite favorite)
{
	std::replace_if(favorite.name.begin(), favorite.name.end(), [](char c) { return c == '\n' || c == '\t' || c == '\r'; }, ' ');
	const std::lock_guard lock(mutex_);
	if (!std::erase_if(list_, [&](const Favorite &one) { return one.url == favorite.url; }) && list_.size() < COUNT_MAX)
		list_.push_back(std::move(favorite));
}

} // namespace browser
