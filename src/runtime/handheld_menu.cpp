#include "runtime/handheld_menu.h"

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <iterator>

namespace mscharged::runtime {
namespace {
constexpr ImU32 kGold = IM_COL32(255, 200, 60, 255);
constexpr ImU32 kWhite = IM_COL32(255, 255, 255, 255);

float Width(ImFont* font, float size, const std::string& text)
{
    return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str()).x;
}
void Text(ImDrawList* draw, ImFont* font, float size, float x, float y, ImU32 colour, const std::string& text)
{
    draw->AddText(font, size, {x + 1.0f, y + 1.0f}, IM_COL32(0, 0, 0, 200), text.c_str());
    draw->AddText(font, size, {x, y}, colour, text.c_str());
}
void Arrow(ImDrawList* draw, float x, float middle, float half, bool right)
{
    const float tip = right ? x + half : x - half;
    // (Its corners clockwise, as ImGui fills them.)
    if (right) draw->AddTriangleFilled({x, middle - half}, {tip, middle}, {x, middle + half}, kGold);
    else draw->AddTriangleFilled({x, middle - half}, {x, middle + half}, {tip, middle}, kGold);
}
} // namespace

void HandheldMenu::Open()
{
    open_ = true;
    lit_ = 0;
    change_.reset();
    back_ = false;
}

void HandheldMenu::SetPage(std::string title, std::vector<Item> items, std::string hint)
{
    title_ = std::move(title);
    items_ = std::move(items);
    hint_ = std::move(hint);
}

void HandheldMenu::Draw(ImDrawList* draw, ImFont* font, const Picture& picture)
{
    placed_.clear();
    if (!open_ || items_.empty()) return;
    const int count = int(items_.size());
    lit_ = std::clamp(lit_, 0, count - 1);
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadDown) || ImGui::IsKeyPressed(ImGuiKey_DownArrow)) lit_ = (lit_ + 1) % count;
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadUp) || ImGui::IsKeyPressed(ImGuiKey_UpArrow))
        lit_ = (lit_ + count - 1) % count;
    const bool value = !items_[std::size_t(lit_)].value.empty();
    if (value && (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadLeft) || ImGui::IsKeyPressed(ImGuiKey_LeftArrow)))
        change_ = {lit_, -1};
    if (value && (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight) || ImGui::IsKeyPressed(ImGuiKey_RightArrow)))
        change_ = {lit_, 1};
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false) || ImGui::IsKeyPressed(ImGuiKey_Enter, false))
        change_ = {lit_, 0};
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, false)
        || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        back_ = true;

    // The title, the items and the line under them share the picture's height.
    const float row = std::min(picture.height * 0.086f, picture.height * 0.9f / float(count + 2));
    const float width = std::min(picture.width * 0.88f, row * 15.0f), pad = row * 0.45f;
    const float height = row * float(count + 2) + pad;
    const float x0 = std::round(picture.x + (picture.width - width) * 0.5f), x1 = x0 + width;
    const float y0 = std::round(picture.y + (picture.height - height) * 0.5f);
    draw->AddRectFilled({picture.x, picture.y}, {picture.x + picture.width, picture.y + picture.height},
                        IM_COL32(0, 0, 0, 130));
    draw->AddRectFilled({x0, y0}, {x1, y0 + height}, IM_COL32(16, 26, 38, 245), row * 0.25f);
    draw->AddRect({x0, y0}, {x1, y0 + height}, kGold, row * 0.25f, 0, 2.0f);
    const float full = std::round(row * 0.62f);
    Text(draw, font, full, x0 + pad, y0 + (row - full) * 0.5f, kGold, title_);
    for (int n = 0; n < count; ++n)
    {
        const Item& item = items_[std::size_t(n)];
        const bool lit = n == lit_;
        const float top = y0 + row * float(n + 1), middle = top + row * 0.5f;
        if (lit) draw->AddRectFilled({x0 + 4.0f, top + 1.0f}, {x1 - 4.0f, top + row - 1.0f}, IM_COL32(52, 92, 128, 255), 4.0f);
        // The value at the right between its arrows, the label in the rest,
        // smaller where it would run into it.
        const float arrow = row * 0.22f;
        const float valueWidth = item.value.empty() ? 0.0f : Width(font, full, item.value);
        const float valueRight = x1 - pad - arrow * 1.8f, valueLeft = valueRight - valueWidth;
        const float room = (item.value.empty() ? x1 - pad : valueLeft - arrow * 1.8f - pad) - (x0 + pad);
        const float wide = Width(font, full, item.label);
        const float size = wide > room ? std::floor(full * room / wide) : full;
        Text(draw, font, size, x0 + pad, middle - size * 0.5f, kWhite, item.label);
        if (!item.value.empty())
        {
            Text(draw, font, full, valueLeft, middle - full * 0.5f, lit ? kGold : IM_COL32(205, 214, 222, 255), item.value);
            if (lit)
            {
                Arrow(draw, valueLeft - arrow * 0.6f, middle, arrow, false);
                Arrow(draw, valueRight + arrow * 0.6f, middle, arrow, true);
            }
        }
        placed_.push_back({x0 + pad, x0 + pad + Width(font, size, item.label), valueLeft, valueRight});
    }
    const float wide = Width(font, full * 0.8f, hint_), space = width - 2.0f * pad;
    const float small = wide > space ? full * 0.8f * space / wide : full * 0.8f;
    Text(draw, font, small, x0 + pad, y0 + row * float(count + 1) + (row - small) * 0.5f, IM_COL32(170, 184, 196, 255), hint_);
}

bool MenuFocusShown(const ChargedMenuSnapshot& menu)
{
    return std::any_of(std::begin(menu.focus), std::end(menu.focus), [](const auto& focus) { return focus.shown != 0; });
}

void DrawMenuFocus(ImDrawList* draw, const ChargedMenuSnapshot& menu, const HandheldMenu::Picture& picture,
                   double seconds)
{
    const float unitUp = picture.height / (menu.fe_height > 0.0f ? menu.fe_height : 448.0f);
    const float unitAcross = menu.fe_width > 0.0f ? picture.width / menu.fe_width : unitUp;
    const float middleX = picture.x + picture.width * 0.5f, middleY = picture.y + picture.height * 0.5f;
    // It breathes, so it shows on any of the game's colours.
    const float light = 0.5f + 0.5f * float(std::cos(std::fmod(seconds, 1.2) / 1.2 * 6.283185307));
    const ImU32 gold = IM_COL32(255, int(190.0f + 45.0f * light), int(40.0f + 110.0f * light), 255);
    const float thick = std::max(2.0f, 3.0f * unitUp);
    for (const auto& focus : menu.focus)
    {
        if (!focus.shown) continue;
        // A little outside the button, but on the picture.
        const float mx = (focus.x[0] + focus.x[2]) * 0.5f, my = (focus.y[0] + focus.y[2]) * 0.5f;
        ImVec2 corner[4];
        for (int n = 0; n < 4; ++n)
        {
            corner[n].x = std::clamp(middleX + (focus.x[n] + (focus.x[n] > mx ? 3.0f : -3.0f)) * unitAcross,
                                     picture.x + thick, picture.x + picture.width - thick);
            corner[n].y = std::clamp(middleY - (focus.y[n] + (focus.y[n] > my ? 3.0f : -3.0f)) * unitUp,
                                     picture.y + thick, picture.y + picture.height - thick);
        }
        draw->AddPolyline(corner, 4, IM_COL32(0, 0, 0, 200), ImDrawFlags_Closed, thick * 2.0f);
        draw->AddPolyline(corner, 4, gold, ImDrawFlags_Closed, thick);
    }
}

} // namespace mscharged::runtime
