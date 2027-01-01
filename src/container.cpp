// SPDX-License-Identifier: GPL-3.0-or-later
#include "container.h"

#include <algorithm>
#include <cmath>

#include <litehtml/url.h>

namespace browser {

using namespace litehtml;

namespace {

constexpr size_t TILES_MAX = 600;

Rect rect(const position &box) { return { box.x.value(), box.y.value(), box.width.value(), box.height.value() }; }

} // namespace

Container::Container(const Fonts &fonts, std::string language, std::function<std::string(const std::string &)> get_css)
	: fonts_(fonts), language_(std::move(language)), get_css_(std::move(get_css))
{
}

void Container::reset(const std::string &url, float width, float height)
{
	resize(width, height);
	page_url_ = base_ = url;
	title_.clear();
	images_.clear();
	wishes_ = {};
	over_link_ = false;
	focus_ = control_type::none;
	focus_text_.clear();
}

void Container::resize(float width, float height)
{
	width_ = width;
	height_ = height;
}

std::string Container::resolve(const std::string &url, const std::string &base) const
{
	return litehtml::resolve(litehtml::url(base.empty() ? base_ : base), litehtml::url(url)).str();
}

Picture Container::draw(document &page, float top, float bottom)
{
	picture_ = {};
	picture_.top = top;
	picture_.bottom = bottom;
	part_ = { 0, top, width_, bottom - top };
	const position clip(0, top, width_, bottom - top);
	page.draw(0, 0, 0, &clip);
	return std::move(picture_);
}

// Drawing

uint32_t Container::pack(const web_color &color) const
{
	return static_cast<uint32_t>(static_cast<float>(color.alpha) * opacities_.back() + 0.5f) << 24 | uint32_t{ color.red } << 16
		| uint32_t{ color.green } << 8 | color.blue;
}

Paint *Container::add(Paint::Kind kind, const position &box, const clipping *clip)
{
	Paint paint;
	paint.kind = kind;
	paint.box = rect(box);
	if (!moves_.empty()) {
		paint.box.x += moves_.back().x;
		paint.box.y += moves_.back().y;
	}
	paint.clip = part_;
	clipping::apply(clip, [&](const clipping &one) {
		const Rect here = rect(one.pos());
		if (one.clips_x() && one.clips_y())
			paint.clip = overlap(paint.clip, here);
		else if (one.clips_x())
			paint.clip = overlap(paint.clip, { here.x, paint.clip.y, here.width, paint.clip.height });
		else if (one.clips_y())
			paint.clip = overlap(paint.clip, { paint.clip.x, here.y, paint.clip.width, here.height });
	});
	const Rect seen = overlap(paint.clip, paint.box);
	if (seen.width <= 0 || seen.height <= 0)
		return nullptr;
	picture_.paints.push_back(std::move(paint));
	return &picture_.paints.back();
}

void Container::fill(const position &box, const web_color &color, const clipping *clip, float radius)
{
	if (!color.alpha)
		return;
	if (Paint *const paint = add(Paint::Kind::Fill, box, clip)) {
		std::fill_n(paint->colors, 4, pack(color));
		paint->radius = radius;
	}
}

uint_ptr Container::create_font(const font_description &description, const document *, font_metrics *metrics)
{
	auto *const made = new Face{ description.size.value(), description.weight >= 600, description.decoration_line };
	if (metrics) {
		const Fonts::Shape &shape = fonts_.shape();
		metrics->font_size = description.size;
		metrics->ascent = std::round(shape.ascent * made->size);
		metrics->descent = std::round(shape.descent * made->size);
		metrics->height = metrics->ascent + metrics->descent;
		metrics->x_height = shape.x_height * made->size;
		metrics->ch_width = fonts_.width("0", made->size, made->bold);
		metrics->draw_spaces = made->lines != text_decoration_line_none;
		metrics->sub_shift = made->size / 5;
		metrics->super_shift = made->size / 3;
	}
	return reinterpret_cast<uint_ptr>(made);
}

void Container::draw_text(uint_ptr, const char *text, const draw_text_opt &how)
{
	const Face &font = face(how.font);
	if (Paint *const paint = add(Paint::Kind::Text, how.pos, how.clip)) {
		paint->colors[0] = pack(how.color);
		paint->bold = font.bold;
		paint->size = font.size;
		paint->start = static_cast<uint32_t>(picture_.text.size());
		paint->length = static_cast<uint32_t>(strlen(text));
		picture_.text += text;
	}
	const float thick = std::max(1.0f, std::round(font.size / 16)), base = how.pos.y.value() + std::round(fonts_.shape().ascent * font.size);
	const auto line = [&](int which, float y) {
		if (font.lines & which)
			fill({ how.pos.x, y, how.pos.width, thick }, how.color, how.clip);
	};
	line(text_decoration_line_underline, base + thick);
	line(text_decoration_line_overline, how.pos.y.value());
	line(text_decoration_line_line_through, base - std::round(fonts_.shape().x_height * font.size / 2));
}

void Container::draw_list_marker(uint_ptr, const list_marker &marker, const clipping *clip)
{
	if (marker.marker_type == list_style_type_none)
		return;
	if (marker.marker_type == list_style_type_circle || marker.marker_type == list_style_type_disc || marker.marker_type == list_style_type_square)
		fill(marker.pos, marker.color, clip, marker.marker_type == list_style_type_square ? 0 : marker.pos.width.value() / 2);
}

void Container::draw_solid_fill(uint_ptr, const background_layer &layer, const web_color &color, const clipping *clip)
{
	if (layer.is_root) {
		if (color.alpha)
			picture_.ground = pack(color) | 0xFF000000;
		return;
	}
	const clipping box(layer.clip_box, layer.border_radius, clip);
	fill(layer.border_box, color, &box, layer.border_radius.top_left_x.value());
}

// From one corner color to the other: enough for what pages use them for.
void Container::gradient(const background_layer &layer, const background_layer::gradient_base &colors, pointF from, pointF to, const clipping *clip)
{
	if (colors.color_points.empty())
		return;
	const float x = to.x - from.x, y = to.y - from.y, length = x * x + y * y;
	const auto color_at = [&](float px, float py) {
		const float along = length > 0 ? std::clamp(((px - from.x) * x + (py - from.y) * y) / length, 0.0f, 1.0f) : 0;
		size_t after = 0;
		while (after < colors.color_points.size() && colors.color_points[after].offset < along)
			after++;
		if (after == 0)
			return pack(colors.color_points.front().color);
		if (after == colors.color_points.size())
			return pack(colors.color_points.back().color);
		const auto &a = colors.color_points[after - 1], &b = colors.color_points[after];
		const float share = b.offset > a.offset ? (along - a.offset) / (b.offset - a.offset) : 1;
		const auto mix = [share](byte one, byte other) { return static_cast<byte>(static_cast<float>(one) * (1 - share) + static_cast<float>(other) * share + 0.5f); };
		return pack({ mix(a.color.red, b.color.red), mix(a.color.green, b.color.green), mix(a.color.blue, b.color.blue), mix(a.color.alpha, b.color.alpha) });
	};
	const clipping area(layer.clip_box, layer.border_radius, clip);
	const Rect box = rect(layer.origin_box);
	if (Paint *const paint = add(Paint::Kind::Fill, layer.is_root ? position(0, part_.y, width_, part_.height) : layer.origin_box, &area)) {
		paint->radius = layer.border_radius.top_left_x.value();
		paint->colors[0] = color_at(box.x, box.y);
		paint->colors[1] = color_at(box.right(), box.y);
		paint->colors[2] = color_at(box.right(), box.bottom());
		paint->colors[3] = color_at(box.x, box.bottom());
	}
}

void Container::draw_linear_gradient(uint_ptr, const background_layer &layer, const background_layer::linear_gradient &shade, const clipping *clip)
{
	gradient(layer, shade, shade.start, shade.end, clip);
}

void Container::draw_radial_gradient(uint_ptr, const background_layer &layer, const background_layer::radial_gradient &shade, const clipping *clip)
{
	gradient(layer, shade, shade.position, { shade.position.x, shade.position.y + shade.radius.y }, clip);
}

void Container::draw_conic_gradient(uint_ptr, const background_layer &layer, const background_layer::conic_gradient &shade, const clipping *clip)
{
	if (!shade.color_points.empty())
		draw_solid_fill(0, layer, shade.color_points.front().color, clip);
}

void Container::draw_borders(uint_ptr, const borders &borders, const position &box, bool, const clipping *clip)
{
	const Rect at = rect(box);
	const float left = borders.left.width.value(), top = borders.top.width.value(), right = borders.right.width.value(), bottom = borders.bottom.width.value();
	const auto shown = [](const border &side) { return side.width.value() > 0 && side.style != border_style_none && side.style != border_style_hidden; };
	const float radius = borders.radius.top_left_x.value();
	const bool whole = shown(borders.left) && shown(borders.top) && shown(borders.right) && shown(borders.bottom) && borders.left.color == borders.top.color
		&& borders.left.color == borders.right.color && borders.left.color == borders.bottom.color;
	if (whole && radius > 0) {
		// A fill with a thickness is an outline.
		if (Paint *const paint = add(Paint::Kind::Fill, box, clip)) {
			std::fill_n(paint->colors, 4, pack(borders.left.color));
			paint->radius = radius;
			paint->size = std::max({ left, top, right, bottom });
		}
		return;
	}
	if (shown(borders.top))
		fill({ at.x, at.y, at.width, top }, borders.top.color, clip);
	if (shown(borders.bottom))
		fill({ at.x, at.bottom() - bottom, at.width, bottom }, borders.bottom.color, clip);
	if (shown(borders.left))
		fill({ at.x, at.y + top, left, at.height - top - bottom }, borders.left.color, clip);
	if (shown(borders.right))
		fill({ at.right() - right, at.y + top, right, at.height - top - bottom }, borders.right.color, clip);
}

void Container::push_transform(uint_ptr, const transform_matrix &matrix)
{
	// Only moving is drawn; what's turned or scaled stays as it was.
	const pointF before = moves_.empty() ? pointF{} : moves_.back();
	const bool moving = matrix.xx == 1 && matrix.yy == 1 && matrix.xy == 0 && matrix.yx == 0;
	moves_.push_back(moving ? pointF{ before.x + static_cast<float>(matrix.x0), before.y + static_cast<float>(matrix.y0) } : before);
}

void Container::draw_combobox_marker(uint_ptr, const position &box, const web_color &color, const clipping *clip)
{
	const float middle = box.x.value() + box.width.value() / 2, y = box.y.value() + box.height.value() / 2;
	for (int i = 0; i < 4; i++) {
		const auto reach = static_cast<float>(4 - i);
		fill({ middle - reach, y - 2 + static_cast<float>(i), reach * 2, 1 }, color, clip);
	}
}

void Container::draw_check(const position &box, bool checked, bool disabled, bool round, const clipping *clip)
{
	const float side = std::min(box.width.value(), box.height.value());
	const position square(box.x.value() + (box.width.value() - side) / 2, box.y.value() + (box.height.value() - side) / 2, side, side);
	const auto inner = [&](float by) { return position(square.x.value() + by, square.y.value() + by, side - 2 * by, side - 2 * by); };
	const float corner = round ? side / 2 : 2;
	fill(square, disabled ? web_color(190, 190, 190) : web_color(110, 110, 110), clip, corner);
	fill(inner(1), web_color(255, 255, 255), clip, corner - 1);
	if (checked)
		fill(inner(side / 4), disabled ? web_color(150, 150, 150) : web_color(20, 110, 60), clip, round ? side / 4 : 1);
}

void Container::draw_checkbox(uint_ptr, const position &box, bool checked, bool disabled, const clipping *clip) { draw_check(box, checked, disabled, false, clip); }
void Container::draw_radio(uint_ptr, const position &box, bool checked, bool disabled, const clipping *clip) { draw_check(box, checked, disabled, true, clip); }

// Images

uint_ptr Container::load_image(const std::string &source, const std::string &base, bool)
{
	const std::string url = resolve(source, base);
	if (!url.starts_with("http"))
		return 0;
	return reinterpret_cast<uint_ptr>(&*images_.try_emplace(url).first);
}

void Container::get_image_size(uint_ptr image, size &size)
{
	size = {};
	if (!image)
		return;
	if (const ImagePointer &found = reinterpret_cast<const decltype(images_)::value_type *>(image)->second)
		size = { found->width, found->height };
}

void Container::draw_image(uint_ptr, const background_layer &layer, uint_ptr id, const clipping *clip)
{
	const ImagePointer image = id ? reinterpret_cast<const decltype(images_)::value_type *>(id)->second : nullptr;
	const Rect one = rect(layer.origin_box), all = rect(layer.clip_box);
	if (!image || one.width < 1 || one.height < 1)
		return;
	const clipping area(layer.clip_box, layer.border_radius, clip);
	const bool across = layer.repeat == background_repeat_repeat || layer.repeat == background_repeat_repeat_x;
	const bool down = layer.repeat == background_repeat_repeat || layer.repeat == background_repeat_repeat_y;
	const Rect seen = overlap(all, part_);
	const float left = across ? one.x - std::ceil((one.x - seen.x) / one.width) * one.width : one.x;
	const float top = down ? one.y - std::ceil((one.y - seen.y) / one.height) * one.height : one.y;
	size_t tiles = 0;
	for (float y = top; y < (down ? seen.bottom() : top + 1); y += one.height) {
		for (float x = left; x < (across ? seen.right() : left + 1) && tiles < TILES_MAX; x += one.width, tiles++) {
			if (Paint *const paint = add(Paint::Kind::Image, { x, y, one.width, one.height }, &area)) {
				paint->image = image;
				paint->colors[0] = pack({ 255, 255, 255 });
				paint->radius = layer.border_radius.top_left_x.value();
			}
		}
	}
}

// The page

// Drawings within the page have titles too, which come after its own.
void Container::set_caption(const char *caption)
{
	if (title_.empty())
		title_ = caption;
}

void Container::transform_text(std::string &text, text_transform how)
{
	if (how == text_transform_none)
		return;
	const auto letter = [](uint32_t c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0xC0; };
	const auto upper = [](uint32_t c) { return (c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7) ? c - 32 : c; };
	const auto lower = [](uint32_t c) { return (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) ? c + 32 : c; };
	std::string changed;
	bool first = true;
	for (std::string_view rest = text; !rest.empty();) {
		const uint32_t c = take_character(rest);
		append_character(changed, how == text_transform_lowercase ? lower(c) : how == text_transform_uppercase || first ? upper(c) : c);
		first = !letter(c) && c != '\'';
	}
	text = std::move(changed);
}

void Container::import_css(std::string &text, const std::string &url, std::string &base)
{
	const std::string whole = resolve(url, base);
	text = get_css_(whole);
	base = whole;
}

void Container::get_media_features(media_features &media) const
{
	media.type = media_type_screen;
	media.width = media.device_width = width_;
	media.height = media.device_height = height_;
	media.color = 8;
	media.resolution = 96;
}

void Container::get_language(std::string &language, std::string &culture) const
{
	language = language_.substr(0, 2);
	culture = language_;
}

void Container::on_focus_change(const element::ptr &element, const char *, control_type type, const control_data &data)
{
	focus_ = element ? type : control_type::none;
	focus_text_.clear();
	on_change(element, nullptr, data);
}

void Container::on_change(const element::ptr &, const char *, const control_data &data)
{
	if (const auto *const text = std::get_if<text_control_data>(&data))
		focus_text_ = text->text;
}

bool Container::show_select_popup(const element::ptr &, const char *, const select_control_data &choices)
{
	wishes_.choices = choices;
	return true;
}

} // namespace browser
