// SPDX-License-Identifier: GPL-3.0-or-later
#include "fonts.h"

#include "imstb_truetype.h"

namespace browser {

Rect overlap(const Rect &a, const Rect &b)
{
	const float x = std::max(a.x, b.x), y = std::max(a.y, b.y);
	return { x, y, std::max(0.0f, std::min(a.right(), b.right()) - x), std::max(0.0f, std::min(a.bottom(), b.bottom()) - y) };
}

uint32_t take_character(std::string_view &text)
{
	constexpr uint32_t BROKEN = 0xFFFD;
	const auto first = static_cast<uint8_t>(text.front());
	text.remove_prefix(1);
	if (first < 0x80)
		return first;
	const int more = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0;
	if (!more)
		return BROKEN;
	uint32_t character = first & (0x3Fu >> more);
	for (int i = 0; i < more; i++) {
		if (text.empty() || (static_cast<uint8_t>(text.front()) & 0xC0) != 0x80)
			return BROKEN;
		character = character << 6 | (static_cast<uint8_t>(text.front()) & 0x3F);
		text.remove_prefix(1);
	}
	return character;
}

void append_character(std::string &text, uint32_t character)
{
	const auto put = [&](uint32_t byte) { text += static_cast<char>(byte); };
	if (character < 0x80) {
		put(character);
	} else if (character < 0x800) {
		put(0xC0 | character >> 6);
		put(0x80 | (character & 0x3F));
	} else {
		if (character < 0x10000) {
			put(0xE0 | character >> 12);
		} else {
			put(0xF0 | character >> 18);
			put(0x80 | (character >> 12 & 0x3F));
		}
		put(0x80 | (character >> 6 & 0x3F));
		put(0x80 | (character & 0x3F));
	}
}

struct Fonts::Face {
	stbtt_fontinfo info = {};
	float scale = 0;
	mutable std::unordered_map<uint32_t, float> advances;
};

Fonts::Fonts(std::string_view regular, std::string_view bold)
{
	const std::string_view files[] = { regular, bold };
	for (size_t i = 0; i < 2; i++) {
		faces_[i] = std::make_unique<Face>();
		const auto *const bytes = reinterpret_cast<const unsigned char *>(files[i].data());
		if (stbtt_InitFont(&faces_[i]->info, bytes, stbtt_GetFontOffsetForIndex(bytes, 0)))
			faces_[i]->scale = stbtt_ScaleForMappingEmToPixels(&faces_[i]->info, 1);
	}
	const Face &face = *faces_[0];
	int ascent = 0, descent = 0, gap = 0, left = 0, low = 0, right = 0, high = 0;
	stbtt_GetFontVMetrics(&face.info, &ascent, &descent, &gap);
	stbtt_GetCodepointBox(&face.info, 'x', &left, &low, &right, &high);
	shape_ = { static_cast<float>(ascent) * face.scale, static_cast<float>(-descent) * face.scale, static_cast<float>(high) * face.scale };
}

Fonts::~Fonts() = default;

float Fonts::advance(Face &face, uint32_t character) const
{
	const auto [at, fresh] = face.advances.try_emplace(character, 0.0f);
	if (fresh) {
		int advance = 0, bearing = 0;
		stbtt_GetCodepointHMetrics(&face.info, static_cast<int>(character), &advance, &bearing);
		at->second = static_cast<float>(advance) * face.scale;
	}
	return at->second;
}

float Fonts::width(std::string_view text, float size, bool bold) const
{
	float width = 0;
	while (!text.empty())
		width += advance(*faces_[bold], take_character(text));
	return width * size;
}

} // namespace browser
