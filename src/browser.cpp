// SPDX-License-Identifier: GPL-3.0-or-later
#include "browser.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace browser {
namespace {

constexpr float WIDTH = 1280, HEIGHT = 720, BAR = 60, HINTS = 36;
constexpr Rect PAGE = { 0, BAR, WIDTH, HEIGHT - BAR - HINTS };
constexpr uint32_t GROUND = 0xFF151918, SURFACE = 0xFF222827, RAISED = 0xFF303837, INK = 0xFFF3F5F4, DIM = 0xFFA9B3B0;
// How many of the page's pixels the screen is wide, for each zoom.
constexpr float ZOOMS[] = { 1280, 1024, 853, 720, 600 };
constexpr float NOTICE_SECONDS = 2.5f;
constexpr size_t VISITS_MAX = 50, OPTIONS_SHOWN = 9;

struct Words {
	const char *key, *english, *portuguese;
};
constexpr Words WORDS[] = {
	{ "home", "Home", "Início" },
	{ "hint", "Address or search", "Endereço ou pesquisa" },
	{ "click", "Click", "Clicar" },
	{ "back", "Back", "Voltar" },
	{ "address", "Address", "Endereço" },
	{ "favorite", "Favorite", "Favorito" },
	{ "forward", "Forward", "Avançar" },
	{ "zoom", "Zoom", "Zoom" },
	{ "leave", "Xtreme360", "Xtreme360" },
	{ "choose", "Choose", "Escolher" },
	{ "cancel", "Cancel", "Cancelar" },
	{ "erase", "Erase", "Apagar" },
	{ "space", "Space", "Espaço" },
	{ "done", "Done", "Pronto" },
	{ "kept", "Kept on the home page", "Guardado no início" },
	{ "removed", "Taken off the home page", "Tirado do início" },
	{ "search", "Search", "Pesquisar" },
	{ "favorites", "Favorites", "Favoritos" },
	{ "about", "Made for simple pages: reading, news and searches. There's no JavaScript or video.",
		"Feito para páginas simples: leitura, notícias e pesquisas. Não há JavaScript nem vídeo." },
	{ "failed", "This page didn't open", "Esta página não abriu" },
	{ "failed_note", "Check the address and the console's connection, and try again.", "Confira o endereço e a conexão do console, e tente de novo." },
	{ "clock", "The console's date is wrong, and safe sites don't open without it. Set it in the Xbox menu: Settings, System, Console settings, Clock.",
		"A data do console está errada, e sem ela os sites seguros não abrem. Ajuste no menu do Xbox: Configurações, Sistema, Configurações do console, Relógio." },
	{ "type", "This kind of file can't be shown here.", "Não dá para mostrar este tipo de arquivo aqui." },
};

std::string escape(std::string_view text)
{
	std::string made;
	for (const char c : text)
		made += c == '<' ? std::string("&lt;") : c == '&' ? std::string("&amp;") : c == '"' ? std::string("&quot;") : std::string(1, c);
	return made;
}

ImFont *load_font(std::string_view file)
{
	ImFontConfig config;
	config.FontDataOwnedByAtlas = false;
	return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<char *>(file.data()), static_cast<int>(file.size()), 32, &config);
}

ImU32 color(uint32_t argb) { return IM_COL32(argb >> 16 & 0xFF, argb >> 8 & 0xFF, argb & 0xFF, argb >> 24); }

} // namespace

Browser::Browser(Settings settings, Letters letters, ImageLoader::OpenWeb open_web, std::function<void()> on_page_thread, std::function<void()> on_image_thread)
	: settings_(std::move(settings)), portuguese_(settings_.language.starts_with("pt")), fonts_(letters.regular, letters.bold),
	  letters_{ load_font(letters.regular), load_font(letters.bold) }, painter_(letters_[0], letters_[1], fonts_.shape().line()), favorites_(settings_.favorites, portuguese_),
	  page_(fonts_,
		  Page::Host{ std::move(open_web), [this] { return home(); }, [this](const Answer &answer) { return problem(answer); }, std::move(on_page_thread),
			  std::move(on_image_thread), settings_.language },
		  css_width(), css_height())
{
	page_.later([this] { favorites_.load(); });
	move(0);
}

const char *Browser::text(const char *key) const
{
	for (const Words &words : WORDS) {
		if (!strcmp(words.key, key))
			return portuguese_ ? words.portuguese : words.english;
	}
	return key;
}

// The page

float Browser::css_width() const { return ZOOMS[zoom_]; }
float Browser::scale() const { return PAGE.width / css_width(); }
float Browser::css_height() const { return PAGE.height / scale(); }

std::string Browser::home() const
{
	std::string made = "<!DOCTYPE html><title>" + std::string(text("home")) + R"(</title><style>
body { margin: 0; background: #151918; color: #f3f5f4; font-family: sans-serif }
main { display: block; width: 760px; margin: 0 auto; padding: 56px 0 }
h1 { font-size: 34px; margin: 0 0 22px } h2 { font-size: 19px; margin: 40px 0 12px } p { color: #a9b3b0; margin: 36px 0 0; font-size: 15px }
.search { width: 600px; height: 40px; font-size: 18px; padding: 4px 14px; background: #303837; color: #f3f5f4; border: 1px solid #55605d; border-radius: 8px }
.go { height: 50px; font-size: 18px; padding: 0 18px; background: #)";
	char accent[8];
	snprintf(accent, sizeof accent, "%06x", static_cast<unsigned>(settings_.accent & 0xFFFFFF));
	made += std::string(accent) + R"(; color: #151918; border: 0; border-radius: 8px }
a { display: block; padding: 13px 18px; margin: 0 0 8px; background: #222827; color: #f3f5f4; text-decoration: none; border-radius: 8px; font-size: 18px }
a:hover { background: #303837 } small { color: #a9b3b0; font-size: 14px }
</style><main><h1>)" + text("hint") + R"(</h1><form action="https://lite.duckduckgo.com/lite/" method="get"><input class="search" type="text" name="q"> <input class="go" type="submit" value=")"
		+ text("search") + "\"></form>";
	const std::vector<Favorite> favorites = favorites_.all();
	if (!favorites.empty())
		made += std::string("<h2>") + text("favorites") + "</h2>";
	for (const Favorite &favorite : favorites) {
		const size_t start = favorite.url.find("//");
		const std::string host = start == std::string::npos ? favorite.url : favorite.url.substr(start + 2, favorite.url.find('/', start + 2) - start - 2);
		made += "<a href=\"" + escape(favorite.url) + "\">" + escape(favorite.name) + " <small>" + escape(host) + "</small></a>";
	}
	return made + "<p>" + text("about") + "</p></main>";
}

std::string Browser::problem(const Answer &answer) const
{
	const char *const note = answer.clock ? "clock" : answer.error == "type" ? "type" : "failed_note";
	std::string made = R"(<!DOCTYPE html><style>body { margin: 0; background: #151918; color: #f3f5f4; font-family: sans-serif }
main { display: block; width: 720px; margin: 0 auto; padding: 90px 0 } h1 { font-size: 32px } p { font-size: 19px; line-height: 1.5 } small { color: #a9b3b0; font-size: 15px }
</style><title>)";
	made += std::string(text("failed")) + "</title><main><h1>" + text("failed") + "</h1><p>" + text(note) + "</p><small>" + escape(answer.url);
	if (answer.status)
		made += "<br>HTTP " + std::to_string(answer.status);
	else if (answer.error != "type")
		made += "<br>" + escape(answer.error);
	return made + "</small></main>";
}

void Browser::go(const std::string &url)
{
	visits_[at_].top = top_;
	visits_.resize(at_ + 1);
	visits_.push_back({ url });
	move(at_ + 1);
}

void Browser::move(size_t to)
{
	visits_[at_].top = top_;
	moving_to_ = to;
	move_top_ = visits_[to].top;
	Address address{ visits_[to].url };
	address.request = ++request_;
	page_.open(std::move(address));
}

void Browser::take_view()
{
	const uint32_t visit = view_.visit, asked = view_.asked;
	if (!page_.take_view(view_))
		return;
	if (view_.visit != visit && (!view_.request || view_.request == request_)) {
		if (view_.request) {
			at_ = moving_to_;
			visits_[at_].url = view_.url;
			top_ = target_ = move_top_;
		} else {
			visits_[at_].top = top_;
			visits_.resize(at_ + 1);
			visits_.push_back({ view_.url });
			if (visits_.size() > VISITS_MAX)
				visits_.erase(visits_.begin());
			at_ = visits_.size() - 1;
			top_ = target_ = 0;
		}
		mode_ = Mode::Page;
		page_.look(top_);
	}
	if (view_.jump)
		top_ = target_ = *view_.jump;
	if (view_.asked != asked) {
		if (view_.field) {
			keyboard_.open(view_.field->text);
			mode_ = Mode::Field;
		} else if (!view_.options.empty()) {
			const auto chosen = std::find_if(view_.options.begin(), view_.options.end(), [](const Option &option) { return option.chosen; });
			option_ = chosen == view_.options.end() ? 0 : static_cast<size_t>(chosen - view_.options.begin());
			mode_ = Mode::Options;
		}
	}
}

void Browser::zoom(int by)
{
	const auto wanted = static_cast<size_t>(std::clamp(static_cast<int>(zoom_) + by, 0, static_cast<int>(std::size(ZOOMS)) - 1));
	if (wanted == zoom_)
		return;
	// About the same part of the page stays in view.
	const float before = css_width();
	zoom_ = wanted;
	top_ = target_ = top_ * before / css_width();
	page_.resize(css_width(), css_height());
	page_.look(top_);
}

void Browser::notice(const char *key)
{
	notice_ = key;
	notice_left_ = NOTICE_SECONDS;
}

// The controller

// The arrows repeat while they're held.
uint16_t Browser::pressed_now(const Pad &pad, float seconds)
{
	constexpr uint16_t ARROWS = BUTTON_UP | BUTTON_DOWN | BUTTON_LEFT | BUTTON_RIGHT;
	constexpr float STICK = 0.55f, FIRST = 0.35f, NEXT = 0.07f;
	uint16_t held = pad.held;
	if (mode_ != Mode::Page) {
		held |= pad.left_y > STICK ? BUTTON_DOWN : pad.left_y < -STICK ? BUTTON_UP : 0;
		held |= pad.left_x > STICK ? BUTTON_RIGHT : pad.left_x < -STICK ? BUTTON_LEFT : 0;
	}
	uint16_t pressed = held & static_cast<uint16_t>(~held_);
	if (held != held_) {
		repeat_ = FIRST;
	} else if (held & (mode_ == Mode::Page ? ARROWS : ARROWS | BUTTON_X)) {
		repeat_ -= seconds;
		if (repeat_ <= 0) {
			pressed |= held & (mode_ == Mode::Page ? ARROWS : ARROWS | BUTTON_X);
			repeat_ = NEXT;
		}
	}
	held_ = held;
	return pressed;
}

bool Browser::update(const Pad &pad, float seconds)
{
	seconds_ = seconds;
	notice_left_ = std::max(0.0f, notice_left_ - seconds);
	loading_ = view_.loading ? loading_ + seconds : 0;
	take_view();
	const uint16_t pressed = pressed_now(pad, seconds);
	if (pressed & BUTTON_BACK)
		return false;
	switch (mode_) {
	case Mode::Page: use_page(pad, pressed, seconds); break;
	case Mode::Options: use_options(pressed); break;
	case Mode::Address:
	case Mode::Field: use_keyboard(pressed); break;
	}
	return true;
}

void Browser::use_page(const Pad &pad, uint16_t pressed, float seconds)
{
	constexpr float CURSOR = 900, SCROLL = 1700, STEP = 110, SMOOTH = 14, TRIGGER = 0.5f;
	// Slow near the middle, to aim with.
	const auto curve = [](float value) { return value * std::abs(value); };
	const float length = std::hypot(pad.left_x, pad.left_y), x = cursor_x_, y = cursor_y_;
	cursor_x_ = std::clamp(cursor_x_ + curve(pad.left_x) * CURSOR * seconds, 4.0f, WIDTH - 8);
	const float wanted = cursor_y_ + curve(pad.left_y) * CURSOR * seconds;
	cursor_y_ = std::clamp(wanted, PAGE.y + 2, PAGE.bottom() - 8);
	// Past an edge, the page moves instead.
	target_ += (wanted - cursor_y_) / scale();
	target_ += curve(pad.right_y) * SCROLL * seconds;
	target_ += static_cast<float>(((pressed & BUTTON_DOWN) != 0) - ((pressed & BUTTON_UP) != 0)) * STEP;
	target_ += static_cast<float>(((pressed & BUTTON_RIGHT) != 0) - ((pressed & BUTTON_LEFT) != 0)) * css_height() * 0.85f;
	target_ = std::clamp(target_, 0.0f, std::max(0.0f, view_.height - css_height()));
	const float before = top_;
	top_ += (target_ - top_) * std::min(1.0f, seconds * SMOOTH);
	if (std::abs(target_ - top_) < 0.3f)
		top_ = target_;
	if (top_ != before)
		page_.look(top_);
	const float page_x = (cursor_x_ - PAGE.x) / scale(), page_y = (cursor_y_ - PAGE.y) / scale() + top_;
	if (length > 0 && (cursor_x_ != x || cursor_y_ != y))
		page_.hover(page_x, page_y);

	const bool pulled[] = { pad.left_trigger > TRIGGER, pad.right_trigger > TRIGGER };
	for (int i = 0; i < 2; i++) {
		if (pulled[i] && !triggers_[i])
			zoom(i ? 1 : -1);
		triggers_[i] = pulled[i];
	}
	if (pressed & BUTTON_A) {
		page_.click(page_x, page_y);
	} else if (pressed & BUTTON_B) {
		if (view_.loading && view_.visit && view_.request == request_ && loading_ > 1)
			page_.stop();
		else if (at_)
			move(at_ - 1);
	} else if (pressed & BUTTON_RB) {
		if (at_ + 1 < visits_.size())
			move(at_ + 1);
	} else if (pressed & (BUTTON_X | BUTTON_START)) {
		keyboard_.open("");
		mode_ = Mode::Address;
	} else if ((pressed & BUTTON_Y) && !view_.url.empty()) {
		favorites_.toggle({ view_.url, view_.title.empty() ? view_.url : view_.title });
		notice(favorites_.has(view_.url) ? "kept" : "removed");
		page_.later([this] { favorites_.save(); });
	}
}

void Browser::use_keyboard(uint16_t pressed)
{
	if (pressed & BUTTON_B) {
		mode_ = Mode::Page;
		return;
	}
	if (!keyboard_.press(pressed))
		return;
	const bool address = mode_ == Mode::Address;
	mode_ = Mode::Page;
	if (!address)
		page_.type(keyboard_.text(), true);
	else if (const std::string url = address_for(keyboard_.text()); !url.empty())
		go(url);
}

void Browser::use_options(uint16_t pressed)
{
	const size_t count = view_.options.size();
	if (pressed & BUTTON_UP)
		option_ = (option_ + count - 1) % count;
	if (pressed & BUTTON_DOWN)
		option_ = (option_ + 1) % count;
	if (pressed & BUTTON_A)
		page_.choose(view_.options[option_].index);
	if (pressed & (BUTTON_A | BUTTON_B))
		mode_ = Mode::Page;
}

// Drawing

Rect Browser::units(const Rect &box) const { return { box.x * unit_, box.y * unit_, box.width * unit_, box.height * unit_ }; }

void Browser::box(const Rect &box, uint32_t argb, float radius) const
{
	const Rect at = units(box);
	list_->AddRectFilled({ at.x, at.y }, { at.right(), at.bottom() }, color(argb), radius * unit_);
}

// Gives the place where it ends.
float Browser::write(float x, float y, float size, uint32_t argb, std::string_view what, bool bold) const
{
	list_->AddText(letters_[bold], size * fonts_.shape().line() * unit_, { std::round(x * unit_), std::round(y * unit_) }, color(argb), what.data(),
		what.data() + what.size());
	return x + measure(what, size, bold);
}

float Browser::measure(std::string_view what, float size, bool bold) const { return fonts_.width(what, size, bold); }

void Browser::draw(ImDrawList &list, float width, float height)
{
	list_ = &list;
	unit_ = height / HEIGHT;
	box({ 0, 0, width / unit_, HEIGHT }, GROUND);
	if (view_.picture)
		painter_.draw(list, *view_.picture, units(PAGE), 0, top_, scale() * unit_);
	painter_.end_frame();
	// How far down the page it is.
	if (view_.height > css_height() + 1) {
		const float share = css_height() / view_.height, tall = std::max(30.0f, PAGE.height * share);
		const float along = std::clamp(top_ / (view_.height - css_height()), 0.0f, 1.0f);
		box({ WIDTH - 8, PAGE.y + (PAGE.height - tall) * along, 5, tall }, 0x90808A87, 2.5f);
	}
	if (mode_ == Mode::Page)
		draw_cursor();
	draw_bar();
	draw_hints();
	if (mode_ == Mode::Address || mode_ == Mode::Field)
		draw_keyboard();
	if (mode_ == Mode::Options)
		draw_options();
	if (notice_left_ > 0) {
		const float wide = measure(text(notice_), 18);
		box({ 640 - wide / 2 - 22, PAGE.bottom() - 66, wide + 44, 44 }, GROUND, 22);
		write(640 - wide / 2, PAGE.bottom() - 57, 18, INK, text(notice_));
	}
}

void Browser::draw_bar() const
{
	const uint32_t accent = settings_.accent | 0xFF000000;
	box({ 0, 0, WIDTH, BAR }, GROUND);
	box({ 48, 11, WIDTH - 96, 38 }, SURFACE, 19);
	const bool home = view_.url.empty();
	list_->PushClipRect({ 64 * unit_, 0 }, { (WIDTH - 110) * unit_, BAR * unit_ }, true);
	float x = 68;
	if (view_.url.starts_with("http://"))
		x = write(x, 18, 17, 0xFFF2B84B, "http ") + 2;
	if (home) {
		write(x, 18, 17, DIM, text("hint"));
	} else {
		if (!view_.title.empty())
			x = write(x, 18, 17, INK, view_.title, true) + 14;
		const size_t start = view_.url.find("//");
		write(x, 18, 17, DIM, std::string_view(view_.url).substr(start == std::string::npos ? 0 : start + 2));
	}
	list_->PopClipRect();
	if (!home && favorites_.has(view_.url)) {
		ImVec2 star[10];
		for (int i = 0; i < 10; i++) {
			const float turn = static_cast<float>(i) * 0.62831853f - 1.5707963f, reach = i % 2 ? 4.2f : 9.5f;
			star[i] = { (WIDTH - 78 + std::cos(turn) * reach) * unit_, (30 + std::sin(turn) * reach) * unit_ };
		}
		list_->AddConcavePolyFilled(star, 10, color(accent));
	}
	if (view_.loading) {
		// A bar that goes across, as nobody knows how long it will take.
		const float along = std::fmod(loading_ * 0.7f, 1.0f) * (WIDTH + 300) - 300;
		box({ along, BAR - 3, 300, 3 }, accent, 1.5f);
	}
}

void Browser::draw_hints() const
{
	struct Hint {
		const char *button, *key;
	};
	static constexpr Hint ON_PAGE[] = { { "A", "click" }, { "B", "back" }, { "RB", "forward" }, { "X", "address" }, { "Y", "favorite" }, { "LT RT", "zoom" }, { "BACK", "leave" } };
	static constexpr Hint ON_KEYS[] = { { "A", "choose" }, { "X", "erase" }, { "Y", "space" }, { "START", "done" }, { "B", "cancel" } };
	static constexpr Hint ON_OPTIONS[] = { { "A", "choose" }, { "B", "cancel" } };
	box({ 0, HEIGHT - HINTS, WIDTH, HINTS }, GROUND);
	float x = 48;
	const auto show = [&](const auto &hints) {
		for (const Hint &hint : hints) {
			x = write(x, HEIGHT - HINTS + 7, 14, settings_.accent | 0xFF000000, hint.button, true) + 7;
			x = write(x, HEIGHT - HINTS + 7, 14, DIM, text(hint.key)) + 26;
		}
	};
	if (mode_ == Mode::Page)
		show(ON_PAGE);
	else if (mode_ == Mode::Options)
		show(ON_OPTIONS);
	else
		show(ON_KEYS);
}

void Browser::draw_cursor() const
{
	static constexpr ImVec2 ARROW[] = { { 0, 0 }, { 0, 21 }, { 5, 16.5f }, { 8.5f, 24 }, { 12, 22.5f }, { 8.6f, 15 }, { 15, 15 } };
	ImVec2 points[std::size(ARROW)];
	for (size_t i = 0; i < std::size(ARROW); i++)
		points[i] = { (cursor_x_ + ARROW[i].x) * unit_, (cursor_y_ + ARROW[i].y) * unit_ };
	list_->AddConcavePolyFilled(points, std::size(ARROW), color(view_.over_link ? settings_.accent | 0xFF000000 : 0xFFFFFFFF));
	list_->AddPolyline(points, std::size(ARROW), color(0xFF101312), ImDrawFlags_Closed, 1.4f * unit_);
}

void Browser::draw_keyboard() const
{
	constexpr float KEY = 78, TALL = 50, GAP = 8, TOP = 340, LEFT = (WIDTH - 10 * KEY - 9 * GAP) / 2;
	const uint32_t accent = settings_.accent | 0xFF000000;
	box({ 0, BAR, WIDTH, HEIGHT - BAR - HINTS }, 0xA0000000);
	box({ 0, TOP - 84, WIDTH, HEIGHT - HINTS - TOP + 84 }, GROUND);
	// What's typed, of which the end always shows.
	box({ LEFT, TOP - 66, WIDTH - 2 * LEFT, 48 }, SURFACE, 8);
	std::string shown = keyboard_.text();
	if (mode_ == Mode::Field && view_.field && view_.field->secret) {
		std::string dots;
		for (std::string_view rest = shown; !rest.empty(); (void)take_character(rest))
			dots += "•";
		shown = std::move(dots);
	}
	const float room = WIDTH - 2 * LEFT - 36, wide = measure(shown, 21);
	list_->PushClipRect({ (LEFT + 16) * unit_, 0 }, { (WIDTH - LEFT - 14) * unit_, HEIGHT * unit_ }, true);
	const float end = write(LEFT + 18 - std::max(0.0f, wide - room), TOP - 57, 21, INK, shown);
	box({ end + 2, TOP - 54, 2, 24 }, accent);
	if (shown.empty() && mode_ == Mode::Address)
		write(LEFT + 26, TOP - 57, 21, DIM, text("hint"));
	list_->PopClipRect();
	const auto key = [&](float x, float y, float width, std::string_view label, bool here, bool on, float size) {
		box({ x, y, width, TALL }, here ? accent : on ? RAISED + 0x101010 : SURFACE, 8);
		write(x + (width - measure(label, size)) / 2, y + (TALL - size * fonts_.shape().line()) / 2, size, here ? GROUND : INK, label);
	};
	for (int row = 0; row < Keyboard::ROWS - 1; row++) {
		for (int column = 0; column < Keyboard::COLUMNS; column++)
			key(LEFT + static_cast<float>(column) * (KEY + GAP), TOP + static_cast<float>(row) * (TALL + GAP), KEY, keyboard_.key(row, column),
				row == keyboard_.row() && column == keyboard_.column(), false, 22);
	}
	const std::string_view last[] = { "Shift  LB", keyboard_.symbols() ? "abc  RB" : "#?á  RB", text("space"), text("erase"), text("done") };
	for (int i = 0; i < 5; i++)
		key(LEFT + static_cast<float>(i) * 2 * (KEY + GAP), TOP + 4 * (TALL + GAP), 2 * KEY + GAP, last[i],
			keyboard_.row() == Keyboard::ROWS - 1 && keyboard_.column() / 2 == i, (i == 0 && keyboard_.shift()) || (i == 1 && keyboard_.symbols()), 18);
}

void Browser::draw_options() const
{
	constexpr float WIDE = 560, TALL = 46;
	const size_t count = std::min(view_.options.size(), OPTIONS_SHOWN);
	const size_t first = std::min(option_ > OPTIONS_SHOWN / 2 ? option_ - OPTIONS_SHOWN / 2 : 0, view_.options.size() - count);
	const float tall = static_cast<float>(count) * TALL + 24, x = (WIDTH - WIDE) / 2, y = PAGE.y + (PAGE.height - tall) / 2;
	box(PAGE, 0xA0000000);
	box({ x, y, WIDE, tall }, GROUND, 14);
	for (size_t i = 0; i < count; i++) {
		const bool here = first + i == option_;
		const float line = y + 12 + static_cast<float>(i) * TALL;
		box({ x + 12, line, WIDE - 24, TALL - 4 }, here ? settings_.accent | 0xFF000000 : SURFACE, 8);
		list_->PushClipRect({ (x + 24) * unit_, 0 }, { (x + WIDE - 24) * unit_, HEIGHT * unit_ }, true);
		write(x + 28, line + 8, 18, here ? GROUND : INK, view_.options[first + i].label);
		list_->PopClipRect();
	}
}

} // namespace browser
