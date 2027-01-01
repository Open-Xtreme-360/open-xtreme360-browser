// SPDX-License-Identifier: GPL-3.0-or-later
// The keyboard on the screen.
#pragma once

#include <cstdint>
#include <string>

namespace browser {

class Keyboard {
public:
	static constexpr int COLUMNS = 10, ROWS = 5; // the last one has LAST's keys, two columns each
	enum class Last { Shift, Layer, Space, Erase, Done };

	void open(std::string text);
	// The arrows move, and the rest are shortcuts. True when it's done.
	bool press(uint16_t buttons);

	// What's on a key of the first four rows.
	std::string key(int row, int column) const;
	int row() const { return row_; }
	int column() const { return column_; }
	bool shift() const { return shift_; }
	bool symbols() const { return symbols_; }
	const std::string &text() const { return text_; }

private:
	void erase();

	std::string text_;
	int row_ = 1, column_ = 0;
	bool shift_ = false, symbols_ = false;
};

} // namespace browser
