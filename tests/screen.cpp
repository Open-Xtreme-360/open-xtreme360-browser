// SPDX-License-Identifier: GPL-3.0-or-later
#include "screen.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>

#include "imgui.h"

namespace {

std::map<const ImTextureData *, std::unique_ptr<ImTextureData>> copies;

void update_textures(ImDrawData *data)
{
	for (ImTextureData *const texture : *data->Textures) {
		if (texture->Status == ImTextureStatus_WantDestroy) {
			copies.erase(texture);
			texture->SetTexID(ImTextureID_Invalid);
			texture->SetStatus(ImTextureStatus_Destroyed);
		} else if (texture->Status == ImTextureStatus_WantCreate || texture->Status == ImTextureStatus_WantUpdates) {
			// A copy of its own, as a GPU has.
			auto &copy = copies[texture] = std::make_unique<ImTextureData>();
			copy->Create(texture->Format, texture->Width, texture->Height);
			memcpy(copy->GetPixels(), texture->GetPixels(), static_cast<size_t>(texture->GetSizeInBytes()));
			texture->SetTexID(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(copy.get())));
			texture->SetStatus(ImTextureStatus_OK);
		}
	}
}

float cross(ImVec2 a, ImVec2 b, float x, float y) { return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x); }

void triangle(Screen &screen, const ImVec4 &clip, ImTextureData &texture, const ImDrawVert &a, const ImDrawVert &b,
	const ImDrawVert &c)
{
	const float area = cross(a.pos, b.pos, c.pos.x, c.pos.y);
	if (area == 0)
		return;
	const int left = std::max({ 0, static_cast<int>(clip.x), static_cast<int>(std::min({ a.pos.x, b.pos.x, c.pos.x })) });
	const int top = std::max({ 0, static_cast<int>(clip.y), static_cast<int>(std::min({ a.pos.y, b.pos.y, c.pos.y })) });
	const int right = std::min({ screen.width, static_cast<int>(clip.z), static_cast<int>(std::max({ a.pos.x, b.pos.x, c.pos.x })) + 1 });
	const int bottom = std::min({ screen.height, static_cast<int>(clip.w), static_cast<int>(std::max({ a.pos.y, b.pos.y, c.pos.y })) + 1 });
	const auto inside = [area](float edge, ImVec2 from, ImVec2 to) {
		// A pixel on the edge two triangles share is drawn by one of them.
		const float dx = (to.x - from.x) * area, dy = (to.y - from.y) * area;
		return edge * area > 0 || (edge == 0 && (dy < 0 || (dy == 0 && dx > 0)));
	};
	const auto channel = [](ImU32 color, int i) { return static_cast<float>(color >> (8 * i) & 0xFF); };
	for (int y = top; y < bottom; y++) {
		for (int x = left; x < right; x++) {
			const float px = static_cast<float>(x) + 0.5f, py = static_cast<float>(y) + 0.5f;
			const float wa = cross(b.pos, c.pos, px, py), wb = cross(c.pos, a.pos, px, py), wc = cross(a.pos, b.pos, px, py);
			if (!inside(wa, b.pos, c.pos) || !inside(wb, c.pos, a.pos) || !inside(wc, a.pos, b.pos))
				continue;
			const float u = (wa * a.uv.x + wb * b.uv.x + wc * c.uv.x) / area * static_cast<float>(texture.Width) - 0.5f;
			const float v = (wa * a.uv.y + wb * b.uv.y + wc * c.uv.y) / area * static_cast<float>(texture.Height) - 0.5f;
			const float fu = u - std::floor(u), fv = v - std::floor(v);
			float texel[4] = {};
			for (int i = 0; i < 4; i++) {
				const int tx = std::clamp(static_cast<int>(std::floor(u)) + (i & 1), 0, texture.Width - 1);
				const int ty = std::clamp(static_cast<int>(std::floor(v)) + (i >> 1), 0, texture.Height - 1);
				const float share = (i & 1 ? fu : 1 - fu) * (i >> 1 ? fv : 1 - fv);
				const ImU32 color = *static_cast<const ImU32 *>(static_cast<const void *>(texture.GetPixelsAt(tx, ty)));
				for (int j = 0; j < 4; j++)
					texel[j] += share * channel(color, j) / 255.0f;
			}
			float color[4];
			for (int i = 0; i < 4; i++)
				color[i] = texel[i] * (wa * channel(a.col, i) + wb * channel(b.col, i) + wc * channel(c.col, i)) / area;
			for (int i = 0; i < 3; i++) {
				float &out = screen.rgb[static_cast<size_t>((y * screen.width + x) * 3 + i)];
				out += (color[i] - out) * color[3] / 255.0f;
			}
		}
	}
}

} // namespace

void Screen::show(ImDrawData *data, bool draw)
{
	update_textures(data);
	if (!draw)
		return;
	std::fill(rgb.begin(), rgb.end(), 0.0f);
	for (const ImDrawList *const list : data->CmdLists) {
		for (const ImDrawCmd &command : list->CmdBuffer) {
			auto &texture = *reinterpret_cast<ImTextureData *>(static_cast<intptr_t>(command.GetTexID()));
			const ImDrawIdx *const index = &list->IdxBuffer[static_cast<int>(command.IdxOffset)];
			const ImDrawVert *const vertex = &list->VtxBuffer[static_cast<int>(command.VtxOffset)];
			for (unsigned i = 0; i < command.ElemCount; i += 3)
				triangle(*this, command.ClipRect, texture, vertex[index[i]], vertex[index[i + 1]], vertex[index[i + 2]]);
		}
	}
}

bool Screen::save(const std::string &path) const
{
	std::vector<uint8_t> data = { 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, static_cast<uint8_t>(width), static_cast<uint8_t>(width >> 8),
		static_cast<uint8_t>(height), static_cast<uint8_t>(height >> 8), 24, 0x20 };
	for (size_t i = 0; i < rgb.size(); i += 3)
		for (size_t j = 3; j--;)
			data.push_back(static_cast<uint8_t>(std::clamp(rgb[i + j] + 0.5f, 0.0f, 255.0f)));
	FILE *const file = fopen(path.c_str(), "wb");
	const bool written = file && fwrite(data.data(), 1, data.size(), file) == data.size();
	return file && !fclose(file) && written;
}
