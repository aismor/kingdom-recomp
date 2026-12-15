// The menu's colours and hand-drawn controls (theme.h).
#include "ui/theme.h"

#include "imgui_internal.h"   // NavCursorVisible

namespace theme {

void style_colours(ImGuiStyle &s) {
    ImVec4 *c = s.Colors;
    c[ImGuiCol_WindowBg] = colour(surface1);
    c[ImGuiCol_PopupBg] = colour(surface2);
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_Border] = colour(line_strong);
    c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_Text] = colour(text);
    c[ImGuiCol_TextDisabled] = colour(text_faint);
    c[ImGuiCol_FrameBg] = colour(surface3);
    c[ImGuiCol_FrameBgHovered] = c[ImGuiCol_FrameBgActive] = colour(surface4);
    c[ImGuiCol_Button] = colour(surface3);
    c[ImGuiCol_ButtonHovered] = colour(surface4);
    c[ImGuiCol_ButtonActive] = colour(line_strong);
    c[ImGuiCol_Header] = colour(surface3);
    c[ImGuiCol_HeaderHovered] = c[ImGuiCol_HeaderActive] = colour(surface4);
    c[ImGuiCol_CheckMark] = c[ImGuiCol_SliderGrab] = c[ImGuiCol_SliderGrabActive] = colour(focus);
    c[ImGuiCol_PlotHistogram] = c[ImGuiCol_PlotHistogramHovered] = colour(focus);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = colour(surface4);
    c[ImGuiCol_ScrollbarGrabHovered] = c[ImGuiCol_ScrollbarGrabActive] = colour(line_strong);
    c[ImGuiCol_Separator] = colour(line);
    c[ImGuiCol_Tab] = colour(surface2);
    c[ImGuiCol_TabHovered] = c[ImGuiCol_TabSelected] = colour(surface3);
    c[ImGuiCol_TabSelectedOverline] = colour(focus);
    c[ImGuiCol_TextSelectedBg] = colour(focus_soft);
    c[ImGuiCol_NavCursor] = colour(focus);
    c[ImGuiCol_ModalWindowDimBg] = colour(alpha(bg, 0.55f));
    c[ImGuiCol_NavWindowingDimBg] = colour(alpha(bg, 0.55f));
}

void focus_ring(ImDrawList *dl, ImVec2 a, ImVec2 b, float rounding, float scale) {
    dl->AddRect(a, b, ImGui::GetColorU32(focus), rounding, 0, 2 * scale);
}

bool button(const char *label, ImVec2 size, float scale, bool primary) {
    ImVec2 p = ImGui::GetCursorScreenPos(), end(p.x + size.x, p.y + size.y);
    ImGui::PushID(label);
    ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0, 0, 0, 0));   // focus_ring shows the selection
    bool pressed = ImGui::InvisibleButton("##button", size, ImGuiButtonFlags_EnableNav);
    ImGui::PopStyleColor();
    bool hover = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
    bool foc = ImGui::IsItemFocused() && ImGui::GetCurrentContext()->NavCursorVisible;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float r = 10 * scale;
    // GetColorU32 applies the style's alpha, so a button inside BeginDisabled is drawn faded like ImGui's own
    if (primary) {
        dl->AddRectFilled(p, end, ImGui::GetColorU32(held ? gold : hover ? gold_strong : gold), r);
    } else {
        dl->AddRectFilled(p, end, ImGui::GetColorU32(held ? surface4 : hover ? surface3 : surface2), r);
        dl->AddRect(p, end, ImGui::GetColorU32(hover ? line_strong : line), r);
    }
    if (foc) focus_ring(dl, ImVec2(p.x - 3 * scale, p.y - 3 * scale), ImVec2(end.x + 3 * scale, end.y + 3 * scale),
                        r + 3 * scale, scale);
    ImVec2 ts = ImGui::CalcTextSize(label, nullptr, true);
    dl->AddText(ImVec2(p.x + (size.x - ts.x) * 0.5f, p.y + (size.y - ts.y) * 0.5f),
                ImGui::GetColorU32(primary ? gold_ink : text), label, ImGui::FindRenderedTextEnd(label));
    ImGui::PopID();
    return pressed;
}

}   // namespace theme
