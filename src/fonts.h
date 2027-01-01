// SPDX-License-Identifier: GPL-3.0-or-later
// Measures text as it's drawn, on any one thread.
#pragma once

#include <cstdint>
#include <string_view>
#include <unordered_map>

#include "picture.h"

namespace browser {

// The next character of UTF-8 text, which it's taken off. Broken bytes give U+FFFD.
uint32_t take_character(std::string_view &text);
void append_character(std::string &text, uint32_t character);

class Fonts {
public:
	// The two .ttf files, which must stay there.
	Fonts(std::string_view regular, std::string_view bold);
	~Fonts();
	Fonts(const Fonts &) = delete;
	Fonts &operator=(const Fonts &) = delete;

	float width(std::string_view text, float size, bool bold) const;
	// For a size of 1.
	struct Shape {
		float ascent, descent, x_height;
		// What the whole of a line takes, which is how ImGui counts a font's size.
		float line() const { return ascent + descent; }
	};
	const Shape &shape() const { return shape_; }

private:
	struct Face;
	float advance(Face &face, uint32_t character) const;
	std::unique_ptr<Face> faces_[2];
	Shape shape_ = {};
};

} // namespace browser
