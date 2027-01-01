// SPDX-License-Identifier: GPL-3.0-or-later
// Stands in for the console's GPU: draws what Dear ImGui asks for, into a picture.
#pragma once

#include <string>
#include <vector>

struct ImDrawData;

struct Screen {
	int width, height;
	std::vector<float> rgb = std::vector<float>(static_cast<size_t>(width * height * 3));

	void show(ImDrawData *data, bool draw);
	bool save(const std::string &path) const; // a .tga file
};
