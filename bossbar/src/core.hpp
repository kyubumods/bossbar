// core.hpp - BossBar's model and placement, with no game in it, so a test can run it: the bars alive, how they fade and expire, and
// where each one goes on the screen.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "bossbar.h"

namespace bossbar {

constexpr size_t kMaxBars = 8;
constexpr size_t kMaxName = 47;
constexpr float kFadeInMs = 250.0f, kFadeOutMs = 500.0f;
constexpr float kTrailHoldMs = 400.0f;     // how long `trail` keeps the level from before a loss
constexpr float kTrailPerSecond = 0.6f;    // of a full bar, how fast it drains afterwards
constexpr float kFillMs = 1400.0f;         // a new bar fills from empty to full in this long (a part of it, in a part of the time)

inline float clamp01(float v) { return v != v ? 0.0f : v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

// The drawing (main.cpp) reads `name` and `shown` and leaves out a bar that is `leaving`; `trail`, `alpha` and `color` are kept here
// and not drawn.
struct Bar {
    uint32_t id = 0;
    std::string name;
    float fill = 0, trail = 0;            // 0 to 1: the level asked for, and the level before a loss, draining to `fill`
    float shown = 0;                      // 0 to 1: the level drawn; a new bar fills up to `fill` first (the loading animation)
    bool intro = true;
    float trail_hold_ms = 0;
    float color[4] = {0.78f, 0.10f, 0.10f, 1.0f};
    uint32_t timeout_ms = 0;
    float since_ms = 0;                   // since the last add or update
    float alpha = 0;                      // 0 to 1: rises while alive and falls once leaving; the bar is dropped at 0
    bool leaving = false;
};

class Bars {
public:
    // The fields of `d` that its `size` covers; false when it does not reach `color`.
    static bool read(const BbBarDef* d, std::string* name, float* fraction, float color[4], uint32_t* timeout) {
        if (!d || d->size < offsetof(BbBarDef, color) + sizeof d->color) return false;
        name->clear();
        if (d->name) name->assign(d->name, strnlen_(d->name, kMaxName));
        *fraction = clamp01(d->fraction);
        const bool unset = d->color[0] == 0.0f && d->color[1] == 0.0f && d->color[2] == 0.0f && d->color[3] == 0.0f;
        if (!unset)
            for (int i = 0; i < 4; ++i) color[i] = clamp01(d->color[i]);
        else {
            color[0] = 0.78f; color[1] = 0.10f; color[2] = 0.10f; color[3] = 1.0f;
        }
        *timeout = d->size >= offsetof(BbBarDef, timeout_ms) + sizeof d->timeout_ms ? d->timeout_ms : 0;
        return true;
    }

    uint32_t add(const BbBarDef* d) {
        Bar b;
        float frac = 0;
        if (!read(d, &b.name, &frac, b.color, &b.timeout_ms)) return 0;
        if (count() >= kMaxBars) return 0;
        b.id = ++next_;
        b.fill = frac;
        b.shown = b.trail = 0.0f;
        bars_.push_back(std::move(b));
        return bars_.back().id;
    }

    int update(uint32_t id, const BbBarDef* d) {
        Bar* b = find(id);
        if (!b) return 0;
        std::string name;
        float frac = 0, color[4];
        uint32_t timeout = 0;
        if (!read(d, &name, &frac, color, &timeout)) return 0;
        if (!b->intro && frac < b->shown) {   // a loss: `trail` keeps the old level for a moment
            b->trail = std::max(b->trail, b->shown);
            b->trail_hold_ms = kTrailHoldMs;
        }
        b->fill = frac;
        if (!b->intro) b->trail = std::max(b->trail, b->fill);
        b->name = name;
        std::memcpy(b->color, color, sizeof color);
        b->timeout_ms = timeout;
        b->since_ms = 0;
        b->leaving = false;
        return 1;
    }

    int remove(uint32_t id) {
        Bar* b = find(id);
        if (!b || b->leaving) return 0;
        b->leaving = true;
        return 1;
    }

    uint32_t count() const {
        uint32_t n = 0;
        for (const Bar& b : bars_) n += b.leaving ? 0 : 1;
        return n;
    }

    void clear() {
        for (Bar& b : bars_) b.leaving = true;
    }

    void advance(float dt_ms) {
        if (!(dt_ms > 0.0f)) return;
        for (Bar& b : bars_) {
            b.since_ms += dt_ms;
            if (b.timeout_ms && !b.leaving && b.since_ms > float(b.timeout_ms)) b.leaving = true;
            if (b.intro) {
                b.shown = std::min(b.fill, b.shown + dt_ms / kFillMs);
                b.trail = b.shown;
                if (b.shown >= b.fill) b.intro = false;
                b.alpha = b.leaving ? std::max(0.0f, b.alpha - dt_ms / kFadeOutMs) : std::min(1.0f, b.alpha + dt_ms / kFadeInMs);
                continue;
            }
            b.shown = b.fill;
            float drain_ms = dt_ms;   // what is left of the step once the hold is used up
            if (b.trail_hold_ms > 0.0f) {
                const float held = std::min(b.trail_hold_ms, dt_ms);
                b.trail_hold_ms -= held;
                drain_ms -= held;
            }
            if (drain_ms > 0.0f) b.trail = std::max(b.fill, b.trail - kTrailPerSecond * drain_ms / 1000.0f);
            b.alpha = b.leaving ? std::max(0.0f, b.alpha - dt_ms / kFadeOutMs) : std::min(1.0f, b.alpha + dt_ms / kFadeInMs);
        }
        bars_.erase(std::remove_if(bars_.begin(), bars_.end(), [](const Bar& b) { return b.leaving && b.alpha <= 0.0f; }), bars_.end());
    }

    const std::vector<Bar>& bars() const { return bars_; }
    bool empty() const { return bars_.empty(); }

private:
    static size_t strnlen_(const char* s, size_t max) {
        size_t n = 0;
        while (n < max && s[n]) ++n;
        return n;
    }
    Bar* find(uint32_t id) {
        for (Bar& b : bars_)
            if (b.id == id) return &b;
        return nullptr;
    }
    std::vector<Bar> bars_;
    uint32_t next_ = 0;
};

// ---- placement ----------------------------------------------------------------------------------------------------------
// Each bar is shown as a copy of the game's own life bar (the player's, top left of the HUD), stretched along x. The numbers below
// are in the HUD's pixels: the frame starts 1 pixel left of the bar's anchor, and stretching it by `length` makes it
// 117 * length + 1 pixels long, from that left end (the copy is lengthened in its middle, so its ends keep their shape).
// The name sits above the frame: `head` pixels from the name's top down to the anchor, worked out by the mod from the name's font.
constexpr float kAnchorToLeft = -1.0f;    // from the anchor to the frame's left end, along x
constexpr float kStretchedWidth = 117.0f; // the frame's length at length 1, less its first pixel
constexpr float kAnchorBelowTop = 23.0f;  // `head` until the mod has worked it out from the name's font
constexpr float kBarBelowAnchor = 37.0f;  // from the anchor down to the next bar's top, with a gap

struct Style {
    float length = 2.5f;       // the bar's length against the game's own bar
    float top_percent = 2.0f;  // the first bar's distance from the top, in percent of the screen's height
    float head = kAnchorBelowTop;
};

inline float clamp_length(float l) { return std::clamp(l != l ? 1.0f : l, 1.0f, 6.0f); }

// From the anchor to the middle of the frame, along x.
inline float anchor_to_middle(float length) { return kAnchorToLeft + (kStretchedWidth * clamp_length(length) + 1.0f) / 2.0f; }

// Where a bar goes: its anchor in screen pixels.
struct Place {
    const Bar* bar;
    float x, y;
};

// The bars that are shown (not leaving), top to bottom, centred on a screen of `width` x `height` pixels.
inline void place(const Bars& bars, float width, float height, const Style& style, std::vector<Place>& out) {
    out.clear();
    if (width < 16.0f || height < 16.0f) return;
    const float top = std::floor(height * std::clamp(style.top_percent, 0.0f, 50.0f) / 100.0f);
    const float x = std::floor(width / 2.0f - anchor_to_middle(style.length) + 0.5f);
    size_t row = 0;
    const float head = std::clamp(style.head != style.head ? kAnchorBelowTop : style.head, 0.0f, 200.0f);
    for (const Bar& b : bars.bars()) {
        if (b.leaving) continue;
        const float y = top + float(row++) * (head + kBarBelowAnchor);
        out.push_back({&b, x, std::floor(y + head)});
    }
}

}  // namespace bossbar
