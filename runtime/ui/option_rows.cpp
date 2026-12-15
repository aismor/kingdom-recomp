// Settings pages (option_rows.h): rows grouped in cards, the selected or hovered row's description in a strip below.
//
// The left / right stepping and the hold speed-up are adapted from SavageWindRecomp's runtime/ui/option_rows.mm
// (https://github.com/Revivedx/SavageWindRecomp @ 575ad88e02f9a89a9a885d90039d48af33c982f4, MIT, Copyright (c) 2026
// Revivedx and the Savage Wind Recomp contributors, Copyright (c) 2026 Peiikai). The rows read and write cfg keys
// instead of a settings struct, take their text from the menu catalog (menu_text), and show the default, "after
// restart" and environment notes; the text field, radio and on-screen keyboard rows are not ported.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "imgui.h"
#include "imgui_internal.h"   // SetKeyOwner, SetFocusID, NavCursorVisible

#include "ui/option_rows.h"
#include "ui/theme.h"

extern "C" {
#include "cfg.h"
#include "platform/platform.h"
#include "ui_text.h"
// host.h pulls in cpu.h, which is C only: the one function needed from it, as declared there.
void rt_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
}

static float g_scale = 1;
static float g_spacing;                  // the gap between two rows of a card
// Consecutive rows share a card: its background goes in channel 0 under the rows once the card ends (a heading, text,
// a gap, the page's end), so its height is known.
static ImDrawListSplitter g_channels;
static bool g_card;
static ImVec2 g_card_start;
static float g_card_w, g_card_end_y;
static float g_drag_fraction;            // a slider track's click or drag: where on the track, 0..1
static bool g_focus_req, g_take_first;   // opt_focus_first: requested / this page's first row takes it
static char g_focus_key[64];             // opt_focus_key: the row that takes the cursor when it is next drawn
static char g_last_key[64];              // the row that last had the cursor on this page: opt_focus_restore
static bool g_restoring;                // a reopen request expires after the first page draw
static bool g_held;                      // the last row's left / right has been held a while (steppers go faster)
static float g_bottom;                   // opt_reserve_bottom: kept free under the rows and the detail strip
static bool g_disable_next;              // opt_disable_next: the next row is greyed out with g_disable_note
static const char *g_disable_note;

// The detail strip: this frame's hovered and selected rows, the page's first row, and the last one shown.
// warning: the text ends in a note (disabled, set by the environment, after restart); the strip's accent says so.
struct Desc { char text[5120]; bool warning; };   // release notes (4096 bytes) plus the localized warning
static Desc g_hover, g_focus, g_first, g_shown;

// disabled: the note of a row opt_disable_next greyed out, else NULL.
static void desc_set(Desc &d, const char *desc, const char *key, const CfgMeta *m, const char *disabled) {
    int n = snprintf(d.text, sizeof d.text, "%s", desc);
    d.warning = disabled || cfg_from_env(key) || (m && !m->live);
    if (n < 0 || n >= (int)sizeof d.text) return;
    if (disabled)
        snprintf(d.text + n, sizeof d.text - n, "\n\n%s", disabled);
    else if (cfg_from_env(key))
        snprintf(d.text + n, sizeof d.text - n, "\n\n%s %s", menu_text(UI_MENU_SET_BY_ENV), key);
    else if (m && !m->live)
        snprintf(d.text + n, sizeof d.text - n, "\n\n%s", menu_text(UI_MENU_AFTER_RESTART));
}

// The detail strip's height: four lines of its text and its padding.
static float detail_height(void) { return floorf(ImGui::GetFontSize() * 0.85f * 1.3f * 4 + 24 * g_scale); }

static void card_end(void) {
    if (!g_card) return;
    g_card = false;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 b(g_card_start.x + g_card_w, g_card_end_y);
    g_channels.SetCurrentChannel(dl, 0);
    dl->AddRectFilled(g_card_start, b, theme::surface2, 14 * g_scale);
    dl->AddRect(g_card_start, b, theme::line, 14 * g_scale);
    g_channels.SetCurrentChannel(dl, 1);
}

// A row from p, w wide and h high, joins the open card when it follows its last row, else starts a new card (something
// else, as the update card, stood between them). A divider separates it from the row above.
static void card_row(ImVec2 p, float w, float h) {
    if (g_card && (p.y > g_card_end_y + g_spacing + 1 || p.x != g_card_start.x)) card_end();
    if (!g_card) {
        g_card = true;
        g_card_start = p;
        g_card_w = w;
    } else {
        float y = floorf(p.y - g_spacing * 0.5f);
        ImGui::GetWindowDrawList()->AddLine(ImVec2(p.x + 16 * g_scale, y), ImVec2(p.x + w - 16 * g_scale, y), theme::line);
    }
    g_card_end_y = p.y + h;
}

void opt_custom_item(const char *id, const char *description) {
    if (*g_focus_key && !strcmp(g_focus_key, id)) {
        ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
        ImGui::SetNavCursorVisible(true);
        ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);
        g_focus_key[0] = 0;
    }
    if (ImGui::IsItemFocused()) {
        snprintf(g_last_key, sizeof g_last_key, "%s", id);
        desc_set(g_focus, description, id, nullptr, nullptr);
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        desc_set(g_hover, description, id, nullptr, nullptr);
}

void opt_focus_first(void) {
    if (g_restoring) g_focus_key[0] = 0;
    g_restoring = false;
    g_focus_req = true;
    g_last_key[0] = 0;   // a new page: the row kept from the last one is not on it
}

void opt_focus_restore(void) {
    if (!g_last_key[0]) return opt_focus_first();
    opt_focus_key(g_last_key);
    g_restoring = true;
}

void opt_focus_key(const char *key) {
    g_restoring = false;
    snprintf(g_focus_key, sizeof g_focus_key, "%s", key);
}

void opt_reserve_bottom(float h) { g_bottom = h; }
float opt_bottom(void) { return g_bottom; }

void opt_disable_next(UiTextId note) { opt_disable_next_text(menu_text(note)); }

void opt_disable_next_text(const char *note) {
    g_disable_next = true;
    g_disable_note = note;
}

void opt_begin(const char *id, float scale) {
    g_scale = scale;
    g_take_first = g_focus_req;
    g_focus_req = false;
    if (g_take_first) ImGui::NavMoveRequestCancel();   // this frame's move goes to the first row instead
    g_hover.text[0] = g_focus.text[0] = g_first.text[0] = 0;
    ImVec2 avail = ImGui::GetContentRegionAvail();
    avail.y = fmaxf(1, avail.y - g_bottom - detail_height() - 12 * scale);
    ImGui::PushID(id);
    ImGui::BeginChild("##rows", avail, ImGuiChildFlags_NavFlattened);
    g_spacing = floorf(2 * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, g_spacing));
    g_channels.Split(ImGui::GetWindowDrawList(), 2);
    g_channels.SetCurrentChannel(ImGui::GetWindowDrawList(), 1);
    g_card = false;
}

void opt_end(void) {
    // A conditional row may have disappeared while closed. Do not steal focus when it returns.
    if (g_restoring && g_focus_key[0]) opt_focus_first();
    g_restoring = false;
    card_end();
    ImDrawList *rows = ImGui::GetWindowDrawList();
    g_channels.Merge(rows);
    // more rows below: the last visible one fades into the panel instead of being cut by the strip's edge
    if (ImGui::GetScrollY() < ImGui::GetScrollMaxY() - 0.5f) {
        ImVec2 lo = ImGui::GetWindowPos(), sz = ImGui::GetWindowSize();
        float fade = 36 * g_scale, bottom = lo.y + sz.y;
        ImU32 clear = theme::alpha(theme::surface1, 0), solid = theme::alpha(theme::surface1, 0.97f);
        rows->AddRectFilledMultiColor(ImVec2(lo.x, bottom - fade), ImVec2(lo.x + sz.x, bottom), clear, clear, solid, solid);
    }
    ImGui::PopStyleVar();
    ImGui::EndChild();
    // the hovered row (mouse) wins, else the selected one (controller), else the last shown, else the first row
    if (g_hover.text[0]) g_shown = g_hover;
    else if (g_focus.text[0]) g_shown = g_focus;
    else if (!g_shown.text[0]) g_shown = g_first;

    // the detail strip under the rows; long text (release notes) scrolls with the mouse wheel
    ImVec2 p(ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + 12 * g_scale);
    float w = ImGui::GetItemRectSize().x, h = detail_height();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), theme::surface2, 10 * g_scale);
    dl->AddRectFilled(ImVec2(p.x, p.y + 10 * g_scale), ImVec2(p.x + 3 * g_scale, p.y + h - 10 * g_scale),
                      g_shown.warning ? theme::warn : theme::focus, 2 * g_scale);
    ImGui::SetCursorScreenPos(p);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18 * g_scale, 12 * g_scale));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImGui::BeginChild("##desc", ImVec2(w, h), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoNav);
    ImGui::SetWindowFontScale(0.85f);
    ImGui::PushStyleColor(ImGuiCol_Text, theme::colour(theme::text_dim));
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(g_shown.text);
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopID();
}

// How a row draws its value: text, a switch, a stepper box with the value between two arrows, a slider, or an action's
// text with a chevron.
enum RowKind { ROW_TEXT, ROW_TOGGLE, ROW_CYCLE, ROW_SLIDER, ROW_ACTION };

// What a row shows besides its label.
struct RowView {
    const char *value;   // right side; "" for none
    bool is_default;     // the value is the setting's default: the "default" mark, the value not highlighted
    RowKind kind;
    const char *note;    // under the value instead of the "default" mark; NULL for none, "" for neither
    bool on;             // ROW_TOGGLE: the switch is on
    float fraction;      // ROW_SLIDER: the value's place between the ends, 0..1
};

// One row: draws it, handles A / click and left / right while selected. Returns 2 (A / click), -1 / +1 (left / right),
// 3 / 4 (move up / down, movable rows only), 5 (a slider's track clicked or dragged: g_drag_fraction) or 0; always 0
// for a row the environment fixes (greyed out, still selectable so its description shows). movable: the top / left face
// buttons, Ctrl+Up / Ctrl+Down and two drawn arrows move it.
static int row_text(const char *key, const char *label, const char *desc, const RowView &v, bool movable) {
    const CfgMeta *m = cfg_meta(key);
    const char *disabled = g_disable_next ? g_disable_note : NULL;
    g_disable_next = false;
    bool off = disabled || cfg_from_env(key) != 0;
    ImGui::PushID(key);
    ImVec2 p = ImGui::GetCursorScreenPos();
    // h whole pixels: ImGui truncates cursor positions, which rounds a fractional height the other way above the window's
    // top (negative y), so the page grew a pixel per row scrolled out and a row scrolled to the bottom was cut off
    float fs = ImGui::GetFontSize(), w = ImGui::GetContentRegionAvail().x, h = floorf(fs * 2.5f);
    card_row(p, w, h);
    ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0, 0, 0, 0));   // the row's own ring shows the selection
    bool clicked = ImGui::InvisibleButton("##row", ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    ImGui::PopStyleColor();
    bool to_key = g_focus_key[0] && !strcmp(key, g_focus_key);
    if (g_take_first || to_key) {
        ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
        ImGui::SetNavCursorVisible(true);
        if (g_take_first) ImGui::SetScrollY(0);   // the page's top: text and a heading above the first row show
        else ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);   // as a cursor move would (the last row whole)
        g_take_first = false;
        if (to_key) g_focus_key[0] = 0;
    }
    if (ImGui::IsItemFocused()) snprintf(g_last_key, sizeof g_last_key, "%s", key);
    bool hov = ImGui::IsItemHovered(), foc = ImGui::IsItemFocused() && ImGui::GetCurrentContext()->NavCursorVisible;
    int step = clicked && !off ? 2 : 0;
    g_held = false;
    if (foc && !off) {
        // the left stick arrives as the D-pad (menu.cpp pad_events)
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadLeft) || ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) step = -1;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight) || ImGui::IsKeyPressed(ImGuiKey_RightArrow)) step = 1;
        static const ImGuiKey steps[] = {ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight, ImGuiKey_LeftArrow,
                                         ImGuiKey_RightArrow};
        for (ImGuiKey k : steps) {
            if (ImGui::GetKeyData(k)->DownDuration > 1.0f) g_held = true;
            // left and right belong to the row (navigation would otherwise move sideways into the description pane)
            ImGui::SetKeyOwner(k, ImGui::GetItemID());
        }
        if (movable) {
            bool ctrl = ImGui::GetIO().KeyCtrl;
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false) || (ctrl && ImGui::IsKeyPressed(ImGuiKey_UpArrow)))
                step = 3;
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, false) || (ctrl && ImGui::IsKeyPressed(ImGuiKey_DownArrow)))
                step = 4;
        }
    }
    if (foc) desc_set(g_focus, desc, key, m, disabled);
    if (hov) desc_set(g_hover, desc, key, m, disabled);
    if (!g_first.text[0]) desc_set(g_first, desc, key, m, disabled);

    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImFont *font = ImGui::GetFont();
    float s = g_scale, pad = 18 * s, small = floorf(fs * 0.72f);
    float fade = off ? 0.45f : 1.0f;   // a row the environment fixes is drawn faded
    auto ink = [fade](ImU32 c) { return theme::alpha(c, fade * (float)(c >> IM_COL32_A_SHIFT & 0xFF) / 255.0f); };
    bool lit = hov || foc;
    if (lit) dl->AddRectFilled(ImVec2(p.x + 3 * s, p.y + 2 * s), ImVec2(p.x + w - 3 * s, p.y + h - 2 * s), theme::surface3,
                               10 * s);
    if (foc) theme::focus_ring(dl, ImVec2(p.x + 2 * s, p.y + 1 * s), ImVec2(p.x + w - 2 * s, p.y + h - 1 * s), 11 * s, s);

    // the right side: the control centred on the row, or with the note or the "default" mark under it
    const char *rnote = v.note ? (*v.note ? v.note : NULL) : v.is_default ? menu_text(UI_MENU_DEFAULT_MARK) : NULL;
    float box_h = v.kind == ROW_TEXT || v.kind == ROW_ACTION ? fs : floorf(fs * 1.25f);
    float stack = box_h + (rnote ? 2 * s + small : 0), top = p.y + floorf((h - stack) * 0.5f), cy = top + box_h * 0.5f;
    float right = p.x + w - pad, control_left = right;
    bool mouse_up = clicked && ImGui::IsMouseReleased(ImGuiMouseButton_Left);
    ImU32 fg = ink(theme::text), dim = ink(theme::text_dim), accent = ink(lit ? theme::focus : theme::text_dim);
    float tw = v.value[0] ? ImGui::CalcTextSize(v.value).x : 0;
    if (v.kind == ROW_TOGGLE) {
        float sw = floorf(fs * 2.0f), sh = floorf(fs * 1.1f);
        control_left = right - sw;
        ImVec2 a(control_left, cy - sh * 0.5f), b(right, cy + sh * 0.5f);
        dl->AddRectFilled(a, b, ink(v.on ? theme::focus : theme::surface1), sh * 0.5f);
        if (!v.on) dl->AddRect(a, b, ink(lit ? theme::line_strong : theme::line), sh * 0.5f, 0, 1.2f * s);
        dl->AddCircleFilled(ImVec2(v.on ? right - sh * 0.5f : control_left + sh * 0.5f, cy), sh * 0.34f,
                            v.on ? ink(theme::knob_on) : dim);
    } else if (v.kind == ROW_CYCLE && v.value[0]) {   // < value >; a click on an arrow steps that way
        float bw = floorf(fminf(w * 0.5f, fmaxf(fs * 8, tw + fs * 3.4f)));
        control_left = right - bw;
        ImVec2 a(control_left, cy - box_h * 0.5f), b(right, cy + box_h * 0.5f);
        dl->AddRectFilled(a, b, ink(theme::surface1), 9 * s);
        dl->AddRect(a, b, ink(lit ? theme::line_strong : theme::line), 9 * s);
        float inset = 3 * s, side = box_h - 2 * inset;
        for (int i = 0; i < 2; i++) {
            float x = i ? right - inset - side : control_left + inset;
            ImVec2 ca(x, a.y + inset), cb(x + side, a.y + inset + side);
            bool hot = hov && ImGui::IsMouseHoveringRect(ca, cb);
            if (hot) dl->AddRectFilled(ca, cb, ink(theme::surface4), 6 * s);
            float cx = x + side * 0.5f, dx = fs * 0.12f * (i ? 1 : -1), dy = fs * 0.22f;
            dl->AddLine(ImVec2(cx - dx, cy - dy), ImVec2(cx + dx, cy), accent, 2 * s);
            dl->AddLine(ImVec2(cx + dx, cy), ImVec2(cx - dx, cy + dy), accent, 2 * s);
            if (mouse_up && !off && hot) step = i ? 1 : -1;
        }
        float x0 = control_left + side + inset * 2, x1 = right - side - inset * 2;
        ImVec4 vclip(x0, a.y, x1, b.y);
        dl->AddText(font, fs, ImVec2(fmaxf(x0, floorf((x0 + x1 - tw) * 0.5f)), cy - fs * 0.5f),
                    v.is_default ? dim : fg, v.value, NULL, 0, &vclip);
    } else if (v.kind == ROW_SLIDER) {   // a track with the value right of it; a click or drag on the track sets it
        float vw = fmaxf(fs * 3.2f, tw), gap = fs * 0.6f, track_w = floorf(fs * 7.5f), th = fmaxf(2, floorf(fs * 0.2f));
        float tl = right - vw - gap - track_w, tr = tl + track_w, f = fminf(1, fmaxf(0, v.fraction));
        control_left = tl - fs * 0.4f;
        dl->AddRectFilled(ImVec2(tl, cy - th * 0.5f), ImVec2(tr, cy + th * 0.5f), ink(theme::surface4), th * 0.5f);
        float kx = tl + track_w * f, kr = floorf(fs * 0.36f);
        dl->AddRectFilled(ImVec2(tl, cy - th * 0.5f), ImVec2(kx, cy + th * 0.5f), ink(theme::focus), th * 0.5f);
        if (lit) dl->AddCircle(ImVec2(kx, cy), kr + 3 * s, ink(theme::focus), 0, 2 * s);
        dl->AddCircleFilled(ImVec2(kx, cy), kr, fg);
        dl->AddText(ImVec2(right - tw, cy - fs * 0.5f), v.is_default ? dim : fg, v.value);
        float origin = ImGui::GetIO().MouseClickedPos[0].x;
        bool on_track = origin >= tl - fs * 0.4f && origin <= tr + fs * 0.4f;
        if (!off && on_track && ((ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) || mouse_up)) {
            g_drag_fraction = fminf(1, fmaxf(0, (ImGui::GetIO().MousePos.x - tl) / track_w));
            step = 5;
        }
    } else {
        float chevron = v.kind == ROW_ACTION ? fs * 0.9f : 0;
        if (movable) {   // up and down arrows left of the value; a click on one moves the row
            // a fixed value column (On / Off differ in width) keeps the arrows of the rows in one line
            float aw = fs * 0.42f, gap = fs * 0.55f;
            float cx = right - fmaxf(tw, fs * 2.8f) - gap * 2 - aw;
            float uy = cy - fs * 0.4f, dy = cy + fs * 0.4f;
            dl->AddTriangleFilled(ImVec2(cx, uy + aw * 0.7f), ImVec2(cx + aw, uy + aw * 0.7f), ImVec2(cx + aw * 0.5f, uy),
                                  accent);
            dl->AddTriangleFilled(ImVec2(cx, dy - aw * 0.7f), ImVec2(cx + aw, dy - aw * 0.7f), ImVec2(cx + aw * 0.5f, dy),
                                  accent);
            if (clicked && !off) {
                ImVec2 mp = ImGui::GetIO().MousePos;
                if (mp.x >= cx - gap * 0.5f && mp.x <= cx + aw + gap * 0.5f) step = mp.y < cy ? 3 : 4;
            }
            control_left = cx - gap;
        }
        if (v.value[0]) {
            float vx = right - chevron - tw;
            dl->AddText(ImVec2(vx, cy - fs * 0.5f), v.kind == ROW_ACTION || v.is_default ? dim : fg, v.value);
            if (!movable) control_left = vx;
        } else if (!movable) {
            control_left = right - chevron;
        }
        if (chevron > 0) {   // an action: >
            float cx = right - fs * 0.2f, dx = fs * 0.13f, dy = fs * 0.22f;
            dl->AddLine(ImVec2(cx - dx, cy - dy), ImVec2(cx + dx, cy), accent, 2 * s);
            dl->AddLine(ImVec2(cx + dx, cy), ImVec2(cx - dx, cy + dy), accent, 2 * s);
        }
    }
    if (rnote) {   // under the control, right-aligned with it
        float nw = font->CalcTextSizeA(small, FLT_MAX, 0, rnote).x;
        dl->AddText(font, small, ImVec2(right - nw, top + box_h + 2 * s), v.note ? ink(theme::warn) : ink(theme::text_faint),
                    rnote);
    }

    // the label and its note under it, clipped before the control
    const char *note = disabled        ? disabled
                     : off             ? menu_text(UI_MENU_SET_BY_ENV)
                     : m && !m->live ? menu_text(UI_MENU_AFTER_RESTART)
                                     : NULL;
    float ty = note ? p.y + floorf((h - fs - small - 2 * s) * 0.5f) : p.y + floorf((h - fs) * 0.5f);
    ImVec4 clip(p.x, p.y, control_left - fs * 0.6f, p.y + h);
    dl->AddText(font, fs, ImVec2(p.x + pad, ty), fg, label, NULL, 0, &clip);
    if (note)
        dl->AddText(font, small, ImVec2(p.x + pad, ty + fs + 2 * s), off ? theme::warn : theme::text_faint, note, NULL, 0,
                    &clip);
    ImGui::PopID();
    return off ? 0 : step;
}

static int row(const char *key, UiTextId label, UiTextId desc, const RowView &v) {
    return row_text(key, menu_text(label), menu_text(desc), v, false);
}

int opt_text_row(const char *id, const char *label, const char *value, const char *note, const char *desc,
                 bool movable) {
    RowView v = {value ? value : "", false, ROW_TEXT, note, false, 0};
    return row_text(id, label, desc, v, movable);
}

// ---- writing a setting: at once in memory (live settings follow), to totk.ini a moment later (opt_save_tick)
static uint64_t g_save_at;   // plat_now_ns deadline of the pending write; 0 none
static bool g_save_logged;

static void apply(const char *key, const char *value) {
    if (*value) {
        cfg_set(key, value);
    } else {   // the automatic choice: the key unset, its line removed from totk.ini
        const char *k = key;
        cfg_reset(&k, 1);
    }
    opt_save_soon();
}

void opt_save_soon(void) { g_save_at = plat_now_ns() + 400000000ull; }

int opt_save_tick(int force) {
    if (!g_save_at || (!force && plat_now_ns() < g_save_at)) return g_save_at != 0;
    g_save_at = 0;
    if (!cfg_save() && !g_save_logged) {
        g_save_logged = true;
        rt_log("menu: could not write totk.ini; the changed settings hold for this session");
    }
    return 0;
}

// ---- rows

bool opt_toggle(const char *key, UiTextId label, UiTextId desc, bool inverted) {
    const CfgMeta *m = cfg_meta(key);
    bool set = cfg_bool(key) != 0, def = m && strcmp(m->def, "0") != 0;
    bool on = set != inverted;   // what the row shows
    RowView v = {menu_text(on ? UI_MENU_ON : UI_MENU_OFF), set == def, ROW_TOGGLE, NULL, on, 0};
    if (!row(key, label, desc, v)) return false;   // any step flips it
    apply(key, set ? "0" : "1");
    return true;
}

bool opt_button(const char *id, UiTextId label, UiTextId desc, const char *value) {
    RowView v = {value ? value : "", false, ROW_ACTION, NULL, false, 0};
    return row(id, label, desc, v) == 2;   // A or a click; left and right do nothing
}

bool opt_toggle_text(const char *id, const char *label, const char *desc, bool on, const char *value) {
    // off is the plain state: without the "default" mark; a value of the caller's own is shown as text, not a switch
    RowView v = {value ? value : menu_text(on ? UI_MENU_ON : UI_MENU_OFF), !on, value ? ROW_TEXT : ROW_TOGGLE,
                 on ? NULL : "", on, 0};
    return row_text(id, label, desc, v, false) != 0;   // any step flips it
}

// A heading over the next card: small, in the accent colour, with room above it.
void opt_group_text(const char *title) {
    card_end();
    ImGui::Dummy(ImVec2(0, 12 * g_scale));
    ImGui::PushTextWrapPos(0);
    ImGui::PushStyleColor(ImGuiCol_Text, theme::colour(theme::gold));
    ImGui::SetWindowFontScale(0.82f);
    ImGui::TextUnformatted(title);
    ImGui::SetWindowFontScale(1.0f);
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0, 4 * g_scale));
}

void opt_text_str(const char *text, bool warn) {
    card_end();
    ImGui::Dummy(ImVec2(0, 4 * g_scale));
    ImGui::PushTextWrapPos(0);
    ImGui::PushStyleColor(ImGuiCol_Text, theme::colour(warn ? theme::warn : theme::text_dim));
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0, 4 * g_scale));
}

void opt_group(UiTextId title) { opt_group_text(menu_text(title)); }

void opt_text(UiTextId text, bool warn) { opt_text_str(menu_text(text), warn); }

bool opt_choice_list(const char *key, UiTextId label, const char *const *values, const char *const *names, int n,
                     UiTextId desc, int cur, const char *note) {
    const CfgMeta *m = cfg_meta(key);
    const char *now = cfg_value(key);
    if (cur < 0)
        for (int i = 0; i < n; i++)
            if (!strcmp(values[i], now)) cur = i;
    int def = -1;
    for (int i = 0; m && i < n; i++)
        if (!strcmp(values[i], m->def)) def = i;
    RowView v = {cur >= 0 ? names[cur] : now, cur == def, ROW_CYCLE, note, false, 0};
    int step = row(key, label, desc, v);
    if (!step || n <= 0) return false;
    int nv;
    if (cur < 0) nv = 0;
    else if (step == 2) nv = (cur + 1) % n;               // A / click: the next value, round to the first
    else nv = cur + step < 0 ? 0 : cur + step >= n ? n - 1 : cur + step;   // left / right stop at the ends
    if (nv == cur) return false;
    apply(key, values[nv]);
    return true;
}

bool opt_choice(const char *key, UiTextId label, const UiTextId *names, int n, UiTextId desc, const char *note) {
    enum { MAX = 32 };
    const CfgMeta *m = cfg_meta(key);
    const char *values[MAX], *shown[MAX];
    char buf[256];
    int k = 0;
    if (m && !m->def[0]) values[k++] = "";   // the automatic choice
    snprintf(buf, sizeof buf, "%s", m && m->values ? m->values : "");
    for (char *s = buf, *e; *s && k < MAX; s = e) {
        e = strchr(s, '|');
        if (e) *e++ = 0;
        else e = s + strlen(s);
        values[k++] = s;
    }
    if (n > k) n = k;
    for (int i = 0; i < n; i++) shown[i] = menu_text(names[i]);
    return opt_choice_list(key, label, values, shown, n, desc, -1, note);
}

bool opt_slider(const char *key, UiTextId label, float lo, float hi, UiTextId desc, float step, const char *fmt,
                const char *note, const char *fallback) {
    const char *set = cfg_get(key);
    const char *src = fallback && !(set && *set) ? fallback : key;   // unset: show the value in effect, the fallback's
    const CfgMeta *m = cfg_meta(src);
    // A key without a table default of its own (the per-stick dead zones) defaults to its fallback: the "default" mark
    // follows the fallback's default, not 0, even once the key is set.
    if (fallback && m && !m->def[0]) m = cfg_meta(fallback);
    double v = cfg_double(src), def = m && m->def[0] ? strtod(m->def, NULL) : lo;
    char shown[48];
    snprintf(shown, sizeof shown, fmt, v);
    float fraction = hi > lo ? (float)((v - lo) / (hi - lo)) : 0;
    RowView rv = {shown, fabs(v - def) < step * 0.01, ROW_SLIDER, note, false, fraction};
    int s = row(key, label, desc, rv);
    if (!s) return false;
    int steps = g_held && (hi - lo) > 40 * step ? 10 : 1;   // held: ten steps at a time over a long range
    double n = s == 5 ? round((lo + g_drag_fraction * (hi - lo)) / step) * step   // the track: where it was clicked
                      : round(v / step) * step + (s == 2 ? step : s * step * steps);
    if (s == 2 && n > hi + step * 0.01) n = lo;   // A / click past the top goes round; left / right stop at the ends
    n = n < lo ? lo : n > hi ? hi : n;
    if (fabs(n - v) < step * 0.01) return false;
    char out[32];
    if (step >= 1) snprintf(out, sizeof out, "%d", (int)lround(n));
    else snprintf(out, sizeof out, "%g", round(n / step) * step);
    // Landing on the fallback's value unsets the key (its line leaves totk.ini), so the row follows the fallback again.
    apply(key, fallback && fabs(n - cfg_double(fallback)) < step * 0.01 ? "" : out);
    return true;
}

// ---- binding rows (the remapping rows of the Controls tab): a label and three cells, each its own nav item

// Text centred (left-aligned when centred is false) in [x0, x1] on a row from y to y + h, at the font size or smaller so
// a long name ("Нажатие правого стика", "Стрелка вправо") fits; under 65 % it is clipped instead.
static void fit_text(ImDrawList *dl, float x0, float x1, float y, float h, ImU32 col, const char *t, bool centred) {
    ImFont *font = ImGui::GetFont();
    float fs = ImGui::GetFontSize(), room = x1 - x0, tw = font->CalcTextSizeA(fs, FLT_MAX, 0, t).x;
    if (tw > room) {
        fs = fmaxf(fs * room / tw, fs * 0.65f);
        tw = font->CalcTextSizeA(fs, FLT_MAX, 0, t).x;
    }
    float x = centred && tw < room ? x0 + (room - tw) * 0.5f : x0;
    ImVec4 clip(x0, y, x1, y + h);
    dl->AddText(font, fs, ImVec2(x, y + (h - fs) * 0.5f), col, t, NULL, 0, &clip);
}

// The label column and the three cells of a binding row of width w.
static void bind_columns(float x, float w, float cx[3], float *cw) {
    float lw = floorf(w * 0.34f), gap = floorf(8 * g_scale);
    *cw = floorf((w - lw - gap * 3) / 3);
    for (int c = 0; c < 3; c++) cx[c] = x + lw + gap + c * (*cw + gap);
}

void opt_bind_header(UiTextId c0, UiTextId c1, UiTextId c2) {
    card_end();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x, cx[3], cw, fs = ImGui::GetFontSize() * 0.8f;
    bind_columns(p.x, w, cx, &cw);
    const UiTextId cols[3] = {c0, c1, c2};
    ImFont *font = ImGui::GetFont();
    for (int c = 0; c < 3; c++) {
        const char *t = menu_text(cols[c]);
        float tw = font->CalcTextSizeA(fs, FLT_MAX, 0, t).x;
        ImGui::GetWindowDrawList()->AddText(font, fs, ImVec2(cx[c] + (cw - tw) * 0.5f, p.y), theme::text_faint, t);
    }
    ImGui::Dummy(ImVec2(w, fs * 1.2f));
}

int opt_bind_row(const char *key, const char *label, UiTextId desc, const char *const cells[3], const bool enabled[3],
                 const char *note) {
    ImGui::PushID(key);
    ImVec2 p = ImGui::GetCursorScreenPos();
    float fs = ImGui::GetFontSize(), w = ImGui::GetContentRegionAvail().x, h = floorf(fs * 2.1f), cx[3], cw;
    card_row(p, w, h);
    bind_columns(p.x, w - 6 * g_scale, cx, &cw);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float r = 8 * g_scale, pad = 6 * g_scale, inset = 4 * g_scale;
    fit_text(dl, p.x + 18 * g_scale, cx[0] - fs * 0.3f, p.y, h, theme::text, label, false);
    int result = -1;
    bool row_foc = false, row_hov = false;
    for (int c = 0; c < 3; c++) {
        ImVec2 a(cx[c], p.y + inset), b(cx[c] + cw, p.y + h - inset);
        const char *t = cells[c] && cells[c][0] ? cells[c] : "-";
        if (!enabled[c]) {   // not a nav item: the cursor skips it
            dl->AddRect(a, b, theme::alpha(theme::line, 0.6f), r);
            fit_text(dl, a.x + pad, b.x - pad, a.y, b.y - a.y, theme::text_faint, t, true);
            continue;
        }
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(c);
        ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0, 0, 0, 0));   // the cell's own ring shows the selection
        bool clicked = ImGui::InvisibleButton("##cell", ImVec2(cw, b.y - a.y), ImGuiButtonFlags_EnableNav);
        ImGui::PopStyleColor();
        char id[80];
        snprintf(id, sizeof id, "%s#%d", key, c);
        bool to_key = g_focus_key[0] && !strcmp(id, g_focus_key);
        if (g_take_first || to_key) {
            ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
            ImGui::SetNavCursorVisible(true);
            if (g_take_first) ImGui::SetScrollY(0);
            else ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);
            g_take_first = false;
            if (to_key) g_focus_key[0] = 0;
        }
        if (ImGui::IsItemFocused()) snprintf(g_last_key, sizeof g_last_key, "%s", id);
        bool hov = ImGui::IsItemHovered(), foc = ImGui::IsItemFocused() && ImGui::GetCurrentContext()->NavCursorVisible;
        row_foc |= foc;
        row_hov |= hov;
        if (clicked) result = c;
        if (foc && (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false) ||
                    ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false)))
            result = 10 + c;
        dl->AddRectFilled(a, b, hov || foc ? theme::surface4 : theme::surface1, r);
        if (foc) theme::focus_ring(dl, a, b, r, g_scale);
        else dl->AddRect(a, b, hov ? theme::line_strong : theme::line, r);
        fit_text(dl, a.x + pad, b.x - pad, a.y, b.y - a.y, theme::text, t, true);
        ImGui::PopID();
    }
    char k[64];
    snprintf(k, sizeof k, "TOTK_%s", key);
    if (row_foc) desc_set(g_focus, menu_text(desc), k, NULL, NULL);
    if (row_hov) desc_set(g_hover, menu_text(desc), k, NULL, NULL);
    if (!g_first.text[0]) desc_set(g_first, menu_text(desc), k, NULL, NULL);
    if (note && (row_foc || row_hov)) {   // e.g. what moved here, after the description
        Desc &d = row_hov ? g_hover : g_focus;
        size_t n = strlen(d.text);
        snprintf(d.text + n, sizeof d.text - n, "\n\n%s", note);
    }
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(ImVec2(w, h));
    ImGui::PopID();
    return result;
}
