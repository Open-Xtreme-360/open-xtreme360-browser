// SPDX-License-Identifier: GPL-3.0-or-later
// A page as it's drawn. The page's thread makes it, and the screen's repeats it every frame, wherever it's scrolled to.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace browser {

struct Rect {
	float x = 0, y = 0, width = 0, height = 0;
	float right() const { return x + width; }
	float bottom() const { return y + height; }
};
Rect overlap(const Rect &a, const Rect &b); // empty if they don't touch

// Never changes once made. The width and height are those it has on the page, which for a large one are more than its
// pixels'.
struct Image {
	int columns = 0, rows = 0;
	float width = 0, height = 0;
	std::vector<uint32_t> pixels; // 0xAARRGGBB
};
using ImagePointer = std::shared_ptr<const Image>;

// Colors are 0xAARRGGBB, and places are in the page's own pixels.
struct Paint {
	enum class Kind : uint8_t { Fill, Text, Image };
	Kind kind = Kind::Fill;
	bool bold = false;
	Rect box, clip;
	uint32_t colors[4] = {}; // of a fill's corners: top left, top right, bottom right, bottom left; the first is a text's
	float radius = 0;
	float size = 0;                  // a text's
	uint32_t start = 0, length = 0; // in Picture::text
	ImagePointer image;
};

struct Picture {
	float top = 0, bottom = 0; // the part of the page it has
	uint32_t ground = 0xFFFFFFFF;
	std::vector<Paint> paints;
	std::string text;
};
using PicturePointer = std::shared_ptr<const Picture>;

} // namespace browser
