/* bossbar.h - the interface of the BossBar mod: `bossbar:bars`.
 *
 * BossBar shows health bars at the top of the screen, the way a boss fight shows one: a name and a bar that empties. Each bar is
 * a copy of the game's own life bar (the player's, top left of the HUD), so it looks and reads like the rest of the HUD. It knows
 * nothing about bosses: any mod that has something to show as a bar (a boss, a wave, a timer) asks for the interface and keeps
 * one bar up to date.
 *
 *     BbBarsApi* bars = NULL; uint32_t version = 0;
 *     if (api->get_interface(BB_BARS_INTERFACE, BB_BARS_VERSION, (void**)&bars, &version) == KY_OK) {
 *         BbBarDef d = {0};
 *         d.size = sizeof d;
 *         d.name = "Dragon";
 *         d.fraction = hp / full_hp;
 *         d.timeout_ms = 1000;                 // the bar goes away by itself when the caller stops updating it
 *         uint32_t id = bars->add(&d);
 *         ...each frame:  d.fraction = hp / full_hp;  bars->update(id, &d);
 *         ...at the end:  bars->remove(id);
 *     }
 *
 * The mod is optional for a caller: when `get_interface` fails there is no BossBar, and the caller goes on without a bar. Do not
 * make it a required dependency. Either list it in `[dependencies]` with `optional = true`, so that it loads first, or leave it
 * out and ask for the interface once every mod has loaded (at the first `frame.begin`, for example).
 * Call from the game's main thread on the client side. An interface is append-only: a later version only adds members at the
 * end, and `size` tells how many the mod that owns it has.
 */
#ifndef BOSSBAR_H
#define BOSSBAR_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BB_BARS_INTERFACE "bossbar:bars"
#define BB_BARS_VERSION 1u

/* What one bar is. The caller sets `size` and every field it uses; a zero field means what its comment says. */
typedef struct BbBarDef {
    uint32_t size;          /* sizeof(BbBarDef), set by the caller */
    uint32_t flags;         /* 0 */
    const char* name;       /* the label over the bar, in the font of the game's region banner: copied, at most 47 bytes, read as
                               UTF-8; NULL or "" for none */
    float    fraction;      /* how full the bar is, 0 to 1 (a value outside it is clamped; not a number is 0) */
    float    color[4];      /* not used: the fill is the game's own red. The field keeps its place in the struct */
    /* A caller whose `size` ends before this field gets 0 for it. */
    uint32_t timeout_ms;    /* 0: the bar stays until it is removed. Else the bar goes when `update` was not called for this many
                               milliseconds, so a caller that forgets it does not leave a bar up for good */
} BbBarDef;

typedef struct BbBarsApi {
    uint32_t size;          /* sizeof(BbBarsApi) */
    uint32_t version;       /* the interface's own version (BB_BARS_VERSION) */
    /* Puts up a bar and returns its id (1 or more), or 0 when it was refused: a NULL `def`, a `size` below the fields up to
       `color`, or too many bars alive (8). The bars are drawn in the order they were added, the first at the top. A new bar fills
       up from empty to its fraction. */
    uint32_t (*add)(const BbBarDef* def);
    /* Replaces the name, fraction and timeout of a bar, and counts as a sign of life for its timeout. Returns 1 when the bar is
       alive, or was removed or timed out less than half a second before (it comes back), else 0 (also for a NULL or too short
       `def`). */
    int      (*update)(uint32_t id, const BbBarDef* def);
    /* Takes a bar down. Returns 1 when it was alive, else 0. */
    int      (*remove)(uint32_t id);
    /* How many bars are alive (a removed one is not counted). */
    uint32_t (*count)(void);
    /* Takes every bar down, those of other mods too. */
    void     (*clear)(void);
} BbBarsApi;

#ifdef __cplusplus
}
#endif

#endif
