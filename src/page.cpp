// SPDX-License-Identifier: GPL-3.0-or-later
#include "page.h"

#include <algorithm>
#include <chrono>
#include <new>

#include <litehtml/url.h>

namespace browser {

using namespace litehtml;

namespace {

constexpr size_t STACK = 8 << 20;
constexpr size_t PAGE_MAX = 4 << 20, STYLE_MAX = 1 << 20, STYLES_MAX = 24, IMAGES_MAX = 200;
// How long images may gather before the page is laid out again with them.
constexpr auto GATHER = std::chrono::milliseconds(250);
constexpr char SEARCH[] = "https://lite.duckduckgo.com/lite/?q=";

const auto IGNORE = [](const position &) {};

char small(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

std::string small(std::string_view text)
{
	std::string made(text);
	std::transform(made.begin(), made.end(), made.begin(), [](char c) { return small(c); });
	return made;
}

std::string escape(std::string_view text)
{
	std::string made;
	for (const char c : text)
		made += c == '<' ? std::string("&lt;") : c == '&' ? std::string("&amp;") : std::string(1, c);
	return made;
}

// The value of a tag's attribute, in a page that isn't parsed yet.
std::string attribute(std::string_view tag, const std::string &name)
{
	const size_t at = small(tag).find(name + "=");
	if (at == std::string::npos)
		return {};
	std::string_view rest = tag.substr(at + name.size() + 1);
	const char quote = rest.empty() ? ' ' : rest.front();
	if (quote == '"' || quote == '\'')
		rest.remove_prefix(1);
	return std::string(rest.substr(0, rest.find_first_of(quote == '"' ? "\"" : quote == '\'' ? "'" : " \t\r\n>")));
}

// For a page that doesn't say: the old ones that aren't in UTF-8 are nearly all in this.
encoding guess(std::string_view text)
{
	while (!text.empty()) {
		if (take_character(text) == 0xFFFD)
			return encoding::windows_1252;
	}
	return encoding::utf_8;
}

bool takes_text(control_type type)
{
	return type == control_type::text || type == control_type::number || type == control_type::password || type == control_type::search
		|| type == control_type::textarea;
}

} // namespace

std::string encode_query(std::string_view text)
{
	constexpr char DIGITS[] = "0123456789ABCDEF";
	std::string made;
	for (const char c : text) {
		const auto byte = static_cast<uint8_t>(c);
		if (isalnum(byte) || c == '-' || c == '_' || c == '.' || c == '~')
			made += c;
		else if (c == ' ')
			made += '+';
		else
			made += { '%', DIGITS[byte >> 4], DIGITS[byte & 15] };
	}
	return made;
}

std::string address_for(const std::string &typed)
{
	const size_t start = typed.find_first_not_of(' ');
	if (start == std::string::npos)
		return {};
	const std::string text = typed.substr(start, typed.find_last_not_of(' ') + 1 - start);
	if (small(text).starts_with("http://") || small(text).starts_with("https://"))
		return text;
	const size_t dot = text.find('.');
	if (text.contains(' ') || dot == std::string::npos || dot == 0 || dot + 1 == text.size())
		return SEARCH + encode_query(text);
	return "https://" + text;
}

Page::Page(const Fonts &fonts, Host host, float width, float height)
	: host_(std::move(host)), web_(host_.open_web()), container_(fonts, host_.language, [this](const std::string &url) { return get_css(url); }),
	  width_(width), height_(height)
{
	images_ = std::make_unique<ImageLoader>(host_.open_web, [this](const std::string &url, ImagePointer image) {
		const std::lock_guard lock(mutex_);
		arrived_.push_back({ url, std::move(image) });
		wake_.notify_one();
	}, host_.on_image_thread);
	// Pages nest deeply, and so do the functions that lay them out.
	pthread_attr_t attributes;
	pthread_attr_init(&attributes);
	pthread_attr_setstacksize(&attributes, STACK);
	const auto body = [](void *page) -> void * {
		static_cast<Page *>(page)->run();
		return nullptr;
	};
	if (pthread_create(&thread_, &attributes, body, this))
		throw std::bad_alloc();
	pthread_attr_destroy(&attributes);
}

Page::~Page()
{
	{
		const std::lock_guard lock(mutex_);
		ending_ = stop_ = true;
	}
	wake_.notify_one();
	pthread_join(thread_, nullptr);
	// Only now, as the page's thread asks it for pictures until the end.
	images_.reset();
}

// From the screen's thread

void Page::post(Event event, bool interrupts)
{
	{
		const std::lock_guard lock(mutex_);
		if (interrupts)
			stop_ = true;
		events_.push_back(std::move(event));
	}
	wake_.notify_one();
}

void Page::open(Address address)
{
	post([this, address = std::move(address)] { load(address); }, true);
}

void Page::stop()
{
	stop_ = true;
	images_->load({});
}

void Page::click(float x, float y)
{
	post([this, x, y] {
		if (!document_)
			return;
		document_->on_mouse_over(x, y, x, y, IGNORE);
		const element::ptr before = document_->get_focused_element();
		document_->on_lbutton_down(x, y, x, y, IGNORE);
		document_->on_lbutton_up(x, y, x, y, IGNORE);
		const element::ptr now = document_->get_focused_element();
		if (now && takes_text(container_.focus()) && (now != before || document_->get_over_element() == now)) {
			change([&](View &view) {
				view.field = Field{ container_.focus_text(), container_.focus() == control_type::password };
				view.options.clear();
				view.asked++;
			});
		}
		after_use();
	});
}

void Page::hover(float x, float y)
{
	{
		const std::lock_guard lock(mutex_);
		hover_ = pointF{ x, y };
	}
	wake_.notify_one();
}

void Page::look(float top)
{
	{
		const std::lock_guard lock(mutex_);
		look_ = top;
	}
	wake_.notify_one();
}

void Page::resize(float width, float height)
{
	post([this, width, height] {
		width_ = width;
		height_ = height;
		container_.resize(width, height);
		if (document_) {
			document_->media_changed();
			lay_out();
		}
	});
}

void Page::type(std::string text, bool send)
{
	post([this, text = std::move(text), send] {
		if (!document_ || !document_->get_focused_element())
			return;
		document_->update_focused(text_control_data{ text, text.size(), text.size(), text.size(), false }, IGNORE);
		if (send)
			document_->submit_focused_form(IGNORE);
		after_use();
	});
}

void Page::choose(int index)
{
	post([this, index] {
		if (!document_ || !choices_)
			return;
		for (select_group_data &group : choices_->groups) {
			for (select_option_data &option : group.options)
				option.selected = choices_->multiple && option.index != index ? option.selected : option.index == index;
		}
		document_->update_focused(*choices_, IGNORE);
		after_use();
	});
}

bool Page::take_view(View &view)
{
	const std::unique_lock lock(mutex_, std::try_to_lock);
	if (!lock || !changed_)
		return false;
	view = view_;
	view_.jump.reset();
	changed_ = false;
	return true;
}

// On the page's thread

void Page::change(const std::function<void(View &)> &how)
{
	const std::lock_guard lock(mutex_);
	how(view_);
	changed_ = true;
}

void Page::run()
{
	if (host_.on_page_thread)
		host_.on_page_thread();
	std::unique_lock lock(mutex_);
	while (true) {
		wake_.wait(lock, [this] { return ending_ || !events_.empty() || look_ || hover_ || !arrived_.empty(); });
		if (ending_)
			return;
		if (!events_.empty()) {
			const Event event = std::move(events_.front());
			events_.pop_front();
			lock.unlock();
			event();
		} else if (const auto hover = std::exchange(hover_, {})) {
			lock.unlock();
			if (document_ && document_->on_mouse_over(hover->x, hover->y, hover->x, hover->y, IGNORE))
				draw();
			if (container_.over_link() != view_.over_link)
				change([&](View &view) { view.over_link = container_.over_link(); });
		} else if (const auto look = std::exchange(look_, {})) {
			lock.unlock();
			top_ = *look;
			// Made again once the screen nears the end of what there is.
			const PicturePointer picture = view_.picture;
			const float margin = height_ / 2;
			if (picture && ((top_ - margin < picture->top && picture->top > 0) || (top_ + height_ + margin > picture->bottom && picture->bottom < view_.height)))
				draw();
		} else {
			wake_.wait_for(lock, GATHER, [this] { return ending_ || !events_.empty() || look_; });
			lock.unlock();
			place_images();
		}
		lock.lock();
	}
}

void Page::load(const Address &address)
{
	images_->load({});
	stop_ = false;
	change([](View &view) { view.loading = true; });
	if (address.url.empty()) {
		show("", host_.home(), encoding::utf_8, address.request);
	} else {
		Answer answer;
		web_->fetch({ { address.url, PAGE_MAX, address.post, address.body } }, [&](size_t, Answer &&came) { answer = std::move(came); }, stop_);
		if (stop_ && !answer.status)
			return change([](View &view) { view.loading = false; });
		const std::string type = small(answer.type);
		const size_t charset = type.find("charset=");
		const encoding told = charset == std::string::npos ? encoding::null : get_encoding(type.substr(charset + 8, type.find_first_of("; \"", charset + 8) - charset - 8));
		if (!answer.status || (answer.status >= 400 && answer.body.empty()))
			show(answer.url.empty() ? address.url : answer.url, host_.problem(answer), encoding::utf_8, address.request);
		else if (type.starts_with("image/"))
			show(answer.url, "<body style='margin:0;text-align:center;background:#222'><img src='" + answer.url + "' style='max-width:100%'>", encoding::utf_8, address.request);
		else if (type.empty() || type.contains("html") || type.contains("xml"))
			show(answer.url, std::move(answer.body), told, address.request);
		else if (type.starts_with("text/") || type.contains("json"))
			show(answer.url, "<pre style='white-space:pre-wrap'>" + escape(answer.body), told, address.request);
		else {
			answer.error = "type";
			show(answer.url, host_.problem(answer), encoding::utf_8, address.request);
		}
	}
	change([](View &view) { view.loading = false; });
}

void Page::show(const std::string &url, std::string html, encoding encoding, uint32_t request)
{
	document_.reset();
	styles_.clear();
	images_known_ = 0;
	url_ = url;
	top_ = 0;
	container_.reset(url, width_, height_);
	{
		const std::lock_guard lock(mutex_);
		arrived_.clear();
		look_.reset();
		hover_.reset();
	}
	bring_styles(html);
	const bool told = encoding != encoding::null;
	document_ = document::createFromString(estring(html, told ? encoding : guess(html), told ? confidence::certain : confidence::tentative), &container_);
	html.clear();
	document_->render(width_);
	const PicturePointer picture = make_picture();
	change([&](View &view) {
		const uint32_t asked = view.asked, visit = view.visit;
		view = {};
		view.url = url_;
		view.title = container_.title();
		view.loading = true;
		view.visit = visit + 1;
		view.asked = asked;
		view.request = request;
		view.picture = picture;
		view.height = document_->height().value();
	});
	const size_t hash = url.find('#');
	if (hash != std::string::npos)
		follow(url.substr(hash));
	bring_images();
}

// All the styles the page names, together: litehtml asks for them one by one.
void Page::bring_styles(const std::string &html)
{
	std::vector<Ask> asks;
	const std::string text = small(html);
	for (size_t at = 0; (at = text.find("<link", at)) != std::string::npos && asks.size() < STYLES_MAX; at++) {
		const std::string_view tag = std::string_view(html).substr(at, text.find('>', at) - at);
		const std::string href = attribute(tag, "href");
		if (small(attribute(tag, "rel")) == "stylesheet" && !href.empty()) {
			const std::string url = container_.resolve(href);
			if (url.starts_with("http"))
				asks.push_back({ url, STYLE_MAX });
		}
	}
	web_->fetch(asks, [&](size_t i, Answer answer) { styles_[asks[i].url] = answer.status == 200 ? std::move(answer.body) : std::string(); }, stop_);
}

std::string Page::get_css(const std::string &url)
{
	const auto found = styles_.find(url);
	if (found != styles_.end())
		return found->second;
	std::string &style = styles_[url];
	if (styles_.size() <= STYLES_MAX && url.starts_with("http"))
		web_->fetch({ { url, STYLE_MAX } }, [&](size_t, Answer answer) { style = answer.status == 200 ? std::move(answer.body) : std::string(); }, stop_);
	return style;
}

void Page::bring_images()
{
	auto &images = container_.images();
	if (images.size() == images_known_)
		return;
	images_known_ = images.size();
	std::vector<std::string> urls;
	for (const auto &[url, image] : images) {
		if (!image && urls.size() < IMAGES_MAX)
			urls.push_back(url);
	}
	images_->load(std::move(urls));
}

void Page::place_images()
{
	std::vector<Arrived> arrived;
	{
		const std::lock_guard lock(mutex_);
		arrived.swap(arrived_);
	}
	bool used = false;
	for (Arrived &one : arrived) {
		const auto found = container_.images().find(one.url);
		if (found != container_.images().end() && !found->second) {
			found->second = std::move(one.image);
			used = true;
		}
	}
	if (used && document_) {
		document_->invalidate_layout_cache();
		lay_out();
	}
}

void Page::lay_out()
{
	document_->render(width_);
	draw();
	bring_images();
}

PicturePointer Page::make_picture()
{
	const float height = document_->height().value();
	const float top = std::max(0.0f, top_ - height_), bottom = std::max(std::min(height, top_ + 2 * height_), height_);
	return std::make_shared<const Picture>(container_.draw(*document_, top, bottom));
}

void Page::draw()
{
	const PicturePointer picture = make_picture();
	change([&](View &view) {
		view.picture = picture;
		view.height = document_->height().value();
	});
}

// What the page wanted from being used.
void Page::after_use()
{
	lay_out();
	const Wishes wishes = container_.take_wishes();
	if (wishes.choices) {
		choices_ = wishes.choices;
		change([&](View &view) {
			view.field.reset();
			view.options.clear();
			for (const select_group_data &group : choices_->groups) {
				for (const select_option_data &option : group.options) {
					if (!option.disabled && !group.disabled)
						view.options.push_back({ option.label, option.index, option.selected });
				}
			}
			view.asked++;
		});
	}
	if (wishes.form)
		submit(*wishes.form);
	else if (!wishes.link.empty())
		follow(wishes.link);
}

void Page::follow(const std::string &link)
{
	const std::string whole = link.starts_with("#") ? url_.substr(0, url_.find('#')) + link : container_.resolve(link);
	const size_t hash = whole.find('#');
	if (hash != std::string::npos && whole.substr(0, hash) == url_.substr(0, url_.find('#'))) {
		const std::string name = url::decode(whole.substr(hash + 1));
		if (name.find_first_of("\"\\") != std::string::npos)
			return;
		element::ptr target;
		if (!name.empty()) {
			target = document_->root()->select_one("[id=\"" + name + "\"]");
			if (!target)
				target = document_->root()->select_one("a[name=\"" + name + "\"]");
		}
		if (target || name.empty() || name == "top")
			change([&](View &view) { view.jump = target ? target->get_placement().y.value() : 0; });
		return;
	}
	if (whole.starts_with("http"))
		load({ whole });
}

void Page::submit(const form_data &form)
{
	std::string query;
	for (const form_field &field : form.fields)
		query += (query.empty() ? "" : "&") + encode_query(field.name) + "=" + encode_query(field.value);
	std::string url = form.action.empty() ? url_ : container_.resolve(form.action);
	url = url.substr(0, url.find('#'));
	if (!url.starts_with("http"))
		return;
	if (small(form.method) == "post")
		load({ url, true, query });
	else
		load({ url.substr(0, url.find('?')) + "?" + query });
}

} // namespace browser
