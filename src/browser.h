// SPDX-License-Identifier: GPL-3.0-or-later
// Everything on the screen but the page itself, and what the controller does.
#pragma once

#include "buttons.h"
#include "favorites.h"
#include "keyboard.h"
#include "page.h"
#include "painter.h"

namespace browser {

struct Settings {
	std::string language = "en"; // "pt-BR" too
	uint32_t accent = 0x3DD68C;
	std::string favorites; // their file
};

class Browser {
public:
	// The fonts are the two .ttf files, which must stay there.
	struct Letters {
		std::string_view regular, bold;
	};
	Browser(Settings settings, Letters letters, ImageLoader::OpenWeb open_web, std::function<void()> on_page_thread = {},
		std::function<void()> on_image_thread = {});

	// Each frame. False once it's to be left.
	bool update(const Pad &pad, float seconds);
	void draw(ImDrawList &list, float width, float height);

	void go(const std::string &url);
	const View &view() const { return view_; }

private:
	enum class Mode { Page, Address, Field, Options };
	struct Visit {
		std::string url;
		float top = 0;
	};

	void move(size_t to);
	void take_view();
	void use_page(const Pad &pad, uint16_t pressed, float seconds);
	void use_keyboard(uint16_t pressed);
	void use_options(uint16_t pressed);
	uint16_t pressed_now(const Pad &pad, float seconds);
	void zoom(int by);
	void notice(const char *key);
	float css_width() const;
	float css_height() const;
	float scale() const; // how many units one of the page's pixels takes
	const char *text(const char *key) const;
	std::string home() const;
	std::string problem(const Answer &answer) const;
	void draw_bar() const;
	void draw_hints() const;
	void draw_cursor() const;
	void draw_keyboard() const;
	void draw_options() const;

	// All drawn in units, of which the screen is 1280 by 720.
	Rect units(const Rect &box) const;
	void box(const Rect &box, uint32_t color, float radius = 0) const;
	float write(float x, float y, float size, uint32_t color, std::string_view what, bool bold = false) const;
	float measure(std::string_view what, float size, bool bold = false) const;

	const Settings settings_;
	const bool portuguese_;
	Fonts fonts_;
	ImFont *letters_[2];
	Painter painter_;
	Favorites favorites_;
	View view_;
	std::vector<Visit> visits_ = { {} };
	size_t at_ = 0, moving_to_ = 0;
	uint32_t request_ = 0;
	float move_top_ = 0; // where to go back to in the page that's opening
	Mode mode_ = Mode::Page;
	Keyboard keyboard_;
	size_t option_ = 0;
	float cursor_x_ = 640, cursor_y_ = 300, top_ = 0, target_ = 0;
	size_t zoom_ = 1;
	uint16_t held_ = 0;
	float repeat_ = 0, seconds_ = 0, loading_ = 0;
	bool triggers_[2] = {};
	const char *notice_ = nullptr;
	float notice_left_ = 0;
	float unit_ = 1; // of the screen's pixels
	ImDrawList *list_ = nullptr;
	Page page_; // last, as its threads use some of the others
};

} // namespace browser
