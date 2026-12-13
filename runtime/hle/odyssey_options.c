// "PC Settings" in the game's own Options screen (#130; 1.0.0 and 1.4.1): a fifth row under Language that opens the
// port's settings menu. The screen's layout (LayoutData/OptionSelect) has 14 row slots and the game uses 4, so the row
// needs no layout or text file: StageSceneStateOption's constructor hands its CommonVerticalList four strings, and the
// hook on the state's appear() hands it five (the game's four and ours), before the screen comes up. The row is drawn,
// selected and scrolled by the game; only choosing it is ours.
//
// Both hooks are virtual functions (the state's vtable, its top list's nerve), reached through the dispatch table:
// nothing in the generated game code changes.
//
// StageSceneStateOption (the same in both versions, from their code): its scene at +0x18 (the IUseSceneObjHolder at
// +0x20 in it), the top list's layout at +0x68 and the list at +0x70. CommonVerticalList: the selected index at +0x3c,
// its string arrays at +0x70 (how many: +0x98), the item count at +0x9c, its row slots at +0x18. A string is a
// sead::WFixedSafeString<512>, 0x418 bytes: vtable, char16 *, size, buffer.
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "../hle.h"
#include "../rt.h"

void menu_request_open(void);  // runtime/ui/menu.mm

typedef __CHAR16_TYPE__ Char16;  // (no <uchar.h> on macOS)

typedef struct {
    uint64_t appear, top_execute;       // StageSceneStateOption::appear, its OptionTop nerve's execute
    uint64_t init_data, add_strings;    // CommonVerticalList::initDataNoResetSelected(n), ::addStringData(strings, pane)
    uint64_t trigger_decide;            // rs::isTriggerUiDecide(const al::IUseSceneObjHolder *)
    uint64_t less_step;                 // al::isLessStep(const al::IUseNerve *, int)
    uint64_t hit_reaction;              // al::startHitReaction(const al::LayoutActor *, const char *, const char *)
    uint64_t language;                  // al::getLanguageString()
    uint64_t start_se;                  // al::tryStartSe(const al::IUseAudioKeeper *, const sead::SafeStringBase<char> &)
    uint64_t vt_string;                 // sead::SafeStringBase<char>'s vtable
    uint64_t str_content, str_decide;   // "TxtContent" (a row's text pane), the decide rumble's name (the game's strings)
} OptionAddrs;
static const OptionAddrs k_v100 = {
    0x70004e5af0ull, 0x70004e9bf8ull, 0x70001e25d8ull, 0x70001e28c8ull, 0x7000575ba8ull,
    0x7000959cf0ull, 0x70008b1684ull, 0x70009388bcull, 0x70009e0454ull, 0x7001c4e0e8ull, 0x700182b9f2ull, 0x700182c7acull,
};
static const OptionAddrs k_v141 = {
    0x70004913e0ull, 0x7000495130ull, 0x70001c5910ull, 0x70001c5b80ull, 0x700051d1e0ull,
    0x70006c7cf0ull, 0x700062fb50ull, 0x70006a5ab0ull, 0x7000759750ull, 0x700119a0e8ull, 0x7000e87074ull, 0x7000e53f83ull,
};
static const OptionAddrs *g_a;
static GuestFn g_appear, g_top;

enum { GAME_ROWS = 4, ROWS = GAME_ROWS + 1, STR_SIZE = 0x418, STR_CHARS = 0x200 };
#define U64(a) (*(uint64_t *)(uintptr_t)(a))
#define I32(a) (*(int32_t *)(uintptr_t)(a))

// The row's text in the game's language (al::getLanguageString: region + language), in words its fonts have - not
// tr(): the menu can be in another language than the game, whose font then lacks its letters.
static const Char16 *row_text(const char *lang) {
    static const struct { const char *lang; const Char16 *text; } map[] = {
        {"ja", u"PC設定"}, {"fr", u"Paramètres PC"}, {"de", u"PC-Einstellungen"}, {"it", u"Impostazioni PC"},
        {"es", u"Ajustes de PC"}, {"nl", u"Pc-instellingen"}, {"ru", u"Настройки ПК"}, {"ko", u"PC 설정"},
    };
    if (!strcmp(lang, "CNzh")) return u"PC设置";
    if (!strcmp(lang, "TWzh")) return u"PC設定";
    if (strlen(lang) == 4)
        for (size_t i = 0; i < sizeof map / sizeof *map; i++)
            if (!strcmp(lang + 2, map[i].lang)) return map[i].text;
    return u"PC Settings";
}

static uint64_t guest_fn(Cpu *c, uint64_t fn, uint64_t a, uint64_t b, uint64_t d) {  // (the caller's registers kept)
    Cpu saved = *c;
    c->sp = (c->sp - 0x200) & ~0xFull;
    c->x[0] = a, c->x[1] = b, c->x[2] = d;
    guest_call(c, fn);
    uint64_t r = c->x[0];
    *c = saved;
    return r;
}

static void add_row(Cpu *c, uint64_t list) {
    if (!list || I32(list + 0x9c) != GAME_ROWS || I32(list + 0x98) != 1 || I32(list + 0x18) < ROWS + 1) return;
    uint64_t from = U64(U64(list + 0x70));
    for (int i = 0; from && i < GAME_ROWS; i++)
        if (U64(from + i * STR_SIZE) != U64(from) || I32(from + i * STR_SIZE + 0x10) != STR_CHARS) from = 0;
    if (!from) {
        LOG("[options] the game's Options rows aren't as expected: no PC Settings row\n");
        return;
    }
    static uint64_t strings;  // (one array: the title's and the stage's screens hold the same text, and never both are up)
    if (!strings) strings = (uint64_t)(uintptr_t)hle_alloc(ROWS * STR_SIZE);
    for (int i = 0; i < ROWS; i++) {
        uint64_t s = strings + i * STR_SIZE, buf = s + 0x14;
        U64(s) = U64(from), U64(s + 8) = buf, I32(s + 0x10) = STR_CHARS;
        memset((void *)(uintptr_t)buf, 0, STR_CHARS * 2);
        if (i < GAME_ROWS) {
            memcpy((void *)(uintptr_t)buf, (const void *)(uintptr_t)U64(from + i * STR_SIZE + 8), (STR_CHARS - 1) * 2);
            continue;
        }
        uint64_t lang = guest_fn(c, g_a->language, 0, 0, 0);
        const Char16 *t = row_text(lang ? (const char *)(uintptr_t)lang : "");
        for (int k = 0; t[k] && k < STR_CHARS - 1; k++) ((Char16 *)(uintptr_t)buf)[k] = t[k];
    }
    guest_fn(c, g_a->init_data, list, ROWS, 0);
    guest_fn(c, g_a->add_strings, list, strings, g_a->str_content);
    LOG("[options] PC Settings row added to the game's Options\n");
}

// The menu's sounds while it is up in the game's look (runtime/ui/menu.mm): 1 the cursor, 2 decide, 4 cancel. The game
// runs on behind the menu, so the Options screen plays its own, at its next frame.
static void start_se(Cpu *c, uint64_t actor, const char *name) {  // (SeDataBase's names: ListOptionParts, OptionSelect)
    static uint64_t str;
    if (!str) str = (uint64_t)(uintptr_t)hle_alloc(64);
    if (!actor) return;
    U64(str) = g_a->vt_string, U64(str + 8) = str + 16;
    strcpy((char *)(uintptr_t)(str + 16), name);
    guest_fn(c, g_a->start_se, actor + 0x28, str, 0);  // (a LayoutActor's IUseAudioKeeper)
}
static uint64_t first_row(uint64_t list) {  // (a ListOptionParts)
    uint64_t slots = U64(list + 0x20);
    return slots && I32(list + 0x18) > 0 ? U64(slots) : 0;
}
static _Atomic int g_sounds;
void odyssey_options_sound(int which) { atomic_fetch_or(&g_sounds, which); }
static void play_sounds(Cpu *c, uint64_t self, uint64_t list) {
    int which = atomic_exchange(&g_sounds, 0);
    if (!which) return;
    if (which & 4) start_se(c, U64(self + 0x68), "LeftOut");
    else start_se(c, first_row(list), which & 2 ? "Decide" : "Active");
}

static void option_appear(Cpu *c) {
    add_row(c, U64(c->x[0] + 0x70));
    g_appear(c);
}

// The top list's nerve, every frame the screen is up. Decide on our row opens the menu and the game doesn't see it (its
// own table of pages has four). Decide on another: only the game's rows can be reached in that frame - exeOptionTop
// moves the selection first and then decides, so a step onto our row in the same frame would index past its table.
static void option_top(Cpu *c) {
    uint64_t self = U64(c->x[1]), list = self ? U64(self + 0x70) : 0, scene = self ? U64(self + 0x18) : 0;
    if (list) play_sounds(c, self, list);
    if (!list || !scene || I32(list + 0x9c) != ROWS || (guest_fn(c, g_a->less_step, self, 6, 0) & 1) ||
        !(guest_fn(c, g_a->trigger_decide, scene + 0x20, 0, 0) & 1)) {
        g_top(c);
        return;
    }
    if (I32(list + 0x3c) == GAME_ROWS) {
        guest_fn(c, g_a->hit_reaction, U64(self + 0x68), g_a->str_decide, 0);  // (the rumble)
        start_se(c, first_row(list), "Decide");
        menu_request_open();
        return;
    }
    I32(list + 0x9c) = GAME_ROWS;
    g_top(c);
    I32(list + 0x9c) = ROWS;
}

void odyssey_options_boot(void) {
    static bool done;
    if (done) return;
    done = true;
    g_a = loader_main_is_v141() ? &k_v141 : &k_v100;
    const char *e = getenv("ODYSSEY_OPTIONS_ROW");  // (=0: the game's Options as it is)
    if (e && !atoi(e)) return;
    g_appear = dispatch_lookup(g_a->appear), g_top = dispatch_lookup(g_a->top_execute);
    if (!g_appear || !g_top) {
        LOG("[options] the Options screen wasn't found: no PC Settings row\n");
        return;
    }
    hle_override(g_a->appear, option_appear, "options: PC Settings row");
    hle_override(g_a->top_execute, option_top, "options: PC Settings");
}
