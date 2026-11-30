// BossBar: health bars at the top of the screen. Any mod can put one up through the `bossbar:bars` interface (api/bossbar.h); the
// mod itself knows nothing about bosses.
//
// How it draws: each bar is a copy of the game's own life bar (the player's, top left of the HUD), made with ui_node_clone, the
// game's own clone, the way the game makes the party's bars. The copy sits in the HUD's scene, so the game draws it with the HUD: the same frame, fill and
// text, in the game's font. The copy is lengthened in its middle (ui_node_stretch, the engine's own
// stretch): every point right of a shape's middle moves further right, so the ends keep their shape. The name is a copy of the text of
// the banner that shows a region's name when the player enters it, in its font, at `name_size` of its size, centred over the bar.
// Each frame, on the main thread before the game updates, the mod places the copies, fills them and sets their names.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "core.hpp"
#include "kyubu.hpp"

namespace {

kyubu::Mod* g_mod = nullptr;
std::mutex g_mu;
bossbar::Bars g_bars;
bossbar::Style g_style;
bool g_debug = false;

// ---- the game's scene ---------------------------------------------------------------------------------------------------
// Every node is the game's own; the mod reaches and changes them with the loader's ui_* calls, on the main thread.
bool g_warned = false;

// The life bar's pivot, as the game's interface has it: its origin, from which its children are placed, is its anchor less this.
constexpr float kPivotX = -56.25f, kPivotY = -37.5f;
// The name's place. In the banner's font the capitals' top is at the text's anchor, the baseline 0.47 of the font's size below it,
// and the descenders go 0.2 of the size further. The frame's top is 10 pixels below the life bar's class text.
constexpr float kBaselineBelowAnchor = 0.47f, kDescender = 0.2f;
constexpr float kFrameTopBelowClass = 10.0f, kNameGap = 2.0f;

KyubuUiNode empty_node() {
    KyubuUiNode n = {};
    n.size = sizeof n;
    return n;
}

// A node the game keeps ("life_bar", "land_name"), or 0 before the game made it.
uintptr_t game_node(const char* key) {
    KyubuUiNode n = empty_node();
    return g_mod->ui_node_game(key, &n) == KY_OK ? n.node : 0;
}

// Calls fn on every direct child of `node` (the game's texts come in pairs: the outline, then the fill).
template <typename Fn>
void each_child(uintptr_t node, Fn fn) {
    KyubuUiNode parent = empty_node();
    if (g_mod->ui_node_get(node, &parent) != KY_OK) return;
    for (uint32_t i = 0; i < parent.children; ++i) {
        KyubuUiNode c = empty_node();
        if (g_mod->ui_node_child(node, i, &c) == KY_OK) fn(c);
    }
}

KyubuUiTransform transform_of(uintptr_t node) {
    KyubuUiTransform t = {};
    t.size = sizeof t;
    if (g_mod->ui_node_transform_get(node, &t) != KY_OK) t.fields = 0;
    return t;
}

// Puts a node's anchor at x, y, in its parent's units.
void move_to(uintptr_t node, float x, float y) {
    KyubuUiTransform t = {};
    t.size = sizeof t;
    t.fields = KY_UI_ANCHOR;
    t.x = x;
    t.y = y;
    g_mod->ui_node_transform_set(node, t);
}

void scale_x(uintptr_t node, float sx) {
    KyubuUiTransform t = {};
    t.size = sizeof t;
    t.fields = KY_UI_SCALE;
    t.scale_x = sx;
    t.scale_y = 1.0f;
    g_mod->ui_node_transform_set(node, t);
}

// One copy of the life bar, kept for good once made and hidden when no bar uses it.
struct Title {
    uintptr_t node;
    float pixels, stroke;   // the banner's own font size and outline
};
struct Slot {
    uintptr_t node = 0, fill = 0;
    std::vector<Title> titles;       // the name, in the banner's font (outline, then fill)
    float lengthened = 0;            // pixels added in the middle so far
    float name_size = 0;             // the size the titles were last given
    float name_y = 0;
    std::string name;
    bool visible = false, texts_set = false;
};
std::vector<Slot> g_slots;
uintptr_t g_template = 0;
uint32_t g_frames = 0;
float g_name_size = 0.6f;

// Sets the titles' font size: `size` times the banner's.
void size_titles(Slot& s, float size) {
    for (const Title& t : s.titles) {
        KyubuUiTextStyle style = {};
        style.size = sizeof style;
        style.fields = KY_UI_TEXT_PIXEL_SIZE | KY_UI_TEXT_OUTLINE;
        style.pixel_size = t.pixels * size;
        style.outline = t.stroke * size;
        g_mod->ui_text_style_set(t.node, style);
    }
    s.name_size = size;
}

bool make_slot(Slot& s) {
    KyubuUiNode tmpl = empty_node();
    if (g_mod->ui_node_get(g_template, &tmpl) != KY_OK) return false;
    if (g_mod->ui_node_clone(g_template, tmpl.parent, &s.node) != KY_OK || !s.node) return false;
    s.fill = 0;
    each_child(s.node, [&](const KyubuUiNode& c) {
        if (!std::strcmp(c.name, "bar")) s.fill = c.node;
        if (!std::strcmp(c.name, "class")) {
            const KyubuUiTransform t = transform_of(c.node);
            if (t.fields & KY_UI_ANCHOR) s.name_y = t.y;
        }
    });
    // the name: a copy of each text of the region banner's `name` (its outline and its fill), under the bar's copy
    if (const uintptr_t land = game_node("land_name")) {
        each_child(land, [&](const KyubuUiNode& c) {
            if (std::strcmp(c.name, "name") || !(c.flags & KY_UI_NODE_TEXT)) return;
            KyubuUiTextStyle banner = {};
            banner.size = sizeof banner;
            if (g_mod->ui_text_style_get(c.node, &banner) != KY_OK) return;
            uintptr_t copy = 0;
            if (g_mod->ui_node_clone(c.node, s.node, &copy) != KY_OK || !copy) return;
            scale_x(copy, 1.0f);
            KyubuUiTextStyle style = {};
            style.size = sizeof style;
            style.fields = KY_UI_TEXT_CENTRE;
            style.centre = 1;
            g_mod->ui_text_style_set(copy, style);
            s.titles.push_back({copy, banner.pixel_size, banner.outline});
        });
    }
    if (s.titles.empty()) g_mod->warn("bossbar: the region banner's text was not found: the name is not shown");
    if (g_debug) g_mod->info("bossbar: copied the life bar: node %p, fill %p, %u title text(s)", reinterpret_cast<void*>(s.node),
                             reinterpret_cast<void*>(s.fill), unsigned(s.titles.size()));
    return true;
}

void show_bars() {
    const uintptr_t tmpl = game_node("life_bar");   // the player's life bar, the one the game fills
    if (!tmpl) return;
    if (tmpl != g_template) {   // a new scene (or the first one): the old copies went with the old one
        g_template = tmpl;
        g_slots.clear();
    }
    KyubuRenderData rd{};
    float width = 1024.0f, height = 768.0f;
    if (g_mod->render_get(&rd) == KY_OK && rd.width && rd.height) {
        width = float(rd.width);
        height = float(rd.height);
    }
    std::lock_guard<std::mutex> lock(g_mu);
    std::vector<bossbar::Place> places;
    bossbar::place(g_bars, width, height, g_style, places);
    while (g_slots.size() < places.size()) {
        g_slots.emplace_back();
        if (!make_slot(g_slots.back())) {
            g_slots.pop_back();
            if (!g_warned) {
                g_warned = true;
                g_mod->warn("bossbar: cannot copy the game's life bar: no bar is shown");
            }
            break;
        }
    }
    for (size_t i = 0; i < g_slots.size(); ++i) {
        Slot& s = g_slots[i];
        if (i >= places.size()) {
            if (s.visible) g_mod->ui_node_set_visible(s.node, false);
            s.visible = false;
            continue;
        }
        const bossbar::Place& p = places[i];
        const float len = bossbar::clamp_length(g_style.length);
        move_to(s.node, float(p.x), float(p.y));
        const float want = bossbar::kStretchedWidth * (len - 1.0f);
        if (std::fabs(want - s.lengthened) > 0.01f) {
            g_mod->ui_node_stretch(s.node, want - s.lengthened, 0.0f);
            s.lengthened = want;
        }
        if (s.fill) scale_x(s.fill, p.bar->shown);   // the game fills its own bar the same way
        if (!s.texts_set || p.bar->name != s.name) {
            s.name = p.bar->name;
            g_mod->ui_node_set_text(s.node, "name", s.name.c_str());   // every node of that name in the copy, as the game does
        }
        if (!s.texts_set) {
            g_mod->ui_node_set_text(s.node, "info", "");
            g_mod->ui_node_set_text(s.node, "class", "");
            g_mod->ui_node_set_text(s.node, "text", "");
        }
        s.texts_set = true;
        if (s.name_size != g_name_size) size_titles(s, g_name_size);
        // the name, centred over the bar, its descenders just above the frame; the bars leave room for its height (from the next frame)
        if (!s.titles.empty()) {
            const float pixels = s.titles[0].pixels * s.name_size, stroke = s.titles[0].stroke * s.name_size;
            const float middle = kPivotX + bossbar::anchor_to_middle(len);   // from the copy's origin
            const float y = s.name_y + kFrameTopBelowClass - kNameGap - (kBaselineBelowAnchor + kDescender) * pixels;
            for (const Title& t : s.titles) move_to(t.node, middle, y);
            if (i == 0) g_style.head = std::floor(kPivotY - (y - stroke) + 0.5f);
        }
        if (!s.visible) g_mod->ui_node_set_visible(s.node, true);
        s.visible = true;
    }
    if (g_debug && !places.empty() && !g_frames++)
        g_mod->info("bossbar: first bar shown at %.0f, %.0f on a %.0fx%.0f screen", places[0].x, places[0].y, width, height);
}

// ---- the interface ------------------------------------------------------------------------------------------------------
uint32_t bb_add(const BbBarDef* d) {
    std::lock_guard<std::mutex> lock(g_mu);
    const uint32_t id = g_bars.add(d);
    if (!id) g_mod->warn("bossbar: a bar was refused (a bad definition, or %u bars alive already)", unsigned(bossbar::kMaxBars));
    return id;
}
int bb_update(uint32_t id, const BbBarDef* d) {
    std::lock_guard<std::mutex> lock(g_mu);
    return g_bars.update(id, d);
}
int bb_remove(uint32_t id) {
    std::lock_guard<std::mutex> lock(g_mu);
    return g_bars.remove(id);
}
uint32_t bb_count() {
    std::lock_guard<std::mutex> lock(g_mu);
    return g_bars.count();
}
void bb_clear() {
    std::lock_guard<std::mutex> lock(g_mu);
    g_bars.clear();
}
BbBarsApi g_api = {sizeof(BbBarsApi), BB_BARS_VERSION, bb_add, bb_update, bb_remove, bb_count, bb_clear};

// ---- commands -----------------------------------------------------------------------------------------------------------
uint32_t g_test_id = 0;

// bossbar:test [percent] [name...]: puts up (or changes) a test bar that stays until `bossbar:clear`.
void KYUBU_CALL cmd_test(const char* args, KyubuPrintFn print, void* pctx, void*) {
    float percent = 100.0f;
    char name[64] = "Test";
    if (args && *args) {
        char word[64] = {};
        if (std::sscanf(args, "%63s", word) == 1) {
            char* end = nullptr;
            const float v = std::strtof(word, &end);
            if (end != word && !*end) {
                percent = v;
                const char* rest = args;
                while (*rest == ' ') ++rest;
                rest += std::strlen(word);
                while (*rest == ' ') ++rest;
                if (*rest) std::snprintf(name, sizeof name, "%.47s", rest);
            } else {
                std::snprintf(name, sizeof name, "%.47s", args);
            }
        }
    }
    BbBarDef d = {};
    d.size = sizeof d;
    d.name = name;
    d.fraction = percent / 100.0f;
    std::lock_guard<std::mutex> lock(g_mu);
    if (!g_test_id || !g_bars.update(g_test_id, &d)) g_test_id = g_bars.add(&d);
    char line[128];
    std::snprintf(line, sizeof line, "bossbar: test bar %u \"%s\" at %.0f %%", g_test_id, name, double(percent));
    print(pctx, line);
}

void KYUBU_CALL cmd_clear(const char*, KyubuPrintFn print, void* pctx, void*) {
    std::lock_guard<std::mutex> lock(g_mu);
    g_bars.clear();
    g_test_id = 0;
    print(pctx, "bossbar: every bar taken down");
}

void KYUBU_CALL cmd_status(const char*, KyubuPrintFn print, void* pctx, void*) {
    char line[200];
    std::lock_guard<std::mutex> lock(g_mu);
    std::snprintf(line, sizeof line, "bossbar: %u bar(s) alive; life bar %p, %u copy(ies) made, %u frame(s) shown", g_bars.count(),
                  reinterpret_cast<void*>(g_template), unsigned(g_slots.size()), g_frames);
    print(pctx, line);
    for (const bossbar::Bar& b : g_bars.bars()) {
        std::snprintf(line, sizeof line, "bossbar:   %u \"%s\" fill %.2f shown %.2f%s", b.id, b.name.c_str(), double(b.fill), double(b.shown),
                      b.leaving ? " (leaving)" : "");
        print(pctx, line);
    }
}

// bossbar:dump: logs the node tree of the first copy (names, places, texts), to see how the game's bar is built.
// `bossbar:dump land` logs the region banner's tree instead.
void dump_node(uintptr_t node, int depth) {
    KyubuUiNode n = empty_node();
    if (g_mod->ui_node_get(node, &n) != KY_OK) return;
    const KyubuUiTransform t = transform_of(node);
    char text[96] = "";
    KyubuUiTextStyle style = {};
    style.size = sizeof style;
    if ((n.flags & KY_UI_NODE_TEXT) && g_mod->ui_text_style_get(node, &style) == KY_OK)
        std::snprintf(text, sizeof text, " text %.2f px, outline %.2f, centre %d", double(style.pixel_size), double(style.outline), int(style.centre));
    g_mod->info("bossbar: dump %*s'%s' node %p anchor %.1f,%.1f scale %.2f,%.2f%s%s%s", depth * 2, "", n.name, reinterpret_cast<void*>(node),
                double(t.fields & KY_UI_ANCHOR ? t.x : 0.0f), double(t.fields & KY_UI_ANCHOR ? t.y : 0.0f),
                double(t.fields & KY_UI_SCALE ? t.scale_x : 1.0f), double(t.fields & KY_UI_SCALE ? t.scale_y : 1.0f),
                n.flags & KY_UI_NODE_VISIBLE ? "" : " hidden", n.flags & KY_UI_NODE_MESH ? " mesh" : "", text);
    if (depth > 12) return;
    each_child(node, [&](const KyubuUiNode& c) { dump_node(c.node, depth + 1); });
}

void KYUBU_CALL cmd_dump(const char* args, KyubuPrintFn print, void* pctx, void*) {
    std::lock_guard<std::mutex> lock(g_mu);
    if (args && std::strstr(args, "land")) {
        const uintptr_t land = game_node("land_name");
        if (land) dump_node(land, 0);
        print(pctx, land ? "bossbar: the region banner's tree is in the log" : "bossbar: no region banner");
        return;
    }
    if (g_slots.empty()) {
        print(pctx, "bossbar: no copy yet: put up a bar first");
        return;
    }
    dump_node(g_slots[0].node, 0);
    print(pctx, "bossbar: the first copy's tree is in the log");
}

// The options that take effect while the game runs.
void read_options() {
    g_style.top_percent = float(g_mod->config_float("top_percent", 2.0));
    g_style.length = float(g_mod->config_float("length", 2.5));
    g_name_size = std::clamp(float(g_mod->config_float("name_size", 0.6)), 0.2f, 2.0f);
}

struct BossBar {
    explicit BossBar(kyubu::Mod& m) : mod(m) {
        g_mod = &m;
        g_debug = m.config_bool("debug", false);

        m.on("frame.begin", [](KyubuEvent& ev) {
            const auto* f = kyubu::Mod::data<KyubuFrameData>(ev);
            double dt = f ? f->dt : 0.0;   // milliseconds
            if (dt < 0) dt = 0;
            if (dt > 100) dt = 100;
            {
                std::lock_guard<std::mutex> lock(g_mu);
                g_bars.advance(float(dt));
            }
            show_bars();
        });
        // config.changed is sent only for a change made after the mod's start, so the saved values are read here too
        read_options();
        m.on("config.changed", [](KyubuEvent&) { read_options(); });

        static BbBarsApi* s_api = &g_api;
        if (m.api()->publish_interface(m.handle(), BB_BARS_INTERFACE, BB_BARS_VERSION, s_api) != KY_OK) m.warn("bossbar: cannot publish %s", BB_BARS_INTERFACE);
        m.api()->register_command(m.handle(), "bossbar:test", "put up a test bar: [percent] [name]", cmd_test, nullptr);
        m.api()->register_command(m.handle(), "bossbar:clear", "take every bar down", cmd_clear, nullptr);
        m.api()->register_command(m.handle(), "bossbar:status", "what the bars and the drawing have done", cmd_status, nullptr);
        m.api()->register_command(m.handle(), "bossbar:dump", "log the node tree of the first bar", cmd_dump, nullptr);
    }
    kyubu::Mod& mod;
};

}  // namespace

KYUBU_MOD("bossbar", KY_SIDE_CLIENT, BossBar)
