// SPDX-License-Identifier: GPL-3.0-or-later
// Uses the browser as a person would, over a web made up here. With a folder, it draws the screens there as .tga files;
// with addresses after it, it opens those from the real web instead.
#include <chrono>
#include <cstdio>
#include <functional>
#include <map>
#include <thread>

#include "assets.h"
#include "browser.h"
#include "request.h"
#include "screen.h"

using namespace browser;

static int failures;
#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); \
			failures++; \
		} \
	} while (0)

// A red, green, blue and white square of 2 by 2, as a .bmp file.
static std::string small_image()
{
	std::string file = { 'B', 'M', 70, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0, 40, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0, 1, 0, 24, 0 };
	file.resize(54, '\0');
	const unsigned char pixels[] = { 255, 0, 0, 255, 255, 255, 0, 0, 0, 0, 255, 0, 255, 0, 0, 0 };
	return file.append(reinterpret_cast<const char *>(pixels), sizeof pixels);
}

static std::mutex asked_mutex;
static std::vector<std::string> asked;

class TestWeb final : public Web {
public:
	void fetch(const std::vector<Ask> &asks, const std::function<void(size_t, Answer)> &on_answer, const std::atomic<bool> &stop) override
	{
		static const std::map<std::string, std::pair<std::string, std::string>> PAGES = {
			{ "https://test.example/", { "text/html; charset=utf-8", R"html(<title>Página de teste</title><link rel="stylesheet" href="/style.css">
				<body><h1 id="top">Olá, mundo</h1><p>Um <b>texto</b> com <a href="/second?a=1&amp;b=2">um link</a> e <a href="#far">um salto</a>.</p>
				<img src="small.bmp" width="200" height="100"><div class="box">Caixa</div><ul><li>Um<li>Dois</ul>
				<form action="/find" method="get"><input type="text" name="q" value="gato"><input type="hidden" name="z" value="1&2">
				<select name="s"><option value="a">Primeiro<option value="b">Segundo</select><input type="submit" value="Ir"></form>
				<div style="height:3000px;background:linear-gradient(#fff,#36c)"></div><p id="far">Longe</p>)html" } },
			{ "https://test.example/style.css", { "text/css", ".box{background:#264;color:#fff;padding:12px;border-radius:8px;width:300px} h1{text-transform:uppercase}" } },
			{ "https://test.example/second?a=1&b=2", { "text/html", "<title>Second</title><p>Caf\xe9 in Latin-1</p>" } },
			{ "https://test.example/find?q=gato+preto&z=1%262&s=a", { "text/html", "<title>Found</title><p>ok" } },
			{ "https://test.example/plain.txt", { "text/plain", "a < b & c" } },
			{ "https://test.example/file.zip", { "application/zip", "PK" } },
			{ "https://test.example/small.bmp", { "image/bmp", small_image() } },
		};
		for (size_t i = 0; i < asks.size() && !stop; i++) {
			{
				const std::lock_guard lock(asked_mutex);
				asked.push_back(asks[i].url);
			}
			Answer answer;
			answer.url = asks[i].url;
			const auto page = PAGES.find(asks[i].url);
			if (page != PAGES.end()) {
				answer.status = 200;
				answer.type = page->second.first;
				answer.body = page->second.second;
			} else {
				answer.error = "Could not resolve host";
				answer.clock = asks[i].url.contains("clock");
			}
			on_answer(i, std::move(answer));
		}
	}
};

struct Session {
	Browser browser;
	Screen screen;
	float cursor_x = 640, cursor_y = 300;

	Session(ImageLoader::OpenWeb open_web, const std::string &file, int width)
		: browser({ "pt-BR", 0x3DD68C, file }, { assets::regular(), assets::bold() }, std::move(open_web)), screen{ width, width * 9 / 16 }
	{
	}

	bool frame(const Pad &pad = {}, bool draw = false)
	{
		ImGui::GetIO().DisplaySize = { static_cast<float>(screen.width), static_cast<float>(screen.height) };
		ImGui::GetIO().DeltaTime = 1 / 60.0f;
		ImGui::NewFrame();
		const bool staying = browser.update(pad, 1 / 60.0f);
		browser.draw(*ImGui::GetBackgroundDrawList(), static_cast<float>(screen.width), static_cast<float>(screen.height));
		ImGui::Render();
		screen.show(ImGui::GetDrawData(), draw);
		return staying;
	}
	bool until(const std::function<bool(const View &)> &done, int seconds = 10)
	{
		const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
		while (!done(browser.view())) {
			if (std::chrono::steady_clock::now() > end)
				return false;
			frame();
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
		}
		return true;
	}
	void settle(int milliseconds = 500)
	{
		const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
		(void)until([&](const View &) { return std::chrono::steady_clock::now() > end; });
	}
	void press(uint16_t buttons)
	{
		Pad pad;
		pad.held = buttons;
		frame(pad);
		frame();
	}
	void type(std::string_view text)
	{
		// The keys are found as a person finds them: by walking to each.
		Keyboard here;
		here.open("");
		for (const char c : text) {
			if (c == ' ') {
				press(BUTTON_Y);
				continue;
			}
			bool found = false;
			for (int layer = 0; layer < 2 && !found; layer++) {
				for (int row = 0; row < 4 && !found; row++) {
					for (int column = 0; column < 10 && !found; column++) {
						if (here.key(row, column) != std::string(1, c))
							continue;
						while (here.row() != row)
							press(BUTTON_DOWN), here.press(BUTTON_DOWN);
						while (here.column() != column)
							press(BUTTON_RIGHT), here.press(BUTTON_RIGHT);
						press(BUTTON_A);
						found = true;
					}
				}
				if (!found)
					press(BUTTON_RB), here.press(BUTTON_RB);
			}
			CHECK(found);
		}
	}
	void point(float x, float y)
	{
		// To a corner, and from it by known steps.
		Pad pad;
		pad.left_x = -1;
		pad.left_y = -1;
		for (int i = 0; i < 200; i++)
			frame(pad);
		for (float at = 4; at < x; at += 15 * pad.left_x * pad.left_x) {
			pad.left_x = std::min(1.0f, std::sqrt((x - at) / 15) + 0.02f);
			pad.left_y = 0;
			frame(pad);
		}
		for (float at = 62; at < y; at += 15 * pad.left_y * pad.left_y) {
			pad.left_x = 0;
			pad.left_y = std::min(1.0f, std::sqrt((y - at) / 15) + 0.02f);
			frame(pad);
		}
		frame();
	}
	// Somewhere in the first text that has this, which must be on the screen.
	bool click(const std::string &text, float top = 0)
	{
		const View &view = browser.view();
		for (const Paint &paint : view.picture->paints) {
			if (paint.kind != Paint::Kind::Text || std::string_view(view.picture->text).substr(paint.start, paint.length) != text)
				continue;
			point((paint.box.x + 3) * 1.25f, 60 + (paint.box.y - top + 5) * 1.25f);
			press(BUTTON_A);
			return true;
		}
		return false;
	}
	bool shows(const std::string &text)
	{
		const View &view = browser.view();
		if (!view.picture)
			return false;
		return std::any_of(view.picture->paints.begin(), view.picture->paints.end(), [&](const Paint &paint) {
			return paint.kind == Paint::Kind::Text && std::string_view(view.picture->text).substr(paint.start, paint.length) == text;
		});
	}
	void save(const std::string &folder, const std::string &name)
	{
		if (folder.empty())
			return;
		frame({}, true);
		CHECK(screen.save(folder + "/" + name + ".tga"));
	}
};

static const auto TEST_WEB = [] { return std::make_unique<TestWeb>(); };

static void test_addresses()
{
	CHECK(address_for("") == "");
	CHECK(address_for("  example.com ") == "https://example.com");
	CHECK(address_for("http://Example.com/a") == "http://Example.com/a");
	CHECK(address_for("gato preto") == "https://lite.duckduckgo.com/lite/?q=gato+preto");
	CHECK(address_for("ação") == "https://lite.duckduckgo.com/lite/?q=a%C3%A7%C3%A3o");
	const Request request = parse_request("xtreme360=1\nback=hdd:\\x.xex\nlanguage=pt-BR\naccent=FF0080\n");
	CHECK(request.back == "hdd:\\x.xex" && request.language == "pt-BR" && request.accent == 0xFF0080);
	CHECK(parse_request("accent=zz\nbroken").accent == 0x3DD68C);
}

static void test_images()
{
	const ImagePointer image = decode_image(small_image());
	CHECK(image && image->columns == 2 && image->pixels.size() == 4 && image->pixels[0] == 0xFFFF0000 && image->pixels[2] == 0xFF0000FF);
	CHECK(!decode_image("not an image") && !decode_image(""));
	CHECK(!decode_image(small_image().substr(0, 20)));
}

static void test_use(const std::string &folder, const std::string &file)
{
	(void)remove(file.c_str());
	Session session(TEST_WEB, file, 1280);
	CHECK(session.until([](const View &view) { return view.visit && !view.loading; }));
	CHECK(session.shows("Wikipedia"));
	session.settle(200);
	session.save(folder, "home");

	// An address by the keyboard.
	session.press(BUTTON_X);
	session.type("test.example");
	session.save(folder, "keyboard");
	session.press(BUTTON_START);
	CHECK(session.until([](const View &view) { return view.url == "https://test.example" && !view.loading; }));
	session.browser.go("https://test.example/");
	CHECK(session.until([](const View &view) { return view.title == "Página de teste" && !view.loading; }));
	CHECK(session.shows("OLÁ,"));
	session.settle();
	const auto &paints = session.browser.view().picture->paints;
	CHECK(std::any_of(paints.begin(), paints.end(), [](const Paint &paint) { return paint.kind == Paint::Kind::Image && paint.box.width == 200; }));
	session.save(folder, "page");

	// A jump within the page, and back up.
	CHECK(session.click("salto"));
	CHECK(session.until([&](const View &) { return session.shows("Longe"); }));
	session.settle(300);
	session.save(folder, "jump");
	for (int i = 0; i < 8; i++)
		session.press(BUTTON_LEFT);
	session.settle(700);

	// A choice and a form.
	CHECK(session.click("Primeiro"));
	session.settle(300);
	session.save(folder, "options");
	session.press(BUTTON_A);
	session.settle(300);
	CHECK(session.click("gato"));
	session.settle(300);
	session.type(" preto");
	session.press(BUTTON_START);
	CHECK(session.until([](const View &view) { return view.title == "Found"; }));

	// Back, a link, and its letters in another encoding.
	session.press(BUTTON_B);
	CHECK(session.until([](const View &view) { return view.title == "Página de teste" && !view.loading; }));
	session.settle(300);
	CHECK(session.click("link"));
	CHECK(session.until([](const View &view) { return view.title == "Second" && !view.loading; }));
	CHECK(session.shows("Café"));
	session.press(BUTTON_Y);
	session.settle(200);
	Favorites kept(file, true);
	kept.load();
	CHECK(kept.has("https://test.example/second?a=1&b=2") && kept.all().size() == 4);

	for (const char *const plain : { "https://test.example/plain.txt", "https://test.example/file.zip", "https://clock.example/", "https://test.example/small.bmp" }) {
		const uint32_t visit = session.browser.view().visit;
		session.browser.go(plain);
		CHECK(session.until([&](const View &view) { return view.visit != visit && !view.loading; }));
		CHECK(session.browser.view().url == plain);
	}
	session.settle(300);
	Pad zoom;
	zoom.right_trigger = 1;
	session.frame(zoom);
	session.settle(200);
	Pad back;
	back.held = BUTTON_BACK;
	CHECK(!session.frame(back));
}

int main(int argc, char **argv)
{
	const std::string folder = argc > 1 ? argv[1] : "";
	ImGui::CreateContext();
	ImGui::GetIO().IniFilename = nullptr;
	ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
	if (argc > 2) {
		Session session([] { return open_web(assets::authorities()); }, folder + "/favorites.txt", 1920);
		for (int i = 2; i < argc; i++) {
			const uint32_t visit = session.browser.view().visit;
			session.browser.go(address_for(argv[i]));
			const auto began = std::chrono::steady_clock::now();
			const bool opened = session.until([&](const View &view) { return view.visit != visit && !view.loading; }, 40);
			session.settle(3000);
			const View &view = session.browser.view();
			printf("%s: %s, \"%s\", %.0f high, %zu paints, %.1f s\n", argv[i], opened ? "open" : "NOT OPEN", view.title.c_str(), static_cast<double>(view.height),
				view.picture ? view.picture->paints.size() : 0, std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count() - 3);
			session.save(folder, "site-" + std::to_string(i - 1));
		}
		return 0;
	}
	test_addresses();
	test_images();
	test_use(folder, (folder.empty() ? "." : folder) + "/test-favorites.txt");
	printf(failures ? "%d failed\n" : "all passed\n", failures);
	return failures != 0;
}
