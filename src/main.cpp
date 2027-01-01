// SPDX-License-Identifier: GPL-3.0-or-later
// The browser on the console: its screen and its controllers. Xtreme360 opens it, and it goes back there.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>

#include "assets.h"
#include "backends/imgui_impl_xsdk.h"
#include "browser.h"
#include "request.h"
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/net.h"
#include "xsdk/present.h"
#include "xsdk/texture.h"
#include "xsdk/thread.h"
#include "xsdk/xam.h"

namespace {

using Clock = std::chrono::steady_clock;

// The drawing stays on the first hardware thread, and these go on the other cores.
constexpr uint32_t PAGE_THREAD = 2, IMAGE_THREAD = 4;
constexpr uint32_t STALL_MS = 5000;

browser::Pad read_pad()
{
	constexpr float REST = 0.24f;
	// What's left of a stick's way once it's past where a worn one rests.
	const auto stick = [](int16_t value) {
		const float way = std::clamp(static_cast<float>(value) / 32767, -1.0f, 1.0f);
		return std::abs(way) < REST ? 0 : (way - std::copysign(REST, way)) / (1 - REST);
	};
	browser::Pad pad;
	for (uint32_t port = 0; port < 4; port++) {
		INPUT_STATE state = {};
		if (XamInputGetState(port, 0, &state) != ERROR_SUCCESS)
			continue;
		const INPUT_GAMEPAD &from = state.gamepad;
		browser::Pad read;
		read.held = from.buttons;
		read.left_x = stick(from.thumb_lx);
		read.left_y = -stick(from.thumb_ly);
		read.right_y = -stick(from.thumb_ry);
		read.left_trigger = static_cast<float>(from.left_trigger) / 255;
		read.right_trigger = static_cast<float>(from.right_trigger) / 255;
		if (read.held || read.left_x != 0 || read.left_y != 0 || read.right_y != 0 || read.left_trigger > 0.1f || read.right_trigger > 0.1f)
			pad = read;
	}
	return pad;
}

#ifdef BROWSER_DEV
// With addresses in test.txt, one on each line, opens each by itself, scrolls it, and keeps a picture of it.
class Script {
public:
	Script()
	{
		char line[512];
		if (FILE *const file = fopen("game:/test.txt", "r")) {
			while (fgets(line, sizeof line, file)) {
				line[strcspn(line, "\r\n")] = '\0';
				if (line[0])
					addresses_.push_back(line);
			}
			fclose(file);
		}
	}
	bool running() const { return !addresses_.empty(); }

	// The name of a picture to take, if it's time for one.
	const char *step(browser::Browser &browser, browser::Pad &pad)
	{
		const browser::View &view = browser.view();
		frames_++;
		if (!view.visit)
			return nullptr;
		if (!opening_) {
			// "leave" ends it there, and "wait" 4 seconds later, as someone who opened nothing would.
			if (next_ == addresses_.size() || addresses_[next_] == "leave" || (addresses_[next_] == "wait" && frames_ > 60 * 4)) {
				pad.held = BUTTON_LEAVE;
				return nullptr;
			}
			if (addresses_[next_] == "wait")
				return nullptr;
			visit_ = view.visit;
			browser.go(browser::address_for(addresses_[next_++]));
			opening_ = true;
			frames_ = 0;
			began_ = Clock::now();
			return nullptr;
		}
		if (!opened_) {
			if (view.visit == visit_ && frames_ < 60 * 45)
				return nullptr;
			opened_ = true;
			frames_ = 0;
			xsdk_log_write("browser: %s: \"%s\" in %.1f s, %.0f high, %u paints", addresses_[next_ - 1].c_str(), view.title.c_str(),
				std::chrono::duration<double>(Clock::now() - began_).count(), static_cast<double>(view.height),
				static_cast<unsigned>(view.picture ? view.picture->paints.size() : 0));
		}
		constexpr uint32_t LOOK = 60 * 6, SCROLL = 60 * 10;
		if (frames_ > LOOK)
			pad.right_y = 0.8f;
		if (frames_ == SCROLL)
			opening_ = opened_ = false;
		snprintf(name_, sizeof name_, "browser-%u.tga", static_cast<unsigned>(next_));
		return frames_ == LOOK ? name_ : nullptr;
	}

private:
	static constexpr uint16_t BUTTON_LEAVE = browser::BUTTON_BACK;
	std::vector<std::string> addresses_;
	size_t next_ = 0;
	bool opening_ = false, opened_ = false;
	uint32_t frames_ = 0, visit_ = 0;
	Clock::time_point began_;
	char name_[32] = "";
};

void shoot(const char *name, uint32_t address, uint32_t width, uint32_t height)
{
	XsdkTexture frame;
	FILE *const file = fopen((std::string("game:/") + name).c_str(), "wb");
	if (!file || !NT_SUCCESS(xsdk_gpu_wait(xsdk_gpu_fence(), STALL_MS)) || !NT_SUCCESS(xsdk_texture_init(&frame, XSDK_FORMAT_A8R8G8B8, width, height, 1, true)))
		return;
	xsdk_texture_attach(&frame, xsdk_present_pixels(address));
	std::vector<uint8_t> row(size_t{ width } * 4);
	const uint8_t header[18] = { 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, static_cast<uint8_t>(width), static_cast<uint8_t>(width >> 8),
		static_cast<uint8_t>(height), static_cast<uint8_t>(height >> 8), 32, 0x28 };
	fwrite(header, 1, sizeof header, file);
	for (uint32_t y = 0; y < height; y++) {
		xsdk_texture_download_rows(&frame, 0, y, 1, row.data(), width * 4);
		fwrite(row.data(), 1, row.size(), file);
	}
	fclose(file);
}
#endif

void browse(const browser::Request &request)
{
	uint32_t width = 0, height = 0;
	if (!NT_SUCCESS(xsdk_present_open(XSDK_DISPLAY_1080P, 2, 1, &width, &height)))
		return;
	const HANDLE system_events = XamNotifyCreateListener(1, 0);
	browser::Browser browser({ request.language, request.accent, "game:/user-favorites.txt" }, { browser::assets::regular(), browser::assets::bold() },
		[] { return browser::open_web(browser::assets::authorities()); }, [] { (void)xsdk_thread_move(PAGE_THREAD); },
		[] { (void)xsdk_thread_move(IMAGE_THREAD); });
#ifdef BROWSER_DEV
	Script script;
#endif
	bool staying = true, system_menu = false;
	uint32_t frames = 0, slow = 0;
	float total = 0, worst = 0;
	Clock::time_point last = Clock::now();
	// Ending with the Xbox menu open freezes the console.
	while (staying || system_menu) {
		constexpr uint32_t XN_SYS_UI = 9;
		uint32_t id = 0, open = 0;
		while (system_events && XNotifyGetNext(system_events, 0, &id, &open)) {
			if (id == XN_SYS_UI)
				system_menu = open;
		}
		uint32_t address;
		while (!NT_SUCCESS(xsdk_present_begin(&address, STALL_MS)))
			;
		const Clock::time_point began = Clock::now();
		const float seconds = std::min(0.1f, std::chrono::duration<float>(began - last).count());
		last = began;
		browser::Pad pad = system_menu ? browser::Pad{} : read_pad();
#ifdef BROWSER_DEV
		const char *const shot = script.running() ? script.step(browser, pad) : nullptr;
#endif
		staying = browser.update(pad, seconds) && staying;
		ImGui_ImplXsdk_NewFrame(width, height);
		ImGui::NewFrame();
		browser.draw(*ImGui::GetBackgroundDrawList(), static_cast<float>(width), static_cast<float>(height));
		ImGui::Render();
		// Only color, which is all that fits at 1920x1080.
		xsdk_gpu_set_resolve_clears(true, false);
		xsdk_gpu_set_target_at(width, height, 0, 0);
		ImGui_ImplXsdk_RenderDrawData(ImGui::GetDrawData());
		xsdk_gpu_resolve(address, width, height, 0xFF000000);
		const float took = std::chrono::duration<float, std::milli>(Clock::now() - began).count();
		total += took;
		worst = std::max(worst, took);
		slow += took > 16;
		frames++;
		xsdk_present_end();
#ifdef BROWSER_DEV
		if (shot)
			shoot(shot, address, width, height);
#endif
	}
	xsdk_log_write("browser: %u frames, %.2f ms each, %.2f the longest, %u over 16 ms", static_cast<unsigned>(frames),
		static_cast<double>(frames ? total / static_cast<float>(frames) : 0), static_cast<double>(worst), static_cast<unsigned>(slow));
}

} // namespace

int main()
{
	char data[XSDK_LAUNCH_DATA_MAX_BYTES + 1] = {};
	const size_t size = std::min(xsdk_launch_data(data, sizeof data - 1), sizeof data - 1);
	browser::Request request = browser::parse_request({ data, size });
	if (request.back.empty())
		request.back = "\\Device\\Flash\\dash.xex";
	if (!NT_SUCCESS(xsdk_gpu_open()))
		return 1;
	ImGui::CreateContext();
	ImGui::GetIO().IniFilename = nullptr;
	xsdk_gpu_set_depth_clear(1.0f, 0);
	if (ImGui_ImplXsdk_Init())
		browse(request);
	xsdk_log_write("browser: closed");
	(void)xsdk_launch(request.back.c_str(), "", 0);
	return 1;
}
