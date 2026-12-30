#pragma once

#include "platform/menu_snapshot.h"

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

struct ImDrawList;
struct ImFont;

namespace mscharged::runtime {

// What a program without Recharged's menus (a handheld's, cmake/
// HandheldProgram.cmake) draws over the game: the frame around the button a
// pad without sticks has the focus on, and a page of settings on SELECT. Drawn
// in the host overlay's ImGui frame (HostOverlay::SetLayer).
class HandheldMenu {
public:
    struct Item {
        std::string label;
        std::string value; // empty: a button
    };
    // The picture in the overlay's surface pixels.
    struct Picture {
        float x, y, width, height;
    };

    bool IsOpen() const { return open_; }
    void Open();
    void Close() { open_ = false; }
    // The page's title, its items (each frame: their values change) and the line under them.
    void SetPage(std::string title, std::vector<Item> items, std::string hint);
    // An item changed since the last call: its number, and -1 or 1 (left or
    // right), or 0 for A.
    std::optional<std::pair<int, int>> TakeChange() { return std::exchange(change_, std::nullopt); }
    // B, START: the page wants to close.
    bool TakeBack() { return std::exchange(back_, false); }

    // The page; its keys are ImGui's (MenuInput feeds them).
    void Draw(ImDrawList* draw, ImFont* font, const Picture& picture);
    // Where the last Draw put an item's label and value: left and right edges.
    struct Placed {
        float label_left, label_right, value_left, value_right;
    };
    const std::vector<Placed>& LastPlaced() const { return placed_; }

private:
    bool open_ = false;
    int lit_ = 0;
    std::string title_, hint_;
    std::vector<Item> items_;
    std::vector<Placed> placed_;
    std::optional<std::pair<int, int>> change_;
    bool back_ = false;
};

// Whether a player without a pointer has the focus on one of the game's
// buttons, and the frame around it. `seconds`: a clock it breathes with.
bool MenuFocusShown(const ChargedMenuSnapshot& menu);
void DrawMenuFocus(ImDrawList* draw, const ChargedMenuSnapshot& menu, const HandheldMenu::Picture& picture,
                   double seconds);

} // namespace mscharged::runtime
