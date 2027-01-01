// SPDX-License-Identifier: GPL-3.0-or-later
// Repeats a page's picture on the screen, through Dear ImGui.
#pragma once

#include <unordered_map>

#include "imgui.h"
#include "picture.h"

namespace browser {

class Painter {
public:
	// line is Fonts::Shape::line().
	Painter(ImFont *regular, ImFont *bold, float line) : fonts_{ regular, bold }, line_(line) {}
	~Painter();

	// Into area, with the page's (left, top) in its corner and each of the page's pixels taking scale of the screen's.
	void draw(ImDrawList &list, const Picture &picture, const Rect &area, float left, float top, float scale);
	// Once a frame, whatever was drawn. Lets go of the images no page has anymore.
	void end_frame();

private:
	struct Texture {
		std::weak_ptr<const Image> image;
		std::unique_ptr<ImTextureData> data;
	};
	ImTextureData *texture(const ImagePointer &image);

	ImFont *fonts_[2];
	float line_;
	std::unordered_map<const Image *, Texture> textures_;
	std::vector<std::unique_ptr<ImTextureData>> leaving_;
	size_t room_ = 0; // for pixels to be sent to the GPU in this frame
};

} // namespace browser
