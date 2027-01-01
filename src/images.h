// SPDX-License-Identifier: GPL-3.0-or-later
// Brings a page's images on a thread of its own, so that the page can be read and used meanwhile.
#pragma once

#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

#include "picture.h"
#include "web.h"

namespace browser {

// PNG, JPEG, GIF (its first frame) and BMP. Null if it's none of these, broken, or far too large. A large one is made
// smaller. ratio is how many of the page's pixels one of the image's takes.
ImagePointer decode_image(const std::string &file);

class ImageLoader {
public:
	using OpenWeb = std::function<std::unique_ptr<Web>()>;
	// on_image runs on the loader's thread, for each that could be brought; on_start at the thread's beginning.
	ImageLoader(OpenWeb open_web, std::function<void(const std::string &url, ImagePointer)> on_image, std::function<void()> on_start);
	~ImageLoader();

	// In place of any still to come.
	void load(std::vector<std::string> urls);

private:
	void run(const OpenWeb &open_web, const std::function<void()> &on_start);

	std::function<void(const std::string &, ImagePointer)> on_image_;
	std::mutex mutex_;
	std::condition_variable wake_;
	std::vector<std::string> wanted_;
	std::atomic<bool> stop_ = false; // what's being brought now
	bool ending_ = false;
	std::thread thread_;
};

} // namespace browser
