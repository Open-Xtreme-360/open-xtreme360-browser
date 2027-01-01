// SPDX-License-Identifier: GPL-3.0-or-later
// What litehtml, which lays pages out, asks of its host. It draws into a Picture.
#pragma once

#include <functional>
#include <map>
#include <optional>

#include <litehtml.h>

#include "fonts.h"
#include "picture.h"

namespace browser {

// What the page asks for as it's used.
struct Wishes {
	std::string link; // as it's written in the page
	std::optional<litehtml::form_data> form;
	std::optional<litehtml::select_control_data> choices; // to pick one of
};

class Container final : public litehtml::document_container {
public:
	// get_css brings a style sheet, which may take a while. All on the page's thread.
	Container(const Fonts &fonts, std::string language, std::function<std::string(const std::string &url)> get_css);

	// For a new page.
	void reset(const std::string &url, float width, float height);
	void resize(float width, float height);
	Picture draw(litehtml::document &page, float top, float bottom);

	const std::string &title() const { return title_; }
	std::string resolve(const std::string &url) const { return resolve(url, {}); }
	// Images the page uses, by their whole addresses; null until they come.
	std::map<std::string, ImagePointer> &images() { return images_; }

	Wishes take_wishes() { return std::exchange(wishes_, {}); }
	bool over_link() const { return over_link_; }
	// Of the field being typed into, if there's one.
	litehtml::control_type focus() const { return focus_; }
	const std::string &focus_text() const { return focus_text_; }

private:
	struct Face {
		float size;
		bool bold;
		int lines; // under, over and through it
	};
	static const Face &face(litehtml::uint_ptr font) { return *reinterpret_cast<const Face *>(font); }
	std::string resolve(const std::string &url, const std::string &base) const;
	void fill(const litehtml::position &box, const litehtml::web_color &color, const litehtml::clipping *clip, float radius = 0);
	// Nothing if it can't be seen.
	Paint *add(Paint::Kind kind, const litehtml::position &box, const litehtml::clipping *clip);
	uint32_t pack(const litehtml::web_color &color) const;
	void gradient(const litehtml::background_layer &layer, const litehtml::background_layer::gradient_base &colors, litehtml::pointF from,
		litehtml::pointF to, const litehtml::clipping *clip);

	litehtml::uint_ptr create_font(const litehtml::font_description &description, const litehtml::document *page, litehtml::font_metrics *metrics) override;
	void delete_font(litehtml::uint_ptr font) override { delete reinterpret_cast<Face *>(font); }
	litehtml::pixel_t text_width(const char *text, litehtml::uint_ptr font) override { return fonts_.width(text, face(font).size, face(font).bold); }
	void draw_text(litehtml::uint_ptr, const char *text, const litehtml::draw_text_opt &how) override;
	litehtml::pixel_t pt_to_px(float pt) const override { return pt * 96 / 72; }
	litehtml::pixel_t get_default_font_size() const override { return 16; }
	const char *get_default_font_name() const override { return "sans-serif"; }
	void draw_list_marker(litehtml::uint_ptr, const litehtml::list_marker &marker, const litehtml::clipping *clip) override;
	litehtml::uint_ptr load_image(const std::string &source, const std::string &base, bool) override;
	void get_image_size(litehtml::uint_ptr image, litehtml::size &size) override;
	void draw_image(litehtml::uint_ptr, const litehtml::background_layer &layer, litehtml::uint_ptr image, const litehtml::clipping *clip) override;
	void draw_solid_fill(litehtml::uint_ptr, const litehtml::background_layer &layer, const litehtml::web_color &color, const litehtml::clipping *clip) override;
	void draw_linear_gradient(litehtml::uint_ptr, const litehtml::background_layer &layer, const litehtml::background_layer::linear_gradient &shade,
		const litehtml::clipping *clip) override;
	void draw_radial_gradient(litehtml::uint_ptr, const litehtml::background_layer &layer, const litehtml::background_layer::radial_gradient &shade,
		const litehtml::clipping *clip) override;
	void draw_conic_gradient(litehtml::uint_ptr, const litehtml::background_layer &layer, const litehtml::background_layer::conic_gradient &shade,
		const litehtml::clipping *clip) override;
	void draw_borders(litehtml::uint_ptr, const litehtml::borders &borders, const litehtml::position &box, bool root, const litehtml::clipping *clip) override;
	void push_opacity(litehtml::uint_ptr, float opacity) override { opacities_.push_back(opacities_.back() * opacity); }
	void pop_opacity(litehtml::uint_ptr) override { opacities_.pop_back(); }
	void push_transform(litehtml::uint_ptr, const litehtml::transform_matrix &matrix) override;
	void pop_transform(litehtml::uint_ptr) override { moves_.pop_back(); }
	void draw_combobox_marker(litehtml::uint_ptr, const litehtml::position &box, const litehtml::web_color &color, const litehtml::clipping *clip) override;
	void draw_checkbox(litehtml::uint_ptr, const litehtml::position &box, bool checked, bool disabled, const litehtml::clipping *clip) override;
	void draw_radio(litehtml::uint_ptr, const litehtml::position &box, bool checked, bool disabled, const litehtml::clipping *clip) override;
	void draw_check(const litehtml::position &box, bool checked, bool disabled, bool round, const litehtml::clipping *clip);

	void set_caption(const char *caption) override;
	void set_base_url(const char *url) override { base_ = resolve(url, page_url_); }
	void link(const std::shared_ptr<litehtml::document> &, const litehtml::element::ptr &) override {}
	void on_anchor_click(const char *url, const litehtml::element::ptr &) override { wishes_.link = url; }
	void on_mouse_event(const litehtml::element::ptr &, litehtml::mouse_event) override {}
	void set_cursor(const char *cursor) override { over_link_ = std::string_view(cursor) == "pointer"; }
	void transform_text(std::string &text, litehtml::text_transform how) override;
	void import_css(std::string &text, const std::string &url, std::string &base) override;
	void get_viewport(litehtml::position &viewport) const override { viewport = { 0, 0, width_, height_ }; }
	litehtml::element::ptr create_element(const char *, const litehtml::string_map &, const std::shared_ptr<litehtml::document> &) override { return nullptr; }
	void get_media_features(litehtml::media_features &media) const override;
	void get_language(std::string &language, std::string &culture) const override;
	void on_focus_change(const litehtml::element::ptr &element, const char *, litehtml::control_type type, const litehtml::control_data &data) override;
	void on_change(const litehtml::element::ptr &, const char *, const litehtml::control_data &data) override;
	void on_submit(const litehtml::form_data &form) override { wishes_.form = form; }
	bool show_select_popup(const litehtml::element::ptr &, const char *, const litehtml::select_control_data &choices) override;

	const Fonts &fonts_;
	const std::string language_;
	const std::function<std::string(const std::string &)> get_css_;
	float width_ = 0, height_ = 0;
	std::string page_url_, base_, title_;
	std::map<std::string, ImagePointer> images_; // the keys are what litehtml knows them by
	Picture picture_;
	Rect part_; // of the page, that's being drawn
	std::vector<float> opacities_ = { 1 };
	std::vector<litehtml::pointF> moves_;
	Wishes wishes_;
	bool over_link_ = false;
	litehtml::control_type focus_ = litehtml::control_type::none;
	std::string focus_text_;
};

} // namespace browser
