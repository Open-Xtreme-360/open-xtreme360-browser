// SPDX-License-Identifier: GPL-3.0-or-later
// A page, loaded, laid out and drawn into pictures on a thread of its own: no frame of the screen waits for it.
#pragma once

#include <deque>

#include <pthread.h>

#include "container.h"
#include "images.h"

namespace browser {

// What a page is asked for with. An empty url is the home page.
struct Address {
	std::string url;
	bool post = false;
	std::string body = {};
	uint32_t request = 0; // comes back in the View, and is 0 when it's the page that opens another
};

// What the address bar takes: an address with or without its https://, or words to search for.
std::string address_for(const std::string &typed);
std::string encode_query(std::string_view text);

struct Field {
	std::string text;
	bool secret = false; // a password
};

struct Option {
	std::string label;
	int index;
	bool chosen;
};

struct View {
	std::string url, title;
	bool loading = false;
	uint32_t visit = 0;   // goes up with each page that opens
	uint32_t request = 0; // the one that opened it
	float height = 0;
	PicturePointer picture;
	bool over_link = false;
	// Set when the page asks for them, each with a number of its own, so that one that's been answered isn't asked again.
	uint32_t asked = 0;
	std::optional<Field> field;
	std::vector<Option> options;
	std::optional<float> jump; // to this height, as a link within the page does
};

class Page {
public:
	struct Host {
		ImageLoader::OpenWeb open_web;
		std::function<std::string()> home;                   // the home page's HTML
		std::function<std::string(const Answer &)> problem; // the HTML for a page that didn't open
		std::function<void()> on_page_thread, on_image_thread; // at each thread's beginning
		std::string language;
	};
	Page(const Fonts &fonts, Host host, float width, float height);
	~Page();

	void open(Address address);
	void stop();
	void click(float x, float y);
	void hover(float x, float y);
	void look(float top); // where the screen is scrolled to
	void resize(float width, float height);
	void type(std::string text, bool send);
	void choose(int index);
	void later(std::function<void()> work) { post(std::move(work)); } // on the page's thread

	// True if it changed since this was last called.
	bool take_view(View &view);

private:
	struct Arrived {
		std::string url;
		ImagePointer image;
	};
	using Event = std::function<void()>;

	void post(Event event, bool interrupts = false);
	void run();
	void load(const Address &address);
	void show(const std::string &url, std::string html, litehtml::encoding encoding, uint32_t request);
	void bring_styles(const std::string &html);
	std::string get_css(const std::string &url);
	void bring_images();
	void place_images();
	void after_use();
	void follow(const std::string &link);
	void submit(const litehtml::form_data &form);
	void lay_out();
	PicturePointer make_picture(); // of the part around where the screen is
	void draw();
	void change(const std::function<void(View &)> &how);

	const Host host_;
	std::unique_ptr<Web> web_;
	Container container_;
	litehtml::document::ptr document_;
	std::string url_;
	std::map<std::string, std::string> styles_;
	size_t images_known_ = 0;
	std::optional<litehtml::select_control_data> choices_;
	float width_, height_, top_ = 0;

	mutable std::mutex mutex_;
	std::condition_variable wake_;
	std::deque<Event> events_;
	std::vector<Arrived> arrived_;
	std::optional<float> look_; // only the newest of these two matters
	std::optional<litehtml::pointF> hover_;
	View view_;
	bool changed_ = false, ending_ = false;
	std::atomic<bool> stop_ = false; // what's being brought for the page itself

	std::unique_ptr<ImageLoader> images_;
	pthread_t thread_ = {};
};

} // namespace browser
