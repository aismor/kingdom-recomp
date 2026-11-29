// The look of the in-game menu (ui/menu_theme.cpp): the Kingdom Recomp palette of DESIGN.md (dark teal glass, Sheikah
// blue for what answers the cursor, gold for the title and the active tab), the backdrop, the window's glow and the
// short fade when the menu opens. Closing is instant: the player repeats it, and the game must come back at once.
// Present path only (ImGui).
#pragma once
#include "imgui.h"

static constexpr ImU32 kThemeSheikah = IM_COL32(61, 214, 198, 255);
static constexpr ImU32 kThemeSheikahDim = IM_COL32(61, 214, 198, 120);
static constexpr ImU32 kThemeLine = IM_COL32(61, 214, 198, 70);
static constexpr ImU32 kThemeGold = IM_COL32(232, 197, 106, 255);
static const ImVec4 kThemeGoldV4(0.91f, 0.77f, 0.42f, 1);

// The menu's style at 1080 lines (menu.cpp scales it to the window).
void menu_theme_style(ImGuiStyle &s);
// The menu opened: the next frames fade it in.
void menu_theme_opened(void);
// The fade of this frame, 0..1, advanced by dt seconds (ease-out over 140 ms).
float menu_theme_fade(float dt);
// The dimmed game behind the menu, with a faint Sheikah tint from the top.
void menu_theme_backdrop(float w, float h, float fade);
// The open window's glow behind it and the bright line along its top edge; call between Begin and End.
void menu_theme_window(float scale, float fade);
