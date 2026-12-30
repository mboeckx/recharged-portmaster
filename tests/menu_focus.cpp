// The focus a D-pad moves over the game's menus (menu_focus.h), on layouts like
// theirs, in front end units (y up).
#include "platform/menu_focus.h"

#include <cstdio>
#include <stdexcept>
#include <string>

using namespace mscharged::platform;
namespace {
unsigned checks{};
void Check(bool value, const std::string& what)
{
    ++checks;
    if (!value) throw std::runtime_error(what);
}
char ids[64];
FocusTarget At(int id, float x, float y, float half_x = 60, float half_y = 15, FocusKind kind = FocusKind::Normal)
{
    FocusTarget t;
    t.id = &ids[id], t.x = x, t.y = y, t.half_x = half_x, t.half_y = half_y, t.kind = kind;
    return t;
}
int On(const MenuFocus& focus) { return focus.Shown() ? int(static_cast<const char*>(focus.Shown()->id) - ids) : -1; }
using Menu = std::vector<FocusTarget>;
void Frame(MenuFocus& focus, const Menu& menu, unsigned held = 0, unsigned pressed = 0, double seconds = 1.0 / 60)
{
    int focused = 0;
    for (const auto& target : menu) focused += focus.Add(target);
    Check(focused <= 1, "two targets focused at once");
    focus.EndFrame(held, pressed, seconds);
}
void Tap(MenuFocus& focus, const Menu& menu, unsigned way, int to, const std::string& what)
{
    Frame(focus, menu, way, way);
    Check(On(focus) == to, what + ": on " + std::to_string(On(focus)) + ", not " + std::to_string(to));
    Frame(focus, menu);
}
// Every target can be reached from every other.
void AllReached(const Menu& menu, const std::string& what)
{
    for (const auto& start : menu) {
        std::vector<const FocusTarget*> open{&start};
        std::vector<const void*> seen{start.id};
        while (!open.empty()) {
            const FocusTarget from = *open.back();
            open.pop_back();
            for (unsigned way : {1u, 2u, 4u, 8u})
                if (const int to = NextFocus(menu, from, way);
                    to >= 0 && std::find(seen.begin(), seen.end(), menu[std::size_t(to)].id) == seen.end()) {
                    seen.push_back(menu[std::size_t(to)].id);
                    open.push_back(&menu[std::size_t(to)]);
                }
        }
        Check(seen.size() == menu.size(), what + ": not every button is reached");
    }
}
constexpr auto Back = FocusKind::Secondary;
} // namespace

int main()
try {
    // A list that leans to the right as it goes up, its back button in a corner.
    const Menu list{At(0, -330, -200, 70, 18, Back), At(1, 40, 120), At(2, 30, 70), At(3, 20, 20), At(4, 10, -30)};
    {
        MenuFocus focus;
        Check(On(focus) == -1, "a focus before any menu");
        Frame(focus, list);
        Check(On(focus) == 1, "the first button that is not BACK");
        Tap(focus, list, FocusDown, 2, "down the list");
        Tap(focus, list, FocusRight, 2, "right in a leaning list stays");
        Tap(focus, list, FocusDown, 3, "down again");
        Tap(focus, list, FocusUp, 2, "up");
        Tap(focus, list, FocusLeft, 0, "left to the corner's BACK");
        AllReached(list, "the list");
        // Held: it repeats after a while, then faster, and stops at the end.
        MenuFocus held;
        Frame(held, list);
        Frame(held, list, FocusDown, FocusDown);
        for (int n = 0; n < 20; ++n) Frame(held, list, FocusDown);
        Check(On(held) == 2, "a repeat too soon");
        for (int n = 0; n < 6; ++n) Frame(held, list, FocusDown);
        Check(On(held) == 3, "no first repeat");
        for (int n = 0; n < 60; ++n) Frame(held, list, FocusDown);
        Check(On(held) == 4 || On(held) == 0, "the end of the list");
        // A tap between two of the game's frames counts.
        MenuFocus tap;
        Frame(tap, list);
        Frame(tap, list, 0, FocusDown);
        Check(On(tap) == 2, "a tap between frames");
    }
    // Twelve captains in two rows, a side's button left and right, DONE, BACK.
    Menu captains;
    for (int n = 0; n < 12; ++n) captains.push_back(At(10 + n, -175.0f + 70.0f * float(n % 6), n < 6 ? 40.0f : -40.0f, 30, 30));
    AllReached(captains, "the captains");
    {
        MenuFocus focus;
        const auto sides = [](bool home, bool away) {
            Menu menu{At(30, -250, 100, 80, 30, home ? FocusKind::Normal : FocusKind::Preferred),
                      At(31, 250, 100, 80, 30, away ? FocusKind::Normal : FocusKind::Preferred),
                      At(0, -330, -200, 70, 18, Back)};
            return menu;
        };
        Frame(focus, sides(false, false));
        Check(On(focus) == 30, "the first side to choose for");
        Frame(focus, captains);
        Check(On(focus) == 10, "the first captain");
        Tap(focus, captains, FocusRight, 11, "right in the row");
        Tap(focus, captains, FocusDown, 17, "down the column");
        Tap(focus, captains, FocusDown, 17, "down at the bottom stays");
        Tap(focus, captains, FocusLeft, 16, "left in the row");
        Frame(focus, sides(true, false));
        Check(On(focus) == 31, "then the other side");
        Frame(focus, captains);
        Frame(focus, sides(true, true));
        Check(On(focus) == 31, "back where it was");
        auto done = sides(true, true);
        done.push_back(At(32, 330, -200, 70, 18, FocusKind::Preferred));
        AllReached(done, "the sides and DONE");
        Frame(focus, done);
        Check(On(focus) == 32, "DONE takes the focus as it appears");
        Tap(focus, done, FocusLeft, 0, "left along the bottom");
        Frame(focus, done);
        Check(On(focus) == 0, "DONE takes it only as it appears");
        // An idle button is none.
        auto idle = captains;
        idle[1].kind = FocusKind::Idle;
        MenuFocus skip;
        Frame(skip, idle);
        Tap(skip, idle, FocusRight, 12, "past an idle button");
    }
    // The volume bars: a - and + in each of three rows, DONE below.
    const Menu bars{At(0, -330, -200, 70, 18, Back), At(1, -60, 90, 15, 15), At(2, 200, 90, 15, 15), At(3, -60, 30, 15, 15),
                    At(4, 200, 30, 15, 15), At(5, -60, -30, 15, 15), At(6, 200, -30, 15, 15), At(7, 330, -200, 70, 18)};
    {
        AllReached(bars, "the bars");
        MenuFocus focus;
        Frame(focus, bars);
        Tap(focus, bars, FocusRight, 2, "from - to +");
        Tap(focus, bars, FocusDown, 4, "down the + buttons");
        Tap(focus, bars, FocusLeft, 3, "back to -");
    }
    // What had the focus goes: the nearest of the same menu gets it.
    {
        MenuFocus focus;
        const Menu stadium{At(0, -330, -200, 70, 18, Back), At(1, -300, 0, 20, 30, Back), At(2, 300, 0, 20, 30, Back),
                           At(3, 330, -200, 70, 18)};
        Frame(focus, stadium);
        Check(On(focus) == 3, "PLAY before the arrows");
        Frame(focus, Menu(stadium.begin(), stadium.end() - 1));
        Check(On(focus) == 2, "the nearest when PLAY goes");
        AllReached(stadium, "the stadiums");
        // Nothing asked for a while: no frame is drawn, and the focus is kept.
        for (int n = 0; n < 10; ++n) Frame(focus, {});
        Check(On(focus) == -1, "drawn over no menu");
        Frame(focus, stadium);
        Check(On(focus) == 2, "kept over a pause");
        focus.Forget(&ids[2]);
        Check(On(focus) == -1, "a button that is no more");
        Frame(focus, stadium);
        Check(On(focus) >= 0, "a focus again");
    }
    std::printf("Menu focus: %u checks passed\n", checks);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "FAILED: %s\n", error.what());
    return 1;
}
