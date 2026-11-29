// The in-game menu's palette, backdrop, glow and opening fade (ui/menu_theme.h). The tokens are DESIGN.md's.
#include "ui/menu_theme.h"

#include <math.h>

static const float kFadeSeconds = 0.14f;
static float g_fade_t = 1;   // seconds since the menu opened, capped at kFadeSeconds

static ImVec4 rgba(int r, int g, int b, float a) { return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a); }

void menu_theme_style(ImGuiStyle &s) {
    ImGui::StyleColorsDark(&s);
    s.WindowRounding = 14; s.FrameRounding = 9; s.GrabRounding = 9; s.TabRounding = 9; s.ChildRounding = 10;
    s.PopupRounding = 12; s.ScrollbarRounding = 9;
    s.WindowPadding = ImVec2(28, 22); s.FramePadding = ImVec2(14, 8); s.ItemSpacing = ImVec2(14, 12);
    s.WindowBorderSize = 1; s.PopupBorderSize = 1; s.TabBorderSize = 0; s.ScrollbarSize = 14;
    ImVec4 *c = s.Colors;
    ImVec4 sheikah = rgba(61, 214, 198, 1), deep = rgba(31, 143, 133, 1);
    c[ImGuiCol_WindowBg] = rgba(13, 21, 19, 0.95f);
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = rgba(16, 27, 24, 0.98f);
    c[ImGuiCol_Border] = rgba(61, 214, 198, 0.22f);
    c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_Text] = rgba(242, 239, 230, 1);
    c[ImGuiCol_TextDisabled] = rgba(140, 154, 147, 1);
    c[ImGuiCol_FrameBg] = rgba(6, 11, 10, 0.80f);
    c[ImGuiCol_FrameBgHovered] = rgba(61, 214, 198, 0.14f);
    c[ImGuiCol_FrameBgActive] = rgba(61, 214, 198, 0.22f);
    c[ImGuiCol_Button] = rgba(22, 38, 34, 1);
    c[ImGuiCol_ButtonHovered] = rgba(31, 143, 133, 0.55f);
    c[ImGuiCol_ButtonActive] = deep;
    c[ImGuiCol_Header] = rgba(61, 214, 198, 0.16f);
    c[ImGuiCol_HeaderHovered] = rgba(61, 214, 198, 0.26f);
    c[ImGuiCol_HeaderActive] = rgba(61, 214, 198, 0.36f);
    c[ImGuiCol_Tab] = rgba(16, 27, 24, 1);
    c[ImGuiCol_TabHovered] = rgba(31, 143, 133, 0.45f);
    c[ImGuiCol_TabSelected] = rgba(24, 58, 53, 1);
    c[ImGuiCol_TabSelectedOverline] = kThemeGoldV4;
    c[ImGuiCol_TabDimmed] = c[ImGuiCol_Tab];
    c[ImGuiCol_TabDimmedSelected] = c[ImGuiCol_TabSelected];
    c[ImGuiCol_CheckMark] = sheikah;
    c[ImGuiCol_SliderGrab] = sheikah;
    c[ImGuiCol_SliderGrabActive] = rgba(120, 236, 224, 1);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = rgba(61, 214, 198, 0.28f);
    c[ImGuiCol_ScrollbarGrabHovered] = rgba(61, 214, 198, 0.45f);
    c[ImGuiCol_ScrollbarGrabActive] = rgba(61, 214, 198, 0.60f);
    c[ImGuiCol_Separator] = rgba(61, 214, 198, 0.20f);
    c[ImGuiCol_TextSelectedBg] = rgba(61, 214, 198, 0.35f);
    c[ImGuiCol_NavCursor] = sheikah;
    c[ImGuiCol_ModalWindowDimBg] = rgba(3, 6, 5, 0.60f);
}

void menu_theme_opened(void) { g_fade_t = 0; }

float menu_theme_fade(float dt) {
    g_fade_t = fminf(kFadeSeconds, g_fade_t + dt);
    float x = g_fade_t / kFadeSeconds;
    return 1 - powf(1 - x, 3);   // ease-out: most of the change in the first frames, where the eye is
}

void menu_theme_backdrop(float w, float h, float fade) {
    ImDrawList *dl = ImGui::GetBackgroundDrawList();
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(w, h), IM_COL32(3, 8, 7, (int)(150 * fade)));
    ImU32 tint = IM_COL32(61, 214, 198, (int)(20 * fade)), none = IM_COL32(61, 214, 198, 0);
    dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(w, h * 0.45f), tint, tint, none, none);
}

void menu_theme_window(float scale, float fade) {
    ImVec2 a = ImGui::GetWindowPos(), sz = ImGui::GetWindowSize();
    ImVec2 b(a.x + sz.x, a.y + sz.y);
    float r = ImGui::GetStyle().WindowRounding;
    // a soft glow: a few widening outlines behind the window, fainter outward
    ImDrawList *bg = ImGui::GetBackgroundDrawList();
    for (int i = 1; i <= 4; i++) {
        float d = i * 5 * scale;
        bg->AddRect(ImVec2(a.x - d, a.y - d), ImVec2(b.x + d, b.y + d), IM_COL32(61, 214, 198, (int)((26 - i * 5) * fade)),
                    r + d, 0, 5 * scale);
    }
    // the bright line along the top edge, fading out to both corners
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float y = a.y + 1, t = fmaxf(1.0f, 1.5f * scale), mid = (a.x + b.x) * 0.5f;
    ImU32 on = IM_COL32(61, 214, 198, (int)(170 * fade)), off = IM_COL32(61, 214, 198, 0);
    dl->AddRectFilledMultiColor(ImVec2(a.x + r, y), ImVec2(mid, y + t), off, on, on, off);
    dl->AddRectFilledMultiColor(ImVec2(mid, y), ImVec2(b.x - r, y + t), on, off, off, on);
}
