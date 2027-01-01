// SPDX-License-Identifier: GPL-3.0-or-later
#include "images.h"

#include <algorithm>

#include "stb_image.h"

namespace browser {
namespace {

constexpr size_t FILE_MAX = 6 << 20;
// All the images of one page, as they're kept.
constexpr size_t PIXELS_MAX = 14 << 20;
constexpr int SIDE_MAX = 1024, DECODED_MAX = 12 << 20;

} // namespace

ImagePointer decode_image(const std::string &file)
{
	const auto *const bytes = reinterpret_cast<const stbi_uc *>(file.data());
	const int size = static_cast<int>(file.size());
	int width = 0, height = 0, channels = 0;
	if (!stbi_info_from_memory(bytes, size, &width, &height, &channels) || width <= 0 || height <= 0 || width > DECODED_MAX / height)
		return nullptr;
	const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(stbi_load_from_memory(bytes, size, &width, &height, &channels, 4), stbi_image_free);
	if (!pixels)
		return nullptr;
	const int step = (std::max(width, height) + SIDE_MAX - 1) / SIDE_MAX;
	const auto image = std::make_shared<Image>();
	image->columns = std::max(1, width / step);
	image->rows = std::max(1, height / step);
	image->width = static_cast<float>(width);
	image->height = static_cast<float>(height);
	image->pixels.reserve(static_cast<size_t>(image->columns) * static_cast<size_t>(image->rows));
	for (int y = 0; y < image->rows; y++) {
		for (int x = 0; x < image->columns; x++) {
			// The average of the block this one stands for.
			uint32_t sum[4] = {}, count = 0;
			for (int j = y * step; j < std::min((y + 1) * step, height); j++) {
				for (int i = x * step; i < std::min((x + 1) * step, width); i++, count++) {
					const stbi_uc *const pixel = pixels.get() + (static_cast<size_t>(j) * static_cast<size_t>(width) + static_cast<size_t>(i)) * 4;
					for (int c = 0; c < 4; c++)
						sum[c] += pixel[c];
				}
			}
			image->pixels.push_back(sum[3] / count << 24 | sum[0] / count << 16 | sum[1] / count << 8 | sum[2] / count);
		}
	}
	return image;
}

ImageLoader::ImageLoader(OpenWeb open_web, std::function<void(const std::string &, ImagePointer)> on_image, std::function<void()> on_start)
	: on_image_(std::move(on_image)), thread_([this, open = std::move(open_web), start = std::move(on_start)] { run(open, start); })
{
}

ImageLoader::~ImageLoader()
{
	{
		const std::lock_guard lock(mutex_);
		ending_ = true;
		stop_ = true;
	}
	wake_.notify_one();
	thread_.join();
}

void ImageLoader::load(std::vector<std::string> urls)
{
	{
		const std::lock_guard lock(mutex_);
		wanted_ = std::move(urls);
		stop_ = true;
	}
	wake_.notify_one();
}

void ImageLoader::run(const OpenWeb &open_web, const std::function<void()> &on_start)
{
	if (on_start)
		on_start();
	const std::unique_ptr<Web> web = open_web();
	std::unique_lock lock(mutex_);
	while (true) {
		wake_.wait(lock, [this] { return ending_ || !wanted_.empty(); });
		if (ending_)
			return;
		std::vector<Ask> asks;
		for (std::string &url : wanted_)
			asks.push_back({ std::move(url), FILE_MAX });
		wanted_.clear();
		stop_ = false;
		lock.unlock();
		size_t pixels = 0;
		web->fetch(asks, [&](size_t i, const Answer &answer) {
			const ImagePointer image = answer.status == 200 && !stop_ ? decode_image(answer.body) : nullptr;
			if (!image || pixels + image->pixels.size() > PIXELS_MAX)
				return;
			pixels += image->pixels.size();
			on_image_(asks[i].url, image);
		}, stop_);
		lock.lock();
	}
}

} // namespace browser
