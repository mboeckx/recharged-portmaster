#pragma once
// The game's own menus without a pointer, for a pad without sticks (tweak
// patch 0146): the buttons a menu asked about in a frame are its targets, one
// of them has the focus, and the D-pad moves it to the nearest one that way.
// Nothing of a menu moves. No game types here: menu_snapshot.cpp feeds it.
#include <algorithm>
#include <cmath>
#include <vector>

namespace mscharged::platform {
enum FocusDirection : unsigned { FocusUp = 1, FocusDown = 2, FocusLeft = 4, FocusRight = 8 };
// As mscharged_tweaks.h's MSCHARGED_MENU_TARGET_*.
enum class FocusKind { Normal, Idle, Preferred, Secondary };

struct FocusTarget {
    const void* id{};
    float x{}, y{};              // its middle, y up
    float half_x{}, half_y{};    // half its size, upright
    FocusKind kind = FocusKind::Normal;
    float corner_x[4]{}, corner_y[4]{}; // as it leans
};

// The target `direction` leads to from `from`, or -1. First those that lie that
// way more than across (or beside it); then anything past its edge that way, so
// a lone button in a corner is reached too.
inline int NextFocus(const std::vector<FocusTarget>& targets, const FocusTarget& from, unsigned direction)
{
    const bool across = direction == FocusLeft || direction == FocusRight;
    const float sign = direction == FocusRight || direction == FocusUp ? 1.0f : -1.0f;
    for (const bool loose : {false, true}) {
        int best = -1;
        float best_score = 0;
        for (int n = 0; n < int(targets.size()); ++n) {
            const FocusTarget& to = targets[std::size_t(n)];
            if (to.id == from.id) continue;
            const float along = sign * (across ? to.x - from.x : to.y - from.y);
            const float aside = std::fabs(across ? to.y - from.y : to.x - from.x);
            const float from_along = across ? from.half_x : from.half_y, to_along = across ? to.half_x : to.half_y;
            const float gap_along = std::max(0.0f, along - from_along - to_along);
            const float gap_aside = std::max(0.0f, aside - (across ? from.half_y + to.half_y : from.half_x + to.half_x));
            if (along <= 2.0f) continue;
            if (loose ? along <= from_along : gap_aside > 0.0f && along < aside) continue;
            const float score = gap_along + 0.1f * along + 2.0f * gap_aside + 0.3f * aside;
            if (best < 0 || score < best_score) best = n, best_score = score;
        }
        if (best >= 0) return best;
    }
    return -1;
}

// One player's focus. A frame: Add each target as the menu asks about it (the
// answer: whether it has the focus), then EndFrame.
class MenuFocus {
public:
    static constexpr double kFirstRepeat = 0.4, kRepeat = 0.14; // seconds
    static constexpr int kShownFrames = 4; // stays drawn over frames no menu ran in

    bool Add(const FocusTarget& target)
    {
        if (target.half_x > 0.0f && target.half_y > 0.0f && target.kind != FocusKind::Idle) {
            const int known = Find(now_, target.id);
            if (known < 0) now_.push_back(target);
            else now_[std::size_t(known)] = target;
            return target.id == focus_.id;
        }
        return false;
    }

    // `held`: the D-pad now; `pressed`: what went down since the last frame.
    void EndFrame(unsigned held, unsigned pressed, double seconds)
    {
        const unsigned direction = Direction(held, pressed, seconds);
        if (now_.empty()) {
            // No menu, or one on its way in or out: the focus waits.
            if (shown_ > 0) --shown_;
            return;
        }
        before_.swap(targets_);
        targets_.swap(now_);
        now_.clear();
        const int current = Find(targets_, focus_.id);
        int next = current >= 0 ? current : Choose();
        // A button that is the next thing to press takes the focus as it appears.
        bool called = false;
        for (int n = 0; n < int(targets_.size()) && !called; ++n)
            if (targets_[std::size_t(n)].kind == FocusKind::Preferred && Find(before_, targets_[std::size_t(n)].id) < 0)
                next = n, called = true;
        Take(targets_[std::size_t(next)]);
        // (A press meant for what was lit a moment ago moves nothing else.)
        if (direction != 0 && next == current)
            if (const int to = NextFocus(targets_, focus_, direction); to >= 0) Take(targets_[std::size_t(to)]);
        shown_ = kShownFrames;
    }

    // The button is no more: another may get its address.
    void Forget(const void* id)
    {
        if (focus_.id == id) focus_.id = nullptr;
        const auto same = [id](const FocusTarget& target) { return target.id == id; };
        std::erase_if(now_, same);
        std::erase_if(targets_, same);
        std::erase_if(past_, same);
    }

    // The focused target while a menu shows, or null.
    const FocusTarget* Shown() const { return shown_ > 0 && focus_.id ? &focus_ : nullptr; }

private:
    static int Find(const std::vector<FocusTarget>& list, const void* id)
    {
        for (int n = 0; id && n < int(list.size()); ++n)
            if (list[std::size_t(n)].id == id) return n;
        return -1;
    }

    unsigned Direction(unsigned held, unsigned pressed, double seconds)
    {
        for (const unsigned way : {FocusUp, FocusDown, FocusLeft, FocusRight})
            if (pressed & way) {
                repeating_ = way;
                wait_ = kFirstRepeat;
                return way;
            }
        if (!(held & repeating_)) repeating_ = 0;
        if (repeating_ == 0 || (wait_ -= seconds) > 0) return 0;
        wait_ = kRepeat;
        return repeating_;
    }

    // Where the focus goes when what had it went. The same menu: the nearest.
    // Another: where it was last there, else the menu's first button that is
    // neither its back button, a page's arrow nor a scroll bar's.
    int Choose() const
    {
        bool same = false;
        for (const auto& target : targets_) same = same || Find(before_, target.id) >= 0;
        if (same && !past_.empty()) {
            const FocusTarget& old = past_.back();
            int best = 0;
            float nearest = 0;
            for (int n = 0; n < int(targets_.size()); ++n) {
                const FocusTarget& to = targets_[std::size_t(n)];
                const float distance = std::hypot(to.x - old.x, to.y - old.y);
                if (n == 0 || distance < nearest) best = n, nearest = distance;
            }
            return best;
        }
        for (auto old = past_.rbegin(); old != past_.rend(); ++old) {
            if (const int known = Find(targets_, old->id); known >= 0) return known;
        }
        for (int n = 0; n < int(targets_.size()); ++n)
            if (targets_[std::size_t(n)].kind != FocusKind::Secondary) return n;
        return 0;
    }

    void Take(const FocusTarget& target)
    {
        const bool moved = target.id != focus_.id;
        focus_ = target;
        if (moved) std::erase_if(past_, [&](const FocusTarget& old) { return old.id == target.id; });
        else if (!past_.empty()) past_.pop_back();
        past_.push_back(target);
        if (past_.size() > 24) past_.erase(past_.begin());
    }

    FocusTarget focus_{};
    std::vector<FocusTarget> now_, targets_, before_, past_; // before_: targets_ a frame ago
    unsigned repeating_ = 0;
    double wait_ = 0;
    int shown_ = 0;
};
} // namespace mscharged::platform
