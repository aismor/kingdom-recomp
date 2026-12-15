// The in-game menu's colours and the controls drawn by hand (ui/theme.cpp): dark obsidian surfaces, gold for the
// title and the primary action, Sheikah teal for selection, toggles and sliders. Present path only (ImGui).
#pragma once
#include "imgui.h"

namespace theme {
constexpr ImU32 bg = IM_COL32(6, 9, 10, 255);
constexpr ImU32 surface1 = IM_COL32(13, 17, 19, 255);   // the panel
constexpr ImU32 surface2 = IM_COL32(20, 26, 29, 255);   // the side bar, cards, the detail strip
constexpr ImU32 surface3 = IM_COL32(29, 37, 41, 255);   // hover, control boxes
constexpr ImU32 surface4 = IM_COL32(40, 50, 55, 255);   // pressed, slider tracks
constexpr ImU32 line = IM_COL32(40, 50, 54, 255);
constexpr ImU32 line_strong = IM_COL32(60, 74, 79, 255);
constexpr ImU32 text = IM_COL32(240, 234, 216, 255);
constexpr ImU32 text_dim = IM_COL32(178, 172, 155, 255);
constexpr ImU32 text_faint = IM_COL32(124, 122, 110, 255);
constexpr ImU32 focus = IM_COL32(84, 214, 214, 255);
constexpr ImU32 focus_soft = IM_COL32(84, 214, 214, 38);
constexpr ImU32 knob_on = IM_COL32(6, 34, 36, 255);
constexpr ImU32 gold = IM_COL32(230, 186, 88, 255);
constexpr ImU32 gold_strong = IM_COL32(246, 210, 124, 255);
constexpr ImU32 gold_ink = IM_COL32(30, 22, 8, 255);
constexpr ImU32 ok = IM_COL32(92, 210, 140, 255);
constexpr ImU32 warn = IM_COL32(246, 176, 82, 255);
constexpr ImU32 err = IM_COL32(244, 104, 88, 255);

inline ImVec4 colour(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }
// c with its alpha replaced by a (0..1)
inline ImU32 alpha(ImU32 c, float a) { return (c & ~IM_COL32_A_MASK) | ((ImU32)(a * 255.0f) << IM_COL32_A_SHIFT); }

// The ImGui style colours of the menu window, its popups and the widgets that are still ImGui's own.
void style_colours(ImGuiStyle &s);
// A navigable button drawn by hand at the cursor: primary is filled gold, the others outlined. True on a click or A.
bool button(const char *label, ImVec2 size, float scale, bool primary);
// The selection ring of the item from a to b (rows, cells, buttons).
void focus_ring(ImDrawList *dl, ImVec2 a, ImVec2 b, float rounding, float scale);
}
