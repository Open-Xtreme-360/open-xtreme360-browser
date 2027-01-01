// SPDX-License-Identifier: GPL-3.0-or-later
#include "painter.h"

#include <algorithm>
#include <cmath>

#include "imgui_internal.h"

namespace browser {
namespace {

// More than these in a frame and it would be late. An image larger than that goes alone.
constexpr size_t PIXELS_A_FRAME = 128 * 1024;

ImU32 color(uint32_t argb) { return IM_COL32(argb >> 16 & 0xFF, argb >> 8 & 0xFF, argb & 0xFF, argb >> 24); }
bool inside(const Rect &a, const Rect &b) { return a.x >= b.x && a.y >= b.y && a.right() <= b.right() && a.bottom() <= b.bottom(); }

} // namespace

Painter::~Painter()
{
	for (auto &[image, texture] : textures_)
		ImGui::UnregisterUserTexture(texture.data.get());
	for (auto &data : leaving_)
		ImGui::UnregisterUserTexture(data.get());
}

ImTextureData *Painter::texture(const ImagePointer &image)
{
	const auto found = textures_.find(image.get());
	if (found != textures_.end() && found->second.image.lock() == image)
		return found->second.data.get();
	if (found != textures_.end() || !room_)
		return nullptr;
	room_ -= std::min(room_, image->pixels.size());
	auto data = std::make_unique<ImTextureData>();
	data->Create(ImTextureFormat_RGBA32, image->columns, image->rows);
	auto *const pixels = static_cast<ImU32 *>(data->GetPixels());
	std::transform(image->pixels.begin(), image->pixels.end(), pixels, color);
	data->UseColors = true;
	ImGui::RegisterUserTexture(data.get());
	return textures_.emplace(image.get(), Texture{ image, std::move(data) }).first->second.data.get();
}

void Painter::end_frame()
{
	room_ = PIXELS_A_FRAME;
	for (auto at = textures_.begin(); at != textures_.end();) {
		ImTextureData &data = *at->second.data;
		if (data.Status == ImTextureStatus_OK && data.Pixels)
			data.DestroyPixels(); // the GPU has its own
		if (at->second.image.expired() && data.Status == ImTextureStatus_OK) {
			data.WantDestroyNextFrame = true;
			leaving_.push_back(std::move(at->second.data));
			at = textures_.erase(at);
		} else {
			++at;
		}
	}
	std::erase_if(leaving_, [](const auto &data) {
		if (data->Status != ImTextureStatus_Destroyed)
			return false;
		ImGui::UnregisterUserTexture(data.get());
		return true;
	});
}

void Painter::draw(ImDrawList &list, const Picture &picture, const Rect &area, float left, float top, float scale)
{
	const auto place = [&](const Rect &box) {
		const float x = std::round(area.x + (box.x - left) * scale), y = std::round(area.y + (box.y - top) * scale);
		return Rect{ x, y, std::round(area.x + (box.right() - left) * scale) - x, std::round(area.y + (box.bottom() - top) * scale) - y };
	};
	list.PushClipRect({ area.x, area.y }, { area.right(), area.bottom() });
	list.AddRectFilled({ area.x, area.y }, { area.right(), area.bottom() }, color(picture.ground));
	for (const Paint &paint : picture.paints) {
		const Rect clip = overlap(place(paint.clip), area);
		Rect box = place(paint.box);
		const Rect seen = overlap(box, clip);
		if (seen.width <= 0 && seen.height <= 0)
			continue;
		// Lines thinner than a pixel still show.
		if (paint.kind == Paint::Kind::Fill) {
			box.width = std::max(box.width, 1.0f);
			box.height = std::max(box.height, 1.0f);
		}
		if (clip.width <= 0 || clip.height <= 0 || !overlap(box, clip).width || !overlap(box, clip).height)
			continue;
		const bool cut = !inside(box, clip) && !(clip.x == area.x && clip.y == area.y && clip.width == area.width && clip.height == area.height);
		if (cut)
			list.PushClipRect({ clip.x, clip.y }, { clip.right(), clip.bottom() });
		const ImVec2 from(box.x, box.y), to(box.right(), box.bottom());
		const ImU32 ink = color(paint.colors[0]);
		const float radius = std::min({ paint.radius * scale, box.width / 2, box.height / 2 });
		switch (paint.kind) {
		case Paint::Kind::Fill:
			if (paint.size > 0) {
				const float thick = std::max(1.0f, std::round(paint.size * scale)), half = thick / 2;
				list.AddRect({ from.x + half, from.y + half }, { to.x - half, to.y - half }, ink, std::max(0.0f, radius - half), 0, thick);
			} else if (std::all_of(paint.colors, paint.colors + 4, [&](uint32_t one) { return one == paint.colors[0]; })) {
				list.AddRectFilled(from, to, ink, radius);
			} else {
				list.AddRectFilledMultiColor(from, to, ink, color(paint.colors[1]), color(paint.colors[2]), color(paint.colors[3]));
			}
			break;
		case Paint::Kind::Text: {
			const char *const text = picture.text.data() + paint.start;
			list.AddText(fonts_[paint.bold], paint.size * line_ * scale, from, ink, text, text + paint.length);
			break;
		}
		case Paint::Kind::Image:
			if (ImTextureData *const data = texture(paint.image))
				list.AddImageRounded(data->GetTexRef(), from, to, { 0, 0 }, { 1, 1 }, ink, radius);
			else
				list.AddRectFilled(from, to, IM_COL32(128, 128, 128, 40), radius);
			break;
		}
		if (cut)
			list.PopClipRect();
	}
	list.PopClipRect();
}

} // namespace browser
