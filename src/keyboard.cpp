// SPDX-License-Identifier: GPL-3.0-or-later
#include "keyboard.h"

#include "buttons.h"
#include "fonts.h"

namespace browser {
namespace {

constexpr size_t TEXT_MAX = 2000;
constexpr const char *LETTERS[] = { "1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm._@" };
constexpr const char *SYMBOLS[] = { "/:?&=%#+~;", "!,'\"()[]*$", "áàâãéêíóôõ", "úçñü<>{}\\|" };

} // namespace

void Keyboard::open(std::string text)
{
	*this = {};
	text_ = std::move(text);
}

std::string Keyboard::key(int row, int column) const
{
	std::string_view rest = (symbols_ ? SYMBOLS : LETTERS)[row];
	uint32_t character = 0;
	for (int i = 0; i <= column; i++)
		character = take_character(rest);
	if (shift_ && ((character >= 'a' && character <= 'z') || character >= 0xE0))
		character -= 32;
	std::string made;
	append_character(made, character);
	return made;
}

void Keyboard::erase()
{
	while (!text_.empty() && (static_cast<uint8_t>(text_.back()) & 0xC0) == 0x80)
		text_.pop_back();
	if (!text_.empty())
		text_.pop_back();
}

bool Keyboard::press(uint16_t buttons)
{
	if (buttons & BUTTON_UP)
		row_ = (row_ + ROWS - 1) % ROWS;
	if (buttons & BUTTON_DOWN)
		row_ = (row_ + 1) % ROWS;
	const int step = row_ == ROWS - 1 ? 2 : 1;
	if (buttons & BUTTON_LEFT)
		column_ = (column_ + COLUMNS - step) % COLUMNS;
	if (buttons & BUTTON_RIGHT)
		column_ = (column_ + step) % COLUMNS;
	const Last last = static_cast<Last>(column_ / 2);
	const bool on_last = (buttons & BUTTON_A) && row_ == ROWS - 1;
	if ((buttons & BUTTON_A) && !on_last && text_.size() < TEXT_MAX) {
		text_ += key(row_, column_);
		shift_ = false;
	}
	if ((buttons & BUTTON_LB) || (on_last && last == Last::Shift))
		shift_ = !shift_;
	if ((buttons & BUTTON_RB) || (on_last && last == Last::Layer))
		symbols_ = !symbols_;
	if (((buttons & BUTTON_Y) || (on_last && last == Last::Space)) && text_.size() < TEXT_MAX)
		text_ += ' ';
	if ((buttons & BUTTON_X) || (on_last && last == Last::Erase))
		erase();
	return (buttons & BUTTON_START) || (on_last && last == Last::Done);
}

} // namespace browser
