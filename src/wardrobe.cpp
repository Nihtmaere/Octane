// Octane - Wardrobe: every piece of clothing in the game and most of the barber's, on you at once, and outfits you save.
// Jason and Lucia each have their own: you only see the one of who you play.
// Octane\clothes.txt has the pieces, Octane\outfits.txt the outfits. The safe house's own wardrobe is left alone, so the game dresses
// you its way again when it makes you anew: after a load, for some missions, or when you change clothes there. Keep My Clothes On
// puts back, then, what you last put on here (Octane\wearing.txt).
#include "features.h"
#include "look.h"
#include "race_logic.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>

namespace wardrobe {
namespace {

using Ids = std::vector<uint32_t>;
constexpr size_t kMost = 40, kLongestName = 20;

// The game's categories that cover a place, each also with "alt" and "proxy" before it.
#define TOPS "tshirts shirts tanktops sweatshirts hoodies "
#define LEGS "pants shorts skirts cycling "
#define WHOLE "dress costume "
#define SWIM "swimsuit lingerie "
// The kinds of clothes.txt. `clears`: what comes off before a piece of it goes on. `off`: it can be taken off without another one.
enum Group { kClothes, kExtras, kLooks };
struct Kind { const char* key; const char* name; Group group; const char* clears; bool off; };
const Kind kKinds[] = {
    {"T-Shirts & Tops", "T-Shirts & Tops", kClothes, TOPS WHOLE, false},
    {"Shirts", "Shirts", kClothes, TOPS WHOLE, false},
    {"Sweatshirts", "Sweatshirts", kClothes, TOPS WHOLE, false},
    {"Hoodies", "Hoodies", kClothes, TOPS WHOLE, false},
    {"Jackets & Coats", "Jackets & Coats", kClothes, "jackets coats ", true},
    {"Vests & Gilets", "Vests", kClothes, "vests gilets ", true},
    {"Dresses & Jumpsuits", "Dresses & Jumpsuits", kClothes, TOPS LEGS WHOLE, false},
    {"Coveralls & Unitards", "Coveralls", kClothes, TOPS LEGS WHOLE, false},
    {"Outfits & Uniforms", "Uniforms", kClothes, TOPS LEGS WHOLE "jackets coats vests gilets ", false},
    {"Pants", "Pants", kClothes, LEGS WHOLE, false},
    {"Shorts", "Shorts", kClothes, LEGS WHOLE, false},
    {"Skirts", "Skirts", kClothes, LEGS WHOLE, false},
    {"Leggings", "Leggings", kClothes, LEGS WHOLE, false},
    {"Bras & Bikini Tops", "Swim & Sports Tops", kClothes, TOPS WHOLE SWIM "bras ", false},
    {"Bikini Bottoms & Leggings", "Swim Bottoms", kClothes, LEGS WHOLE SWIM "undies ", false},
    {"Bodysuits & Swimsuits", "Swimsuits", kClothes, TOPS LEGS WHOLE SWIM "bras undies ", false},
    {"Shoes", "Shoes", kClothes, "shoes boots ", true},
    {"Socks", "Socks", kClothes, "socks ", true},
    {"Hats & Caps", "Hats & Caps", kExtras, "hats helmets ", true},
    {"Helmets", "Helmets", kExtras, "hats helmets ", true},
    {"Masks", "Masks", kExtras, "masks bandanas ", true},
    {"Glasses", "Glasses", kExtras, "shades goggles ", true},
    {"Headphones & Earbuds", "Headphones", kExtras, "headphones ", true},
    {"Necklaces & Chains", "Necklaces", kExtras, "necklaces neckwear ", true},
    {"Watches", "Watches", kExtras, "watches ", true},
    {"Bracelets", "Bracelets", kExtras, "bracelets ", true},
    {"Rings", "Rings", kExtras, "rings ", true},
    {"Gloves", "Gloves", kExtras, "gloves ", true},
    {"Bags", "Bags", kExtras, "backpacks handbags dufflebags bagstraps slings ", true},
    {"Body Armor", "Body Armor", kExtras, "armortorso armorarm armorleg ", true},
    {"Hairstyles", "Hairstyles", kLooks, "", false},
    {"Hair Color", "Hair Color", kLooks, "", true},
    {"Facial Hair", "Facial Hair", kLooks, "", true},
    {"Facial Hair & Brow Color", "Facial Hair Color", kLooks, "", true},
    {"Makeup", "Makeup", kLooks, "", true},
    {"Nails", "Nails", kLooks, "", true},
    {"Tattoos", "Tattoos", kLooks, "", true},
    {"Piercings & Earrings", "Piercings & Earrings", kLooks, "", true},
    {"Grills", "Grills", kLooks, "", true},
};
constexpr int kKindCount = int(sizeof kKinds / sizeof *kKinds);
#define COVERS_TOP TOPS WHOLE SWIM "bras "
#define COVERS_LEGS LEGS WHOLE SWIM "undies "
const char* const kAllClothes = TOPS LEGS WHOLE SWIM "bras undies jackets coats vests gilets shoes boots socks hats helmets masks bandanas shades "
    "goggles headphones necklaces neckwear watches bracelets rings gloves backpacks handbags dufflebags bagstraps slings armortorso armorarm "
    "armorleg suspenders beltbuckles pins badges patches aprons wraps haircaps hairaccessories ";
// For who would be left without a top or pants, as when a dress makes way for a shirt: {women's, men's}.
constexpr uint32_t kPlainTop[2] = {0x89386E27, 0xC73699C1}, kPlainPants[2] = {0x4D784A6D, 0x820C4204};

bool has(const Ids& in, uint32_t id) { return std::find(in.begin(), in.end(), id) != in.end(); }

const Ids& categories(const char* names) {
    static std::map<std::string, Ids> s_known;
    Ids& out = s_known[names];
    if (out.empty())
        for (const std::string& name : race::logic::cut(names, ' '))
            if (!name.empty()) for (const char* form : {"", "alt", "proxy"}) out.push_back(joaat((form + name).c_str()));
    return out;
}

// ---- clothes.txt -----------------------------------------------------------------------------------------------------------------
struct Piece { uint32_t id; char body; std::string color; };
struct Style { std::string name; int kind; std::vector<Piece> pieces; };
struct Book {
    std::vector<Style> styles;
    std::map<uint32_t, std::pair<int, int>> places;  // a piece: its style, and which one of it
};
const Book& book() {
    static const Book s_book = [] {
        Book b;
        std::ifstream in(std::filesystem::path(hook::home() + L"clothes.txt"), std::ios::binary);
        int kind = -1;
        bool open = false;
        for (std::string line; std::getline(in, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.size() < 3 || line[0] == '#') continue;
            if (line[1] == '|') {
                const std::string name = line.substr(2);
                open = line[0] == 'S' && kind >= 0;
                if (open) b.styles.push_back({name, kind, {}});
                if (line[0] != 'C') continue;
                kind = -1;
                for (int i = 0; i < kKindCount; ++i) if (name == kKinds[i].key) kind = i;
                continue;
            }
            const uint32_t id = uint32_t(std::strtoul(line.c_str(), nullptr, 16));
            if (!open || line.size() < 11 || line[8] != '|' || !id) continue;
            Style& s = b.styles.back();
            b.places[id] = {int(b.styles.size()) - 1, int(s.pieces.size())};
            s.pieces.push_back({id, line[9], line.substr(11)});
        }
        note(format("wardrobe: clothes.txt has %d styles, %d pieces", int(b.styles.size()), int(b.places.size())));
        return b;
    }();
    return s_book;
}
const Style* styleOf(uint32_t item) {
    const auto it = book().places.find(item);
    return it == book().places.end() ? nullptr : &book().styles[size_t(it->second.first)];
}
std::string nameOf(uint32_t item) {
    const Style* s = styleOf(item);
    return s ? s->name : std::string("Unnamed piece");
}

// Whose wardrobe it is: the last one you played, while you play neither.
bool asJason() {
    static bool s_jason = true;
    if (const int who = game::lead(); who >= 0) s_jason = who == 0;
    return s_jason;
}
const char* whose() { return asJason() ? "Jason's" : "Lucia's"; }

// The styles of one body, with the pieces the game has for it. Worked out once for each.
const std::vector<Style>& stylesFor(bool man) {
    static std::vector<Style> s_for[2];
    static bool s_done[2];
    if (!s_done[man]) {
        s_done[man] = true;
        int n = 0;
        for (const Style& s : book().styles) {
            Style mine{s.name, s.kind, {}};
            for (const Piece& p : s.pieces) {
                look::Key k;
                if ((p.body == 'a' || p.body == (man ? 'm' : 'f')) && look::key(p.id, 0, &k)) mine.pieces.push_back(p);
            }
            n += int(mine.pieces.size());
            if (!mine.pieces.empty()) s_for[man].push_back(mine);
        }
        note(format("wardrobe: %d pieces for a %s", n, man ? "man" : "woman"));
    }
    return s_for[man];
}

// ---- on you ----------------------------------------------------------------------------------------------------------------------
const std::vector<look::Worn>& onMe() {  // for the menu: read a few times a second
    static std::vector<look::Worn> s_on;
    static double s_at = -1;
    if (const double now = seconds(); now < s_at || now > s_at + 0.25 || s_at < 0) {
        s_at = now;
        s_on = look::on(game::me());
    }
    return s_on;
}
bool wears(const std::vector<look::Worn>& on, uint32_t item) {
    return std::any_of(on.begin(), on.end(), [item](const look::Worn& w) { return w.item == item; });
}
bool covered(const std::vector<look::Worn>& on, const char* by) {
    return std::any_of(on.begin(), on.end(), [by](const look::Worn& w) { return has(categories(by), w.category); });
}

struct Outfit {
    std::string name;
    bool man = false;
    std::vector<std::pair<uint32_t, uint32_t>> pieces;  // item, pack
};
Outfit clothesOf(const std::vector<look::Worn>& on, bool man) {
    Outfit o;
    o.man = man;
    for (const look::Worn& w : on) {
        if (!w.item || !has(categories(kAllClothes), w.category)) continue;
        const std::pair<uint32_t, uint32_t> p{w.item, w.pack};
        if (std::none_of(o.pieces.begin(), o.pieces.end(), [&](const auto& q) { return q.first == p.first; })) o.pieces.push_back(p);
    }
    return o;
}

// What each had on before the first change, and the ped that was: {Lucia, Jason}.
struct Before { Ped ped; Outfit clothes; };
Before g_before[2];

// ---- Keep My Clothes On: what each had on after the last change here, {Lucia, Jason} -------------------------------------------
bool g_keep = false;
Outfit g_kept[2];
std::string piecesText(const Outfit& o) {
    std::string out;
    for (size_t i = 0; i < o.pieces.size(); ++i) out += format(i ? ",%08X:%08X" : "%08X:%08X", o.pieces[i].first, o.pieces[i].second);
    return out;
}
void readPieces(const std::string& cell, Outfit& o) {
    for (const std::string& piece : race::logic::cut(cell, ',')) {
        char* end = nullptr;
        const uint32_t item = uint32_t(std::strtoul(piece.c_str(), &end, 16));
        if (item) o.pieces.push_back({item, *end == ':' ? uint32_t(std::strtoul(end + 1, nullptr, 16)) : 0});
    }
}
void readKept() {
    std::ifstream in(std::filesystem::path(hook::home() + L"wearing.txt"), std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::vector<std::string> cells = race::logic::cut(line, '|');
        if (line.empty() || line[0] == '#' || cells.size() < 2) continue;
        Outfit o;
        o.man = cells[0] == "Jason";
        readPieces(cells[1], o);
        if (!o.pieces.empty()) g_kept[o.man] = o;
    }
}
// After a change here: what you wear now is what comes back.
void changed(const Ped& me) {
    if (!g_keep) return;
    const bool man = asJason();
    g_kept[man] = clothesOf(look::on(me), man);
    std::string out = "# What Keep My Clothes On puts back: Jason or Lucia|item:pack,...\n";
    for (int i = 1; i >= 0; --i)
        if (!g_kept[i].pieces.empty()) out += std::string(i ? "Jason|" : "Lucia|") + piecesText(g_kept[i]) + "\n";
    if (!keep(hook::home() + L"wearing.txt", out)) say("Couldn't save wearing.txt");
}

// Only in a later:: job, as everything below. Waits until every piece is loaded; which ones never were.
Ids fetch(const std::vector<look::Key>& keys) {
    const double start = seconds();
    for (double asked = -1;;) {
        const double now = seconds();
        Ids missing;
        for (const look::Key& k : keys) if (!look::loaded(k)) missing.push_back(k.item);
        if (missing.empty() || now - start > 6) return missing;
        if (asked < 0 || now - asked >= 1) {
            asked = now;
            for (const look::Key& k : keys) if (has(missing, k.item)) look::load(k);
        }
        WAIT(0);
    }
}

// Puts the pieces on, and takes off what is in `clears` but isn't one of them. The new pieces go on first, over the old ones, and
// only then do the old ones come off one by one: taking a whole place off first left a body bare for a moment, and when the game
// got to it late it took the new pieces off too (seen in game, 2026-12-21). Only a piece the game won't put over another gets
// its place cleared first. What isn't on after that; everything is put back if that's all of them.
Ids change(const Ped& me, const std::vector<look::Key>& keys, const Ids& clears) {
    const std::vector<look::Worn> before = look::on(me);
    const auto isNew = [&](uint32_t item) { return std::any_of(keys.begin(), keys.end(), [item](const look::Key& k) { return k.item == item; }); };
    Ids old, places;
    for (const look::Worn& w : before) {
        if (!has(clears, w.category) || isNew(w.item)) continue;
        if (!has(old, w.item)) old.push_back(w.item);
        if (!has(places, w.category)) places.push_back(w.category);
    }
    const auto putAll = [&](double wait) {
        const std::vector<look::Worn> there = look::on(me);
        for (const look::Key& k : keys) if (!wears(there, k.item)) look::putOn(me, k);
        Ids missing;
        for (const double start = seconds(); seconds() - start < wait;) {
            WAIT(0);
            const std::vector<look::Worn> now = look::on(me);
            missing.clear();
            for (const look::Key& k : keys) if (!wears(now, k.item)) missing.push_back(k.item);
            if (missing.empty()) break;
        }
        return missing;
    };
    Ids missing = putAll(2);
    bool cleared = false;
    if (!missing.empty() && !places.empty()) {
        cleared = true;
        look::clear(me, places);
        for (const double start = seconds(); seconds() - start < 2;) {
            WAIT(0);
            const std::vector<look::Worn> now = look::on(me);
            if (std::none_of(now.begin(), now.end(), [&](const look::Worn& w) { return has(places, w.category) && !isNew(w.item); })) break;
        }
        missing = putAll(3);
    }
    for (const uint32_t item : old) look::takeOff(me, item);
    for (const double start = seconds(); !old.empty() && seconds() - start < 2;) {
        WAIT(0);
        const std::vector<look::Worn> now = look::on(me);
        if (std::none_of(now.begin(), now.end(), [&](const look::Worn& w) { return has(old, w.item); })) break;
    }
    if (!keys.empty() && missing.size() == keys.size())
        for (const look::Worn& w : before) {
            look::Key k;
            if (has(clears, w.category) && !isNew(w.item) && look::key(w.item, w.pack, &k)) look::putOn(me, k);
        }
    note(format("wardrobe: %d pieces, %d taken off, %d not on%s", int(keys.size()), int(old.size()), int(missing.size()),
                cleared ? ", their places cleared first" : ""));
    return missing;
}

void remember(const Ped& me) {
    const bool man = asJason();
    Before& b = g_before[man];
    if (b.ped == me && !b.clothes.pieces.empty()) return;
    b = {me, clothesOf(look::on(me), man)};
}

void putOn(uint32_t item) {
    const Ped me = game::me();
    const Style* style = styleOf(item);
    const bool man = asJason();
    std::vector<look::Key> keys(1);
    if (!style || !look::key(item, 0, &keys[0])) return say("There is none for this body");
    const Kind& kind = kKinds[style->kind];
    const std::vector<look::Worn> before = look::on(me);
    if (before.empty()) return say("What you wear can't be told right now");
    if (wears(before, item)) return say("You have that on already");
    remember(me);
    // A dress making way for a shirt leaves the legs to cover, and for pants the top.
    const Ids& clears = categories(kind.clears);
    std::vector<look::Worn> stays;
    for (const look::Worn& w : before) if (!has(clears, w.category)) stays.push_back(w);
    const auto cover = [&](const char* by, const char* clearedWith, uint32_t plain) {
        look::Key k;
        const bool itself = has(clears, joaat(clearedWith));  // a piece that clears the place covers it
        if (!itself && covered(before, by) && !covered(stays, by) && look::key(plain, 0, &k)) keys.push_back(k);
    };
    cover(COVERS_TOP, "tshirts", kPlainTop[man]);
    cover(COVERS_LEGS, "pants", kPlainPants[man]);

    if (!fetch(keys).empty()) return say(style->name + " didn't load: try again");
    if (has(change(me, keys, clears), item)) return say(style->name + " doesn't go on right now");
    // Another one in the place it went to, which the list above didn't know of, such as the last hairstyle.
    if (std::strcmp(kind.key, "Tattoos")) {
        const std::vector<look::Worn> now = look::on(me);
        Ids places;
        for (const look::Worn& w : now) if (w.item == item) places.push_back(w.category);
        for (const look::Worn& w : now)
            if (w.item && w.item != item && has(places, w.category) && !has(Ids{kPlainTop[man], kPlainPants[man]}, w.item)) look::takeOff(me, w.item);
    }
    changed(me);
    say(style->name + " is on");
}

void takeOff(uint32_t item) {
    const Ped me = game::me();
    remember(me);
    look::takeOff(me, item);
    for (const double start = seconds(); seconds() - start < 2;) {
        WAIT(0);
        if (wears(look::on(me), item)) continue;
        changed(me);
        return say("Took off " + nameOf(item));
    }
    say(nameOf(item) + " doesn't come off");
}

// Every piece of clothing as in the outfit: what isn't in it comes off. `back`: Keep My Clothes On putting them back.
void wear(const Outfit& o, bool back = false) {
    const Ped me = game::me();
    const bool man = asJason();
    if (man != o.man) return say(o.man ? "That outfit is for Jason" : "That outfit is for Lucia");
    const std::vector<look::Worn> before = look::on(me);
    if (before.empty()) return say("What you wear can't be told right now");
    remember(me);
    Ids clears;
    const Ids &underwear = categories("bras undies lingerie "), &all = categories(kAllClothes);
    for (const look::Worn& w : before) {
        const bool in = std::any_of(o.pieces.begin(), o.pieces.end(), [&](const auto& p) { return p.first == w.item; });
        if (!in && has(all, w.category) && !has(underwear, w.category)) clears.push_back(w.category);
    }
    std::vector<look::Key> keys;
    for (const auto& p : o.pieces) {
        const bool there = std::any_of(before.begin(), before.end(), [&](const look::Worn& w) { return w.item == p.first && !has(clears, w.category); });
        look::Key k;
        if (!there && look::key(p.first, p.second, &k)) keys.push_back(k);
    }
    if (keys.empty() && clears.empty()) {
        if (!back) say("You have that on already");
        return;
    }
    const Ids never = fetch(keys);
    if (!keys.empty() && never.size() == keys.size()) return say("The outfit didn't load: try again");
    keys.erase(std::remove_if(keys.begin(), keys.end(), [&](const look::Key& k) { return has(never, k.item); }), keys.end());
    const size_t missing = change(me, keys, clears).size() + never.size();
    if (back) {
        note(format("wardrobe: kept clothes put back, %d missing", int(missing)));
        return say("Kept your clothes on" + (missing ? format(", but %d piece%s missing", int(missing), missing == 1 ? " is" : "s are") : std::string()));
    }
    changed(me);
    say((o.name.empty() ? std::string("Your own clothes are") : o.name + " is") + " on" +
        (missing ? format(", but %d piece%s missing", int(missing), missing == 1 ? " is" : "s are") : std::string()));
}

// ---- outfits.txt -----------------------------------------------------------------------------------------------------------------
std::vector<Outfit> g_saved;
bool g_read = false;
int g_shown = -1;
menu::Naming g_naming;

bool valid(int i) { return i >= 0 && size_t(i) < g_saved.size() && g_saved[size_t(i)].man == asJason(); }
size_t countOf(bool man) {
    return size_t(std::count_if(g_saved.begin(), g_saved.end(), [man](const Outfit& o) { return o.man == man; }));
}

void read() {
    if (g_read) return;
    g_read = true;
    std::ifstream in(std::filesystem::path(hook::home() + L"outfits.txt"), std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const std::vector<std::string> cells = race::logic::cut(line, '|');
        if (cells.size() < 3) continue;
        Outfit o;
        o.name = race::logic::cleanName(cells[0]);
        o.man = cells[1] == "Jason";
        readPieces(cells[2], o);
        if (!o.name.empty() && !o.pieces.empty() && countOf(o.man) < kMost) g_saved.push_back(o);
    }
    note(format("wardrobe: %d outfits", int(g_saved.size())));
}

bool write() {
    std::string out = "# Octane's outfits, in the order they were saved: name|Jason or Lucia|item:pack,...\n";
    for (const Outfit& o : g_saved) {
        out += o.name + (o.man ? "|Jason|" : "|Lucia|") + piecesText(o) + "\n";
    }
    if (keep(hook::home() + L"outfits.txt", out)) return true;
    say("Couldn't save outfits.txt");
    return false;
}

// Jason and Lucia can each have one of the same name.
std::string uniqueName(const std::string& base, bool man, int but = -1) {
    std::string name = base;
    const auto taken = [&] {
        for (int i = 0; i < int(g_saved.size()); ++i) if (i != but && g_saved[size_t(i)].man == man && g_saved[size_t(i)].name == name) return true;
        return false;
    };
    for (int i = 2; taken(); ++i) name = format("%s %d", base.c_str(), i);
    return name;
}

void save() {
    const bool man = asJason();
    if (countOf(man) >= kMost) return say(format("There are %d outfits already: delete one first", int(kMost)));
    Outfit o = clothesOf(look::on(game::me()), man);
    if (o.pieces.empty()) return say("What you wear can't be told right now");
    o.name = uniqueName("Outfit", man);
    g_saved.push_back(o);
    if (write()) say("Saved as " + o.name);
    menu::refresh();
}

void update() {
    if (!valid(g_shown)) return;
    const Ped me = game::me();
    const Outfit now = clothesOf(look::on(me), asJason());
    if (now.pieces.empty()) return say("What you wear can't be told right now");
    if (!sure("Press again to replace what was saved")) return;
    Outfit& o = g_saved[size_t(g_shown)];
    o.pieces = now.pieces;
    if (write()) say("Updated " + o.name);
}

void remove() {
    if (!valid(g_shown) || !sure("Press again to delete it")) return;
    const std::string name = g_saved[size_t(g_shown)].name;
    g_saved.erase(g_saved.begin() + g_shown);
    g_shown = -1;
    if (write()) say("Deleted " + name);
    menu::back();
}

// ---- the pages -------------------------------------------------------------------------------------------------------------------
int g_kind = 0, g_style = 0;  // what the two pages below show; g_style is a place in stylesFor()
menu::Page g_stylePage;

void pickPiece(uint32_t item) {
    const Style* s = styleOf(item);
    const bool off = s && kKinds[s->kind].off && wears(look::on(game::me()), item);
    later::run([item, off] { off ? takeOff(item) : putOn(item); });
}
std::function<std::string()> onOr(uint32_t item, const std::string& other) {
    return [item, other] { return wears(onMe(), item) ? std::string("On") : other; };
}
std::string helpFor(const Kind& k) {
    return k.off ? "Enter puts it on. Enter on one you have on takes it off." : "Enter puts it on, in place of the one you have on.";
}

void styleRow(menu::Page& p, int at) {
    const Style& s = stylesFor(asJason())[size_t(at)];
    if (s.pieces.size() == 1) {
        p.button(s.name, helpFor(kKinds[s.kind]), [id = s.pieces[0].id] { pickPiece(id); }).value = onOr(s.pieces[0].id, "");
        return;
    }
    menu::Row& r = p.open(s.name, &g_stylePage, "Comes in more than one color.");
    r.pick = [at] {
        g_style = at;
        g_stylePage.title = stylesFor(asJason())[size_t(at)].name;
        g_stylePage.cursor = 0;
    };
    Ids ids;
    for (const Piece& q : s.pieces) ids.push_back(q.id);
    r.value = [ids] {
        const auto& on = onMe();
        return std::any_of(ids.begin(), ids.end(), [&](uint32_t id) { return wears(on, id); }) ? std::string("On") : format("%d", int(ids.size()));
    };
}

void fillStyle(menu::Page& p) {
    const auto& all = stylesFor(asJason());
    if (size_t(g_style) >= all.size()) return;
    const Style& s = all[size_t(g_style)];
    for (size_t i = 0; i < s.pieces.size(); ++i)
        p.button(s.pieces[i].color.empty() ? format("Color %d", int(i) + 1) : s.pieces[i].color, helpFor(kKinds[s.kind]),
                 [id = s.pieces[i].id] { pickPiece(id); }).value = onOr(s.pieces[i].id, "");
}

void fillKind(menu::Page& p) {
    const auto& all = stylesFor(asJason());
    for (int i = 0; i < int(all.size()); ++i) if (all[size_t(i)].kind == g_kind) styleRow(p, i);
}

void fillSearch(menu::Page& p, menu::Finder& find) {
    const auto& all = stylesFor(asJason());
    std::vector<menu::Found> names;
    for (const Style& s : all) names.push_back({s.name.c_str(), kKinds[s.kind].name});
    std::vector<int> hits = find.fill(p, names, "piece");
    if (hits.size() > 100) hits.resize(100);  // the rest comes with another letter
    for (int i : hits) styleRow(p, i);
}

void fillWorn(menu::Page& p) {
    Ids seen;
    for (const look::Worn& w : onMe()) {
        const Style* s = styleOf(w.item);
        if (!w.item || has(seen, w.item) || (!s && !has(categories(kAllClothes), w.category))) continue;
        seen.push_back(w.item);
        const bool off = s && kKinds[s->kind].off;
        const std::string color = s ? s->pieces[size_t(book().places.at(w.item).second)].color : "";
        menu::Row& r = p.button(nameOf(w.item), off ? "Enter takes it off." : "To change it, put another one on.", [id = w.item, off] {
            if (!off) return say("Put another one on instead");
            later::run([id] {
                takeOff(id);
                menu::refresh();
            });
        });
        r.value = [color] { return color; };
    }
    if (seen.empty()) p.text("What you wear can't be told right now");
}

void fillOutfit(menu::Page& p) {
    static menu::Page s_rename;
    if (!valid(g_shown)) return;
    const Outfit& o = g_saved[size_t(g_shown)];
    p.title = o.name;
    p.button("Wear It", "Puts it all on, and takes off what isn't part of it. Your hair stays as it is.", [] {
        if (valid(g_shown)) later::run([o2 = g_saved[size_t(g_shown)]] { wear(o2); });
    });
    s_rename.title = "Rename";
    s_rename.fill = [](menu::Page& q) {
        g_naming.fill(q, kLongestName, [](const std::string& name) {
            if (!valid(g_shown)) return;
            g_saved[size_t(g_shown)].name = uniqueName(name, asJason(), g_shown);
            write();
            menu::back();
        });
    };
    p.open("Rename", &s_rename, "Give it another name.").pick = [] { g_naming.start(); };
    p.button("Update", "Press twice. Saves what you have on now over this one.", update);
    p.button("Delete", "Press twice. You keep on what you wear.", remove);
}

void fillOutfits(menu::Page& p) {
    static menu::Page s_outfit;
    s_outfit.title = "Outfit";
    s_outfit.fill = fillOutfit;
    read();
    p.button("Save What I Wear", "Keeps every piece you have on, so you can put it all on again with one press.", save);
    const bool man = asJason();
    if (const size_t n = countOf(man)) p.heading(format("%s Outfits (%d)", whose(), int(n)));
    for (size_t i = 0; i < g_saved.size(); ++i)
        if (g_saved[i].man == man)
            p.open(g_saved[i].name, &s_outfit, "Wear it, rename it, update it, or delete it.").pick = [i] { g_shown = int(i); };
}

void putBack() {
    const Before& b = g_before[asJason()];
    if (b.clothes.pieces.empty() || !(b.ped == game::me())) return say("You haven't changed anything yet");
    Outfit o = b.clothes;
    o.name.clear();
    later::run([o] { wear(o); });
}

}  // namespace

bool ready() { return look::ready(); }

bool wearVest() {
    static constexpr uint32_t kBlack[2] = {0xAA9DECEF, 0x63EEBFA8};  // the plain one: {women's, men's}
    const auto armored = [] {
        const std::vector<look::Worn> on = look::on(game::me());
        return covered(on, "armortorso ") || wears(on, kBlack[0]) || wears(on, kBlack[1]);
    };
    if (armored()) return true;
    putOn(kBlack[asJason()]);
    return armored();
}

void start() { config::bind("wardrobe.keep", &g_keep); }

menu::Page* page() {
    static menu::Page s_page, s_search, s_worn, s_outfits, s_kind, s_looks;
    static menu::Finder s_find;
    s_kind.fill = fillKind;
    g_stylePage.fill = fillStyle;
    s_search.title = "Search";
    s_search.fill = [](menu::Page& p) { fillSearch(p, s_find); };
    s_worn.title = "Wearing Now";
    s_worn.fill = fillWorn;
    s_outfits.title = "My Outfits";
    s_outfits.fill = fillOutfits;
    static const auto kinds = [](menu::Page& p, Group group) {
        int count[kKindCount] = {};
        for (const Style& s : stylesFor(asJason())) count[s.kind] += int(s.pieces.size());
        for (int i = 0; i < kKindCount; ++i) {
            if (kKinds[i].group != group || !count[i]) continue;
            menu::Row& r = p.open(kKinds[i].name, &s_kind, "");
            r.pick = [i] {
                if (g_kind != i) s_kind.cursor = 0;
                g_kind = i;
                s_kind.title = kKinds[i].name;
            };
            r.value = [n = count[i]] { return format("%d", n); };
        }
    };
    s_looks.title = "Hair & Body";
    s_looks.fill = [](menu::Page& p) { kinds(p, kLooks); };
    s_page.title = "Wardrobe";
    s_page.news = {"wardrobe", "wardrobe_keep"};
    s_page.fill = [](menu::Page& p) {
        p.open("Search", &s_search, "Find a piece by a part of its name.").pick = [] { s_find.clear(); };
        p.open("Wearing Now", &s_worn, "What you have on, and what can come off.");
        p.open("My Outfits", &s_outfits, "Save what you wear, and put it all on again later. Jason and Lucia each have their own.").fresh = "wardrobe";
        p.button("My Own Clothes", "Back to what you had on before your first change here. The game also does that by itself after a load, and for some missions.", putBack);
        p.toggle("Keep My Clothes On", &g_keep, "After a load, or a switch to the other one, what you last put on here goes back on. "
                 "Turning it on keeps what you wear now. Clothes from a safe house or a mission don't stay.").fresh = "wardrobe_keep";
        p.open("Hair & Body", &s_looks, "Hairstyles, colors, makeup, nails, tattoos and piercings.");
        p.heading("Clothes");
        kinds(p, kClothes);
        p.heading("Accessories");
        kinds(p, kExtras);
    };
    return &s_page;
}

// When you switch between Jason and Lucia, the pages of the other one close. Keep My Clothes On: a new you, from a load or a
// switch, gets the kept clothes once the game shows you again.
void tick() {
    static bool s_jason = asJason();
    if (s_jason != asJason()) {
        s_jason = !s_jason;
        g_shown = -1;
        menu::backTo(page());
    }
    if (!look::ready()) return;
    static bool s_read = false, s_was = g_keep, s_due = false;
    static Ped s_ped;
    static double s_since = 0;
    if (!s_read) {
        s_read = true;
        readKept();
    }
    const Ped me = game::me();
    const double now = seconds();
    if (g_keep && !s_was) changed(me);  // switched on: what you wear now
    s_was = g_keep;
    if (me != s_ped) {
        s_ped = me;
        s_due = true;
        s_since = now;
    }
    if (!g_keep) s_due = false;
    if (!s_due || now - s_since < 2 || !CAM::IS_GAMEPLAY_CAM_RENDERING() || ENTITY::IS_ENTITY_DEAD(me)) return;
    const std::vector<look::Worn> on = look::on(me);
    if (on.empty()) return;
    s_due = false;
    const Outfit& kept = g_kept[asJason()];
    if (kept.pieces.empty()) return;
    const Outfit wearing = clothesOf(on, kept.man);
    const auto key = [](const Outfit& o) {
        std::vector<uint32_t> ids;
        for (const auto& p : o.pieces) ids.push_back(p.first);
        std::sort(ids.begin(), ids.end());
        return ids;
    };
    if (key(wearing) == key(kept)) return;
    later::run([kept] { wear(kept, true); });
}

}  // namespace wardrobe
