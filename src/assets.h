// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string_view>

extern "C" const char asset_regular[], asset_regular_end[], asset_bold[], asset_bold_end[], asset_authorities[], asset_authorities_end[];

namespace browser::assets {

inline std::string_view regular() { return { asset_regular, asset_regular_end }; }
inline std::string_view bold() { return { asset_bold, asset_bold_end }; }
inline std::string_view authorities() { return { asset_authorities, asset_authorities_end }; }

} // namespace browser::assets
