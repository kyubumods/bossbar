// BossBar's model and placement (core.hpp): no game.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include "core.hpp"

using namespace bossbar;

static BbBarDef def(const char* name, float fraction, uint32_t timeout = 0) {
    BbBarDef d = {};
    d.size = sizeof d;
    d.name = name;
    d.fraction = fraction;
    d.timeout_ms = timeout;
    return d;
}

TEST_CASE("a bar is added, updated, removed, and fades out before it goes") {
    Bars b;
    BbBarDef d = def("Dragon", 1.0f);
    const uint32_t id = b.add(&d);
    CHECK(id == 1);
    CHECK(b.count() == 1);
    b.advance(250.0f);
    CHECK(b.bars()[0].alpha == doctest::Approx(1.0f));
    d.fraction = 0.5f;
    CHECK(b.update(id, &d) == 1);
    CHECK(b.bars()[0].fill == doctest::Approx(0.5f));
    CHECK(b.remove(id) == 1);
    CHECK(b.remove(id) == 0);
    CHECK(b.count() == 0);
    CHECK_FALSE(b.empty());          // still fading
    b.advance(600.0f);
    CHECK(b.empty());
    CHECK(b.update(id, &d) == 0);    // gone
}

TEST_CASE("a bar that is not updated within its timeout leaves by itself; an update keeps it") {
    Bars b;
    BbBarDef d = def("X", 1.0f, 1000);
    const uint32_t id = b.add(&d);
    b.advance(800.0f);
    b.update(id, &d);
    b.advance(800.0f);
    CHECK(b.count() == 1);
    b.advance(300.0f);
    CHECK(b.count() == 0);
    // an update brings a fading bar back
    CHECK(b.update(id, &d) == 1);
    CHECK(b.count() == 1);
}

TEST_CASE("no timeout means the bar stays") {
    Bars b;
    BbBarDef d = def("X", 1.0f, 0);
    b.add(&d);
    b.advance(100000.0f * 0.001f);
    for (int i = 0; i < 100; ++i) b.advance(100.0f);
    CHECK(b.count() == 1);
}

TEST_CASE("at most 8 bars; a definition too small is refused") {
    Bars b;
    BbBarDef d = def("X", 1.0f);
    for (size_t i = 0; i < kMaxBars; ++i) CHECK(b.add(&d) != 0);
    CHECK(b.add(&d) == 0);
    BbBarDef small = {};
    small.size = 8;
    Bars c;
    CHECK(c.add(&small) == 0);
    CHECK(c.add(nullptr) == 0);
}

TEST_CASE("a fraction outside 0..1, or not a number, is clamped") {
    Bars b;
    BbBarDef d = def("X", 5.0f);
    b.add(&d);
    CHECK(b.bars()[0].fill == 1.0f);
    d.fraction = -2.0f;
    b.update(1, &d);
    CHECK(b.bars()[0].fill == 0.0f);
    d.fraction = std::nanf("");
    b.update(1, &d);
    CHECK(b.bars()[0].fill == 0.0f);
}

TEST_CASE("the name is copied and cut at 47 characters") {
    Bars b;
    std::string long_name(100, 'a');
    BbBarDef d = def(long_name.c_str(), 1.0f);
    b.add(&d);
    CHECK(b.bars()[0].name.size() == kMaxName);
}

TEST_CASE("a loss leaves a trail that holds, then drains to the fill") {
    Bars b;
    BbBarDef d = def("X", 1.0f);
    const uint32_t id = b.add(&d);
    b.advance(2000.0f);   // the fill-up is over
    d.fraction = 0.4f;
    b.update(id, &d);
    CHECK(b.bars()[0].fill == doctest::Approx(0.4f));
    CHECK(b.bars()[0].trail == doctest::Approx(1.0f));
    b.advance(300.0f);
    CHECK(b.bars()[0].trail == doctest::Approx(1.0f));   // held
    b.advance(1500.0f);
    CHECK(b.bars()[0].trail == doctest::Approx(0.4f));
    d.fraction = 0.9f;                                    // a heal: no trail below the fill
    b.update(id, &d);
    CHECK(b.bars()[0].trail >= b.bars()[0].fill);
}

TEST_CASE("a new bar fills up from empty to its level, then follows updates at once") {
    Bars b;
    BbBarDef d = def("X", 1.0f);
    const uint32_t id = b.add(&d);
    CHECK(b.bars()[0].shown == 0.0f);
    b.advance(700.0f);
    CHECK(b.bars()[0].shown == doctest::Approx(0.5f));
    CHECK(b.bars()[0].trail == doctest::Approx(0.5f));
    b.advance(1000.0f);
    CHECK(b.bars()[0].shown == doctest::Approx(1.0f));
    d.fraction = 0.3f;
    b.update(id, &d);
    b.advance(16.0f);
    CHECK(b.bars()[0].shown == doctest::Approx(0.3f));
    Bars c;   // a bar added at half fills only to half, in half the time
    BbBarDef h = def("X", 0.5f);
    c.add(&h);
    c.advance(800.0f);
    CHECK(c.bars()[0].shown == doctest::Approx(0.5f));
}

TEST_CASE("the bars are centred, stacked from the top, and a leaving bar gives up its place") {
    Bars b;
    std::vector<Place> out;
    place(b, 1920, 1080, Style(), out);
    CHECK(out.empty());
    BbBarDef d = def("Dragon", 1.0f);
    const uint32_t first = b.add(&d);
    BbBarDef e = def("Second", 0.5f);
    b.add(&e);
    b.advance(100.0f);
    Style s;
    s.length = 3.0f;
    s.top_percent = 10.0f;
    place(b, 1920, 1080, s, out);
    REQUIRE(out.size() == 2);
    CHECK(std::fabs(out[0].x + anchor_to_middle(3.0f) - 960.0f) <= 0.5f);
    CHECK(out[0].y == doctest::Approx(108.0f + kAnchorBelowTop));
    CHECK(out[1].y - out[0].y == doctest::Approx(kAnchorBelowTop + kBarBelowAnchor));
    CHECK(out[0].bar->name == "Dragon");
    b.remove(first);
    place(b, 1920, 1080, s, out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].bar->name == "Second");
    CHECK(out[0].y == doctest::Approx(108.0f + kAnchorBelowTop));
}

TEST_CASE("the length and the top are kept within bounds; length 1 is the game's own bar") {
    CHECK(anchor_to_middle(1.0f) == doctest::Approx(58.0f));
    CHECK(anchor_to_middle(100.0f) == doctest::Approx(anchor_to_middle(6.0f)));
    CHECK(anchor_to_middle(0.0f) == doctest::Approx(anchor_to_middle(1.0f)));
    Bars b;
    BbBarDef d = def("X", 1.0f);
    b.add(&d);
    Style s;
    s.top_percent = -5.0f;
    std::vector<Place> out;
    place(b, 1280, 720, s, out);
    REQUIRE(out.size() == 1);
    CHECK(out[0].y == doctest::Approx(kAnchorBelowTop));
    s.head = 40.0f;   // a bigger name pushes the bar down, and the next row with it
    BbBarDef e = def("Y", 1.0f);
    b.add(&e);
    place(b, 1280, 720, s, out);
    REQUIRE(out.size() == 2);
    CHECK(out[0].y == doctest::Approx(40.0f));
    CHECK(out[1].y - out[0].y == doctest::Approx(40.0f + kBarBelowAnchor));
}
