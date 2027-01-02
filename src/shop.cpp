// Octane - the Mod Shop, for the vehicle you're in. Every look and upgrade in this game is a part with a number of its own. Left and
// Right put the next one on at once, Enter shows them all, and the first choice is always what the vehicle came with.
#include "features.h"
#include "colors.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>

#ifdef OCTANE_TEST
std::vector<uint32_t> testFitting(uint32_t slot);
#endif

namespace shop {
namespace {

using Ids = std::vector<uint32_t>;

enum Section { kPaintWork, kLights, kBody, kWheels, kPerformance, kArmor, kInside, kStickers, kSections };
const char* const kTitles[kSections] = {"Paint", "Lights & Glass", "Body", "Wheels", "Performance", "Armor", "Interior", "Stickers & Plates"};

// `slot` is where the part goes (the game's hash of the slot's name). Where the choices come from:
//   Fits     what the game says fits this vehicle
//   Presets  a fixed list of parts that stand for others: the vehicle's own list never shows them
//   Parts    a fixed list of parts that go on as they are
//   Colors   the same, as a palette: `layers` are lists in the same order, put on together, each with its second color
//   Neon     kNeons, all sides or one
constexpr uint32_t kNoLivery = 0;  // the choice that takes every livery off
constexpr uint32_t kTracker = 0x8C570222, kLivery = 0x805D8F10, kNeonKit = 0xCD9DE464;
enum class From { Fits, Presets, Parts, Colors, Neon };
struct Choice {
    Section section;
    const char* name;
    uint32_t slot;
    From from = From::Fits;
    const Part* list = nullptr;
    int count = 0;
    std::array<const uint32_t*, 3> layers = {};
    int side = 0;  // of the neon: 1 front, 2 back, 3 sides, 0 all of them
    std::array<const uint32_t*, 3> glow = {};  // the second color of each layer
    const int16_t* pairs = nullptr;            // its place in `glow` for each color
};
// The game's own armor, which a few models come with and any vehicle takes (found by D-E-N-U). The body's share of the damage that
// still counts goes from half to about nothing, and that covers the engine too.
constexpr uint32_t kWindows = 0xBF7DCC43, kTopArmor = 0x06F8B9A9;
const Part kBodyArmor[] = {{0xCDFB47AB, "Light"}, {0xDB37E224, "Medium"}, {0xF9951EE2, "Heavy"}, {kTopArmor, "Maximum"}};
const Part kGlassArmor[] = {{0xB8F23806, "Bulletproof"}};
const Part kTireArmor[] = {{0x814A5969, "Bulletproof"}};
bool g_safeTank = true;
#define LIST(a) a, int(sizeof a / sizeof *a), {}, 0
#define COLORS(a, ...) From::Colors, nullptr, int(sizeof a / sizeof *a), {a, __VA_ARGS__}, 0
#define GLOW(pairs, ...) {__VA_ARGS__}, pairs
static_assert(sizeof kPaintPairs / sizeof *kPaintPairs == sizeof kMainColors / sizeof *kMainColors);
static_assert(sizeof kRimPairs / sizeof *kRimPairs == sizeof kRimColors1 / sizeof *kRimColors1);
#define NEON(side) From::Neon, nullptr, int(sizeof kNeons / sizeof *kNeons), {}, side
const Choice kChoices[] = {
    {kPaintWork, "Main Color", 0xFDB508CB, COLORS(kMainColors, nullptr, nullptr), GLOW(kPaintPairs, kPaintGlow1, nullptr, nullptr)},
    {kPaintWork, "Second Color", 0x96853611, COLORS(kSecondColors, nullptr, nullptr), GLOW(kPaintPairs, kPaintGlow2, nullptr, nullptr)},
    {kPaintWork, "Third Color", 0x5A3D8325, COLORS(kThirdColors, nullptr, nullptr), GLOW(kPaintPairs, kPaintGlow3, nullptr, nullptr)},
    {kPaintWork, "Finish", 0x1B060A0C, From::Presets, LIST(kFinishes)},
    {kPaintWork, "Livery", kLivery},
    {kPaintWork, "Bike Colors", 0x129C95B7},
    {kPaintWork, "Bike Engine", 0xF7BA2819},
    {kPaintWork, "Bike Exhaust", 0xA111027A},
    {kPaintWork, "Bike Trim", 0x19B52CA7},
    {kPaintWork, "Boat Paint", 0xEE4632B2},
    {kLights, "Neon", kNeonKit, NEON(0)},
    {kLights, "Neon Front", 0x52B492A1, NEON(1)},
    {kLights, "Neon Back", 0x15CEB2AA, NEON(2)},
    {kLights, "Neon Sides", 0xD0A6F538, NEON(3)},
    {kLights, "Headlights", 0xDBA01671},
    {kLights, "Headlight Tint", 0x1EAD7C99},
    {kLights, "Tail Light Tint", 0x95786AEB},
    {kLights, "Window Tint", 0x8FA5BFC6, From::Presets, LIST(kTint)},
    {kLights, "Sun Strip", 0x6AE72F96},
    {kBody, "Front Bumper", 0xE7A4B1F5},
    {kBody, "Rear Bumper", 0x8D48FD33},
    {kBody, "Side Skirts", 0xA0E3AB7F},
    {kBody, "Hood", 0x659DA09B},
    {kBody, "Trunk", 0xB55E9119},
    {kBody, "Spoiler", 0x8CB81681},
    {kBody, "Fenders", 0xEF9F3DC2},
    {kBody, "Doors", 0x87C4912B},
    {kBody, "Roof", 0xBC96A7E5},
    {kBody, "Aero", 0xF6A0EA1C},
    {kBody, "Exhaust", 0x80116E55},
    {kBody, "Exhaust Flames", 0x2A1B3FE0, From::Parts, LIST(kFlames)},
    {kBody, "Bull Bars", 0x7057084C},
    {kBody, "Snorkel", 0x661831AD},
    {kBody, "Towing", 0x8D608FF1},
    {kBody, "Truck Bed", 0x1C9DD6FE},
    {kBody, "Aerials", 0xEE6777A4},
    {kBody, "Badges", 0x3F7F3587},
    {kBody, "Plaques", 0xA49E0F7D},
    {kBody, "Curb Feelers", 0x6A3DB192},
    {kBody, "Bodywork", 0x63E56DDF},
    {kBody, "Chassis", 0xA657751C},
    {kBody, "Styling", 0x11AF89BA},
    {kBody, "Trim", 0xD2D6ADDC},
    {kWheels, "Rim Color", 0x8AC08784, COLORS(kRimColors1, kRimColors2, kRimColors3), GLOW(kRimPairs, kRimGlow1, kRimGlow2, kRimGlow3)},
    {kWheels, "Rim Finish", 0x69916BD7, From::Presets, LIST(kRimFinishes)},
    {kWheels, "Rim Colorway", 0xE3BFB1AC, From::Presets, LIST(kRimColorways)},
    {kWheels, "Rim Size", 0x39D5E253},
    {kWheels, "Tires", 0x90C4FF07},
    {kWheels, "Tire Lettering", 0x1E262ED5},
    {kWheels, "Wheel Size", 0x70CC453C},
    {kWheels, "Wheel Width", 0xAFF34718},
    {kWheels, "Wheel Spacing", 0x8B99C9BC},
    {kWheels, "Track Width", 0x2709D15C},
    {kWheels, "Camber", 0x22102152},
    {kWheels, "Height Front", 0x5DABD1FE},
    {kWheels, "Height Rear", 0xD2BA6A19},
    {kWheels, "Brake Set", 0x7280F71F},
    {kPerformance, "Engine", 0x1324C9DA},
    {kPerformance, "Engine Tune", 0xFB1F80FF},
    {kPerformance, "Transmission", 0x03BC4FB4},
    {kPerformance, "Induction", 0xDA2AA669},
    {kPerformance, "Air Intake", 0xBA5DEDEE},
    {kPerformance, "Nitrous", 0xCF237743},
    {kPerformance, "Brakes", 0x3A25339A},
    {kPerformance, "Suspension", 0xE6DE018F},
    {kPerformance, "Drivetrain", 0x473253EA},
    {kPerformance, "Weight", 0x9C0E774C},
    {kArmor, "Body Armor", 0x76694229, From::Parts, LIST(kBodyArmor)},
    {kArmor, "Glass", kWindows, From::Parts, LIST(kGlassArmor)},
    {kArmor, "Tires", 0xC496B855, From::Parts, LIST(kTireArmor)},
    {kInside, "Interior Color", 0xA00E9BB6, COLORS(kInteriorColors1, nullptr, nullptr)},
    {kInside, "Second Color", 0x32A87BF6, COLORS(kInteriorColors2, nullptr, nullptr)},
    {kInside, "Third Color", 0x7EB78BC5, COLORS(kInteriorColors3, nullptr, nullptr)},
    {kInside, "Layout", 0x3957BE3F},
    {kInside, "Seats", 0xF977AF0D},
    {kInside, "Steering Wheel", 0x74D5E091},
    {kInside, "Speakers", 0x172FEB5A},
    {kInside, "Radio", 0x6E24E5B7},
    {kInside, "Engine Bay", 0xFB653F49},
    {kInside, "Engine Bay Color", 0x3C382D35},
    {kStickers, "Sticker Pack", 0xD1588A4A},
    {kStickers, "Windscreen", 0xAE6293FD},
    {kStickers, "Rear Window", 0x574AC2CD},
    {kStickers, "Side Windows", 0xB341236F},
    {kStickers, "Headlights", 0xA8729566},
    {kStickers, "Plate Style", 0x5F2AC772},
};
constexpr int kCount = int(sizeof kChoices / sizeof *kChoices);
const Choice kRimChoice = {kWheels, "Rims", 0x5FBD8E4D, From::Presets, LIST(kRims)};
constexpr int kRimRow = kCount;  // its place in Car::changed

// One choice of a fixed list.
struct Option {
    std::string name;
    Ids parts;
    Ids glow;             // the second color of each, which not every vehicle has to take
    uint32_t before = 0;  // a part that has to go on first; what it brings may be replaced by `parts`
    int color = -1;       // 0xRRGGBB, if the game told
    int family = 0;       // of the color
};

// What one row did to the vehicle, so that its first choice can undo just that.
struct Change { Ids added, removed; int now = -1; };
struct Car {
    Vehicle v;
    Ids original;                // every part it had before the first change
    Ids own;                     // the parts its model's own versions come with, from parts.txt
    std::map<int, Change> changed;
    std::map<int, Ids> fits;     // what the game says goes on it, asked once
    Ids liveries;                // every livery the game knows for it, not just the model's own
    Ids live;                    // the parts on it now, read once a frame
    double liveAt = -1;
};
std::deque<Car> g_cars;          // the last few, the newest at the end

bool has(const Ids& in, uint32_t id) { return std::find(in.begin(), in.end(), id) != in.end(); }
void drop(Ids& from, uint32_t id) { from.erase(std::remove(from.begin(), from.end(), id), from.end()); }
Ids without(const Ids& a, const Ids& b) {
    Ids out;
    for (uint32_t id : a) if (!has(b, id)) out.push_back(id);
    return out;
}

// The game's own answer to "which parts go in this slot of this vehicle", for build 1.0.2.1. The places were found by menyoo-dx12
// (MIT) and published with Kerosene; the first bytes are compared before anything is called.
Ids fitting(const Vehicle& v, uint32_t slot) {
#ifdef OCTANE_TEST
    (void)v;
    return testFitting(slot);
#else
    struct List { uint32_t room, count; const uint32_t* data; uint64_t spare[2]; };
    static uint8_t* const base = reinterpret_cast<uint8_t*>(getGameBase());
    static const bool s_known = [] {
        static const uint8_t find[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x76, 0x22, 0x70, 0xFF, 0x48, 0x85, 0xC0, 0x74};
        static const uint8_t ask[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x48,
                                      0x4C, 0x89, 0xC6, 0x89, 0xD7, 0xE8, 0xA6, 0x0F, 0x65, 0x01};
        static const uint8_t done[] = {0xE9, 0x1B, 0x00, 0x00, 0x00, 0xCC};
        const bool ok = base && getGameVersion() == 1794606036 && !std::memcmp(base + 0xD35050, find, sizeof find) &&
                        !std::memcmp(base + 0x3817190, ask, sizeof ask) && !std::memcmp(base + 0x4D9C130, done, sizeof done);
        note(ok ? "shop: the game tells which parts fit" : "shop: this game build's part lists are unknown");
        return ok;
    }();
    if (!s_known) return {};
    const uint8_t* object = reinterpret_cast<const uint8_t* (*)(const Entity*)>(base + 0xD35050)(&v);
    if (!object) return {};
    List list = {};
    reinterpret_cast<void (*)(uint32_t, uint32_t, List*)>(base + 0x3817190)(*reinterpret_cast<const uint32_t*>(object + 0x9C), slot, &list);
    Ids out;
    if (list.data && list.count <= 4096) out.assign(list.data, list.data + list.count);
    if (list.data) reinterpret_cast<void (*)(const void*)>(base + 0x4D9C130)(list.data);
    return out;
#endif
}

// Octane\parts.txt: names of parts, and which ones each model comes with. Read once, when the shop is first used.
struct Book {
    std::map<uint32_t, std::string> names;
    std::map<uint64_t, std::string> models;  // the model's key -> its parts, still as text
};
const Book& book() {
    static const Book s_book = [] {
        Book b;
        std::ifstream in(std::filesystem::path(hook::home() + L"parts.txt"), std::ios::binary);
        for (std::string line; std::getline(in, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t cut = line.find('|', 2);
            if (cut == std::string::npos || line[1] != '|') continue;
            const std::string key = line.substr(2, cut - 2), rest = line.substr(cut + 1);
            if (line[0] == 'P') b.names[uint32_t(std::strtoul(key.c_str(), nullptr, 16))] = rest;
            if (line[0] == 'M') b.models[spawner::modelKey(key.c_str())] = rest;
        }
        note(format("shop: parts.txt has %d names and %d models", int(b.names.size()), int(b.models.size())));
        return b;
    }();
    return s_book;
}

// The parts the vehicle's own versions come with.
Ids ownParts(const Vehicle& v) {
    Ids out;
    const auto it = book().models.find(vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, v));  // the whole key: the SDK's list cuts it to 32 bits
    if (it == book().models.end()) return out;
    for (const char* p = it->second.c_str(); *p;) {
        char* end = nullptr;
        out.push_back(uint32_t(std::strtoul(p, &end, 16)));
        if (end == p) break;
        p = *end == ',' ? end + 1 : end;
    }
    return out;
}

Car* carOf(const Vehicle& v) {
    for (Car& c : g_cars) if (c.v == v) return &c;
    if (g_cars.size() == 6) g_cars.pop_front();
    g_cars.push_back(Car{});
    g_cars.back().v = v;
    g_cars.back().original = hook::parts(v);
    Car& c = g_cars.back();
    c.own = ownParts(v);
    std::string counts;
    for (int i = 0; i < kCount; ++i) {
        if (kChoices[i].from != From::Fits) continue;
        Ids& fits = c.fits[i] = fitting(v, kChoices[i].slot);
        fits.erase(std::remove_if(fits.begin(), fits.end(), hook::crashes), fits.end());
        if (kChoices[i].slot == kLivery) {  // the game puts every livery on every vehicle: only the model's own are offered
            const Ids& own = c.own;
            counts += format(" %d liveries in all,", int(fits.size()));
            c.liveries = fits;
            fits.erase(std::remove_if(fits.begin(), fits.end(), [&](uint32_t id) { return !has(own, id); }), fits.end());
            if (std::any_of(c.original.begin(), c.original.end(), [&](uint32_t id) { return has(c.liveries, id); })) fits.push_back(kNoLivery);
        }
        if (!c.fits[i].empty()) counts += format(" %s %d,", kChoices[i].name, int(c.fits[i].size()));
    }
    note(format("shop: %d parts on it; fitting:", int(c.original.size())) + counts);
    return &c;
}

// The car the shop works on; null on foot.
Car* mine() {
    const Vehicle v = game::myVehicle();
    return v.valid() ? carOf(v) : nullptr;
}

const Choice& choice(int row) { return row == kRimRow ? kRimChoice : kChoices[row]; }

// ---- the palettes ----------------------------------------------------------------------------------------------------------------
const char* const kFamilies[] = {"Black & Gray", "White & Silver", "Red", "Orange & Brown", "Yellow & Gold", "Green", "Blue", "Purple", "Pink", "More"};
constexpr int kNoColor = 9;

struct Tone { int family; const char* name; float light; };
Tone toneOf(int color) {
    const float r = float(color >> 16 & 255) / 255, g = float(color >> 8 & 255) / 255, b = float(color & 255) / 255;
    const float high = std::max({r, g, b}), low = std::min({r, g, b}), range = high - low;
    const float light = 0.3f * r + 0.59f * g + 0.11f * b, full = high > 0 ? range / high : 0;
    if (high < 0.10f || (high < 0.16f && full < 0.35f)) return {0, "Black", light};
    if (full < 0.12f) {
        if (high < 0.35f) return {0, "Charcoal", light};
        if (high < 0.62f) return {0, "Gray", light};
        return high < 0.88f ? Tone{1, "Silver", light} : Tone{1, "White", light};
    }
    float hue = high == r ? (g - b) / range : high == g ? 2 + (b - r) / range : 4 + (r - g) / range;
    hue = (hue < 0 ? hue + 6 : hue) * 60;
    const bool dark = high < 0.40f, pale = full < 0.40f;
    if (hue < 14 || hue >= 346) return pale ? Tone{8, dark ? "Dusky Rose" : "Rose", light} : Tone{2, dark ? "Dark Red" : "Red", light};
    if (hue < 42) return high < 0.62f ? Tone{3, dark ? "Dark Brown" : "Brown", light} : pale ? Tone{3, "Beige", light} : Tone{3, "Orange", light};
    if (hue < 68) return dark ? Tone{4, "Olive", light} : pale ? Tone{4, "Cream", light} : high < 0.75f ? Tone{4, "Gold", light} : Tone{4, "Yellow", light};
    if (hue < 165) return {5, dark ? "Dark Green" : pale ? "Pale Green" : "Green", light};
    if (hue < 195) return {6, dark ? "Dark Teal" : pale ? "Pale Teal" : "Teal", light};
    if (hue < 255) return {6, dark ? "Dark Blue" : pale ? "Pale Blue" : "Blue", light};
    if (hue < 295) return {7, dark ? "Dark Purple" : pale ? "Lavender" : "Purple", light};
    return {8, dark ? "Dark Pink" : pale ? "Pale Pink" : "Pink", light};
}

// The color the game gives a part (found by letilav0/VISE); -1 for none.
int colorOf(uint32_t part) {
    uint64_t r = 0, g = 0, b = 0;  // whole cells: the game writes an int into each
    const BOOL told = vh::invoke<BOOL>(0xCC9674C536710C5Cull, part, reinterpret_cast<uint64_t>(&r), reinterpret_cast<uint64_t>(&g),
                                       reinterpret_cast<uint64_t>(&b));
    return told ? int((r & 255) << 16 | (g & 255) << 8 | (b & 255)) : -1;
}

std::vector<Option> paletteOf(const Choice& c) {
    std::vector<Option> out;
    std::vector<float> light;
    int told = 0;
    for (int i = 0; i < c.count; ++i) {
        Option o;
        for (const uint32_t* layer : c.layers) if (layer) o.parts.push_back(layer[i]);
        o.color = colorOf(o.parts[0]);
        told += o.color >= 0;
        for (const uint32_t* layer : c.glow) if (layer) o.glow.push_back(layer[c.pairs[i]]);
        const Tone tone = o.color >= 0 ? toneOf(o.color) : Tone{kNoColor, "Color", float(i)};
        o.name = tone.name;
        o.family = tone.family;
        light.push_back(tone.light);
        out.push_back(o);
    }
    std::vector<size_t> order(out.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        return out[a].family != out[b].family ? out[a].family < out[b].family : light[a] < light[b];
    });
    std::vector<Option> sorted;
    std::map<std::string, int> used;
    for (const size_t i : order) {
        Option o = out[i];
        if (const int n = ++used[o.name]; n > 1) o.name += format(" %d", n);  // the darkest of a name first
        sorted.push_back(o);
    }
    note(format("shop: %s: the game told the color of %d of %d", c.name, told, c.count));
    return sorted;
}

int toneColor(const std::string& name) {  // the swatch of a neon
    static const std::pair<const char*, int> kGlow[] = {{"White", 0xF4F8FF}, {"Blue", 0x1F4BFF}, {"Cyan", 0x19F0FF}, {"Mint", 0x7CFFC4},
        {"Green", 0x22E23C}, {"Yellow", 0xFFE81A}, {"Gold", 0xE0A21C}, {"Orange", 0xFF7A12}, {"Red", 0xF01818}, {"Hot Pink", 0xFF2AA0}, {"Purple", 0x8A2BFF}};
    for (const auto& g : kGlow) if (name == g.first) return g.second;
    return -1;
}

// A fixed list's choices, made when they are first asked for.
const std::vector<Option>& optionsOf(int row) {
    static std::map<int, std::vector<Option>> s_all;
    const auto it = s_all.find(row);
    if (it != s_all.end()) return it->second;
    const Choice& c = choice(row);
    std::vector<Option> out;
    if (c.from == From::Colors) out = paletteOf(c);
    else if (c.from == From::Neon) {
        for (const Neon& n : kNeons) {
            Option o;
            o.name = n.name;
            if (c.side) o.parts = {c.side == 1 ? n.front : c.side == 2 ? n.back : n.sides};
            else o.parts = {n.front, n.back, n.sides}, o.before = n.kit;
            o.color = toneColor(n.name);
            out.push_back(o);
        }
    } else {
        for (int i = 0; i < c.count; ++i) {
            Option o;
            o.name = c.list[i].name;
            o.parts = {c.list[i].id};
            out.push_back(o);
        }
    }
    return s_all[row] = out;
}

bool fixed(int row) { return choice(row).from != From::Fits; }
int countOf(Car& c, int row) { return fixed(row) ? choice(row).count : int(c.fits[row].size()); }
Ids idsOf(Car& c, int row, int i) { return fixed(row) ? optionsOf(row)[size_t(i)].parts : Ids{c.fits[row][size_t(i)]}; }
int colorAt(Car& c, int row, int i) { return i >= 0 && i < countOf(c, row) && fixed(row) ? optionsOf(row)[size_t(i)].color : -1; }

std::string nameOf(Car& c, int row, int i) {
    if (i < 0 || i >= countOf(c, row)) return choice(row).section == kArmor ? "None" : "Stock";
    if (fixed(row)) return optionsOf(row)[size_t(i)].name;
    const uint32_t id = c.fits[row][size_t(i)];
    if (id == kNoLivery) return "None";
    for (const Part& p : kNamed) if (p.id == id) return p.name;
    const auto it = book().names.find(id);
    return it != book().names.end() ? it->second : format("%d", i + 1);
}

const Ids& onNow(Car& c) {
    if (c.liveAt != seconds()) c.live = hook::parts(c.v), c.liveAt = seconds();
    return c.live;
}

// Parts from this row's list that are on the vehicle, and aren't what its model came with: fitted here or anywhere else, such as in
// the game's own shop.
bool fitted(Car& c, const Ids& ids, bool ownToo = false) {
    const Ids& on = onNow(c);
    if (ids[0] == kNoLivery) return std::none_of(on.begin(), on.end(), [&](uint32_t id) { return has(c.liveries, id); });
    return std::all_of(ids.begin(), ids.end(), [&](uint32_t id) { return has(on, id) && (ownToo || !(has(c.own, id) && has(c.original, id))); });
}

// The choice on the vehicle now; -1 is what it came with. A preset stands for other parts and isn't on the vehicle itself, so there
// it's the choice picked here.
int current(Car& c, int row) {
    const From from = choice(row).from;
    const auto it = c.changed.find(row);
    const int picked = it == c.changed.end() ? -1 : it->second.now;
    if (from == From::Presets && picked >= 0) return picked;
    for (int i = countOf(c, row) - 1; i >= 0; --i)
        if (from == From::Fits ? fitted(c, {c.fits[row][size_t(i)]}) : fitted(c, optionsOf(row)[size_t(i)].parts, choice(row).section == kArmor)) return i;
    return from == From::Fits ? picked : -1;
}

void put(const Vehicle& v, const Ids& off, const Ids& on) {
    for (uint32_t id : off) hook::removePart(v, id);
    for (uint32_t id : on) hook::addPart(v, id);
}

std::string list(const char* sign, const Ids& ids) {  // for the log, when there are few
    std::string out;
    if (ids.size() <= 8) for (uint32_t id : ids) out += format("%s%08X", sign, id);
    return out;
}

// None for a row of armor: also what the vehicle came with, or had when it left My Garage. Back to Stock brings the model's own back.
void unarmor(Car& c, int row) {
    Change& ch = c.changed[row];
    const Ids before = hook::parts(c.v);
    if (choice(row).slot == kWindows) {  // glass is in the place of the windows: without others there would be none
        Ids windows = ch.removed;
        if (windows.empty())
            for (uint32_t id : fitting(c.v, kWindows)) if (windows.empty() && has(c.own, id) && id != kGlassArmor[0].id) windows.push_back(id);
        if (windows.empty()) {
            note("shop: no normal windows known for this vehicle");
            return say("Glass: no normal windows found for this vehicle, so it stays");
        }
        put(c.v, {}, windows);
    }
    Ids off = ch.added;
    for (int i = 0; i < choice(row).count; ++i) off.push_back(choice(row).list[i].id);
    const Ids now = hook::parts(c.v);
    for (uint32_t id : off) if (has(now, id)) hook::removePart(c.v, id);
    const Ids after = hook::parts(c.v);
    note(format("shop: %s taken off:", choice(row).name) + list(" +", without(after, before)) + list(" -", without(before, after)));
    ch = Change{};
    c.liveAt = -1;
}

void fit(Car& c, int row, int i) {
    Change& ch = c.changed[row];
    const Ids glow = i >= 0 && fixed(row) ? optionsOf(row)[size_t(i)].glow : Ids{};
    if (i == current(c, row) && without(glow, onNow(c)).empty()) return;
    c.liveAt = -1;
    const Ids before = hook::parts(c.v);
    if (before.empty()) return say("This vehicle can't be changed");
    if (i < 0 && choice(row).section == kArmor) return unarmor(c, row);
    if (i < 0) {
        put(c.v, ch.added, ch.removed);
        // A performance upgrade fitted elsewhere comes off too: stock there is the vehicle without one.
        int other = 0;
        if (choice(row).section == kPerformance)
            for (int k = 0; k < countOf(c, row); ++k) 
                if (const Ids ids = idsOf(c, row, k); fitted(c, ids)) hook::removePart(c.v, ids[0]), ++other;
        note(format("shop: %s back to stock, %d off, %d on, %d fitted elsewhere off", choice(row).name, int(ch.added.size()),
                    int(ch.removed.size()), other));
        ch = Change{};
        c.liveAt = -1;
        return;
    }
    const Ids ids = idsOf(c, row, i);
    if (const uint32_t first = fixed(row) ? optionsOf(row)[size_t(i)].before : 0) hook::addPart(c.v, first);
    bool taken = true;
    if (ids[0] == kNoLivery) {
        for (uint32_t id : before) if (has(c.liveries, id)) hook::removePart(c.v, id);
    } else {
        for (uint32_t id : ids) taken = hook::addPart(c.v, id) && taken;
        for (uint32_t id : glow) hook::addPart(c.v, id);
    }
    const Ids after = hook::parts(c.v), came = without(after, before), went = without(before, after);
    note(format("shop: %s %s (%08X): %s, %d came, %d went", choice(row).name, nameOf(c, row, i).c_str(), ids[0], taken ? "taken" : "refused",
                int(came.size()), int(went.size())) + list(" +", came) + list(" -", went));
    const bool nothing = ids[0] != kNoLivery && choice(row).from != From::Presets && came.empty() && std::none_of(ids.begin(), ids.end(), [&](uint32_t id) { return has(before, id); });
    if (!taken || nothing) {
        put(c.v, came, went);
        return say(std::string(choice(row).name) + ": that one doesn't go on this vehicle");
    }
    for (uint32_t p : went) has(ch.added, p) ? drop(ch.added, p) : ch.removed.push_back(p);
    for (uint32_t p : came) has(ch.removed, p) ? drop(ch.removed, p) : ch.added.push_back(p);
    ch.now = i;
    c.liveAt = -1;
}

void withCar(int row, const std::function<void(Car&, int)>& run) {
    if (Car* c = mine()) run(*c, row);
    else menu::refresh();
}

void stock() {
    Car* c = mine();
    if (!c) return;
    const Ids now = hook::parts(c->v);
    if (now.empty() || c->original.empty()) return say("This vehicle can't be changed");
    put(c->v, without(now, c->original), without(c->original, now));
    const Ids then = hook::parts(c->v);
    note(format("shop: all stock, %d parts still differ", int(without(then, c->original).size() + without(c->original, then).size())));
    c->changed.clear();
    c->liveAt = -1;
    say("Back to how it came");
}

// The best of each kind that the game has a name for.
void upgrade() {
    Car* c = mine();
    if (!c) return;
    int done = 0;
    for (int row = 0; row < kCount; ++row) {
        if (kChoices[row].section != kPerformance) continue;
        for (int i = countOf(*c, row) - 1; i >= 0; --i) {
            const std::string name = nameOf(*c, row, i);
            if (name != "Stage 4" && name != "Level 3" && name != "Supercharger" && name != "Full Intake" && name != "Nitrous" && name != "Electric Boost") continue;
            fit(*c, row, i);
            done += current(*c, row) == i;
            break;
        }
    }
    say(done ? format("Upgrades fitted: %d", done) : std::string("Nothing to upgrade on this vehicle"));
}

// The strongest of everything, or nothing.
void armor(bool on) {
    Car* c = mine();
    if (!c) return;
    int kinds = 0, done = 0;
    for (int row = 0; row < kCount; ++row) {
        if (kChoices[row].section != kArmor) continue;
        const int want = on ? kChoices[row].count - 1 : -1;
        fit(*c, row, want);
        ++kinds;
        done += current(*c, row) == want;
    }
    if (done == kinds) say(on ? "Full Armor is on" : "The armor is off");
    else say(format(on ? "Armor: %d of %d went on" : "Armor: %d of %d are off", done, kinds));
}

bool onFoot(menu::Page& p) {
    if (mine()) return false;
    p.text("Get in a vehicle first");
    return true;
}

menu::Page g_lists[kCount], g_sections[kSections], g_rims, g_family;
int g_familyRow = 0, g_familyShown = 0;  // the palette and the part of it that g_family lists
menu::Finder g_findRims;

void pickRow(menu::Page& p, Car& c, int row, int i) {
    menu::Row& r = p.button(nameOf(c, row, i), "", [row, i] { withCar(row, [i](Car& k, int which) { fit(k, which, i); }); });
    r.value = [row, i] {
        Car* k = mine();
        return std::string(k && current(*k, row) == i ? "On" : "");
    };
    if (const int color = colorAt(c, row, i); color >= 0) r.swatch = [color] { return color; };
}

// A palette is too long for one list: its colors are behind their families.
void fillPalette(menu::Page& p, Car& c, int row) {
    g_family.fill = [](menu::Page& q) {
        if (onFoot(q)) return;
        q.title = kFamilies[g_familyShown];
        const auto& all = optionsOf(g_familyRow);
        for (int i = 0; i < int(all.size()); ++i) if (all[size_t(i)].family == g_familyShown) pickRow(q, *mine(), g_familyRow, i);
    };
    pickRow(p, c, row, -1);
    const auto& all = optionsOf(row);
    for (int f = 0; f <= kNoColor; ++f) {
        std::vector<int> colors;
        for (const Option& o : all) if (o.family == f) colors.push_back(o.color);
        if (colors.empty()) continue;
        menu::Row& r = p.open(kFamilies[f], &g_family, "");
        r.pick = [row, f] {
            g_familyRow = row;
            g_familyShown = f;
            g_family.title = kFamilies[f];
            g_family.cursor = 0;
        };
        r.value = [n = int(colors.size())] { return format("%d", n); };
        r.swatch = [color = colors[colors.size() * 2 / 3]] { return color; };
    }
}

const char* helpOf(int row) {
    if (choice(row).section == kArmor) {
        if (choice(row).slot == kWindows) return "Bulletproof windows. A window tint takes their place, so pick one or the other.";
        return choice(row).count > 1 ? "Maximum lets almost no damage through. It covers the engine too." : "Tires that don't burst: not from bullets, and not from spike strips.";
    }
    switch (choice(row).from) {
        case From::Colors: return "Left and Right go through all of them. Enter shows them by color.";
        case From::Neon: return choice(row).side ? "The light of this side only. Pick a Neon color first: that brings the tubes."
                                                 : "Neon lights under the vehicle, on every side. Best seen at night.";
        default: return "Left and Right change it at once. Enter shows them all.";
    }
}

void rowFor(menu::Page& p, Car& c, int row) {
    const int count = countOf(c, row);
    if (!count) return;
    g_lists[row].title = choice(row).name;
    g_lists[row].fill = [row](menu::Page& q) {
        if (onFoot(q)) return;
        Car& car = *mine();
        if (choice(row).from == From::Colors) return fillPalette(q, car, row);
        for (int i = -1; i < countOf(car, row); ++i) pickRow(q, car, row, i);
    };
    menu::Row& r = p.open(choice(row).name, &g_lists[row], helpOf(row));
    if (row == 0 || choice(row).slot == kNeonKit) {  // new: all the colors, and the neon
        r.fresh = row == 0 ? "palette" : "neon";
        g_lists[row].news = {r.fresh};
    }
    r.turn = [row](int by) {
        withCar(row, [by](Car& k, int me) {
            const int n = countOf(k, me) + 1;  // stock comes first
            fit(k, me, n > 1 ? (current(k, me) + 1 + by + n) % n - 1 : -1);
        });
    };
    r.value = [row] {
        Car* k = mine();
        return k ? nameOf(*k, row, current(*k, row)) : std::string("-");
    };
    if (choice(row).from == From::Colors || choice(row).from == From::Neon)
        r.swatch = [row] {
            Car* k = mine();
            return k ? colorAt(*k, row, current(*k, row)) : -1;
        };
}

void fillRims(menu::Page& p) {
    if (onFoot(p)) return;
    static std::vector<menu::Found> s_all;
    if (s_all.empty()) for (const Part& r : kRims) s_all.push_back({r.name, nullptr});
    const auto hits = g_findRims.fill(p, s_all, "rim");
    const auto rim = [&p](const char* name, int i) {
        p.button(name, "", [i] { withCar(kRimRow, [i](Car& c, int r) { fit(c, r, i); }); }).value = [i] {
            Car* c = mine();
            return std::string(c && current(*c, kRimRow) == i ? "On" : "");
        };
    };
    if (g_findRims.text.empty()) rim("Stock", -1);
    for (const int i : hits) rim(kRims[i].name, i);
}

void fillSection(menu::Page& p, Section section) {
    if (onFoot(p)) return;
    Car& c = *mine();
    if (section == kPerformance) p.button("Full Upgrade", "The best engine, transmission, induction and boost this vehicle takes.", upgrade);
    if (section == kArmor)
        p.button("Full Armor", "Maximum body armor, bulletproof glass and tires. My Garage keeps it with the car.", [] { armor(true); }).fresh = "armor";
    if (section == kWheels) {
        g_rims.title = "Rims";
        g_rims.fill = fillRims;
        menu::Row& rims = p.open("Rims", &g_rims, "475 rims, by name: type one, or pick letters with a pad.");
        rims.pick = [] { g_findRims.clear(); };
        rims.value = [] {
            Car* k = mine();
            return k ? nameOf(*k, kRimRow, current(*k, kRimRow)) : std::string("-");
        };
    }
    for (int i = 0; i < kCount; ++i) if (kChoices[i].section == section) rowFor(p, c, i);
    if (section == kArmor) {
        p.toggle("Protect Fuel Tank", &g_safeTank, "With Maximum body armor, the fuel tank can't be damaged or catch fire.");
        p.button("Remove Armor", "Takes all of it off, also what the vehicle came with.", [] { armor(false); });
    }
    if (p.rows.empty()) p.text("Nothing for this vehicle");
}

void tracker() {
    const Vehicle v = game::myVehicle();
    if (!v.valid()) return;
    say(removeTracker(v) ? "The tracker is off" : "This vehicle has no tracker");
}

}  // namespace

int removeTracker(const Vehicle& v) {
    if (!hook::canChangeParts()) return 0;
    Ids known = fitting(v, kTracker);
    for (uint32_t id : {0x8BC8BE8Du, 0x3A402C7Eu, 0xBCD8A25Fu, 0x2147F71Cu, 0x6CFDDD3Eu}) known.push_back(id);
    int off = 0;
    for (uint32_t id : hook::parts(v)) {
        if (!has(known, id)) continue;
        hook::removePart(v, id);
        const bool gone = !has(hook::parts(v), id);
        note(format("shop: tracker %08X %s", id, gone ? "taken off" : "stayed on"));
        off += gone;
    }
    for (Car& c : g_cars) if (c.v == v) {
        for (uint32_t id : known) drop(c.original, id);  // stock doesn't bring it back
        c.liveAt = -1;
    }
    return off;
}

// A part can bring others or push them out, and a new vehicle may take a moment to tell its parts: so it looks again after each go.
int wear(const Vehicle& v, const std::vector<uint32_t>& saved) {
    Ids now = hook::parts(v);
    for (const double until = seconds() + 2; now.empty() && seconds() < until; now = hook::parts(v)) WAIT(0);
    if (now.empty()) return -1;
    // Parts changed in the car's first moments left it without working lights, even the same parts that work when the shop puts
    // them on later (2026-12-19): the car gets a second first.
    for (const double until = seconds() + 1; seconds() < until;) WAIT(0);
    now = hook::parts(v);
    if (now.empty()) return -1;
    Ids parts;
    for (uint32_t id : saved) if (!hook::crashes(id) || has(now, id)) parts.push_back(id);
    Ids off = without(now, parts), on = without(parts, now);
    // Added first, as the shop does: the game takes out what each one replaces by itself. Taking parts out straight away left
    // cars without working lights (2026-12-19); only what is still extra afterwards is taken out.
    if (!on.empty()) {
        put(v, {}, on);
        WAIT(0);
        now = hook::parts(v);
        if (now.empty()) return -1;
        off = without(now, parts), on = without(parts, now);
        std::string extra;
        for (uint32_t id : off) {
            const auto name = book().names.find(id);
            extra += format(" %08X", id) + (name != book().names.end() ? " " + name->second : std::string()) + ",";
        }
        note(format("shop: saved parts added, %d still extra:", int(off.size())) + extra);
    }
    for (int go = 1; go <= 8 && !(off.empty() && on.empty()); ++go) {
        note(format("shop: putting saved parts on, go %d: %d off, %d on", go, int(off.size()), int(on.size())));
        put(v, off, on);
        WAIT(0);
        now = hook::parts(v);
        if (now.empty()) return -1;  // the vehicle is gone
        off = without(now, parts), on = without(parts, now);
    }
    for (uint32_t id : off) note(format("shop: %08X stayed on", id));
    for (uint32_t id : on) note(format("shop: %08X didn't go on", id));
    g_cars.erase(std::remove_if(g_cars.begin(), g_cars.end(), [&v](const Car& c) { return c.v == v; }), g_cars.end());  // this is how it came
    return int(off.size() + on.size());
}

void start() { config::bind("shop.protect_tank", &g_safeTank); }

// Each tire has a flag of its own that keeps bullets out (the SDK's list has no name for it). The game skips wheels a vehicle hasn't got.
constexpr int kTires = 8;
void bulletproof(const Vehicle& v, int tire, bool on) { vh::invoke<void>(0x066BB7701A1F08A3ull, v, tire, BOOL(on)); }

// Every frame, as a repair or other wheels may undo any of it. The vehicle's switch stops spike strips but not the police's bullets, the
// tires' own flags are for those (2026-12-23), and a tire that bursts all the same is mended at once.
void keepTires(const Vehicle& v, double now) {
    static double s_noted = -100;
    if (VEHICLE::GET_VEHICLE_TYRES_CAN_BURST(v)) {
        note("armor: the tires could burst again, so that is off once more");
        VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(v, FALSE);
    }
    for (int i = 0; i < kTires; ++i) {
        bulletproof(v, i, true);
        if (!VEHICLE::IS_VEHICLE_TYRE_BURST(v, i, FALSE)) continue;
        VEHICLE::SET_VEHICLE_TYRE_FIXED(v, i);
        if (now - s_noted < 5) continue;
        s_noted = now;
        note(format("armor: tire %d burst all the same, mended", i));
    }
}

// What the armor parts leave out are switches on the vehicle, which the game forgets with it: no part protects the fuel tank, and the
// tire part only makes tires tougher. The last few vehicles you were in keep them.
void tick(double now) {
    struct Armored { Vehicle v; bool tank, tires; };
    static Timer timer{1.0};
    static std::deque<Armored> s_all;
    if (!hook::canChangeParts()) return;
    const Vehicle v = game::myVehicle();
    if (!v.valid()) return;
    auto it = std::find_if(s_all.begin(), s_all.end(), [&v](const Armored& a) { return a.v == v; });
    if (it != s_all.end() && it->tires) keepTires(v, now);
    if (!timer.due(now)) return;
    const Ids on = hook::parts(v);
    if (on.empty()) return;  // not told this time
    const bool tank = g_safeTank && has(on, kTopArmor), tires = has(on, kTireArmor[0].id);
    if (it == s_all.end()) {
        if (!tank && !tires) return;
        if (s_all.size() == 8) s_all.pop_front();
        s_all.push_back({v, false, false});
        it = s_all.end() - 1;
    }
    if (tank || it->tank) {
        VEHICLE::SET_DISABLE_VEHICLE_PETROL_TANK_DAMAGE(v, tank);
        VEHICLE::SET_DISABLE_VEHICLE_PETROL_TANK_FIRES(v, tank);
    }
    if (tires != it->tires) {
        VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(v, !tires);
        for (int i = 0; i < kTires; ++i) bulletproof(v, i, tires);
    }
    if (tank != it->tank || tires != it->tires)
        note(format("armor: fuel tank %s, tires %s", tank ? "protected" : "as usual", tires ? "can't burst" : "as usual"));
    it->tank = tank;
    it->tires = tires;
    if (!tank && !tires) s_all.erase(it);
}

menu::Page* page() {
    static menu::Page s_page;
    s_page.title = "Mod Shop";
    s_page.news = {"palette", "neon", "armor", "plate"};
    g_sections[kArmor].news = {"armor"};
    g_sections[kPaintWork].news = {"palette"};
    g_sections[kLights].news = {"neon"};
    s_page.fill = [](menu::Page& p) {
        const auto plates = [&p] { p.open("License Plate", plate::page(), "Your own text on the plates.").fresh = "plate"; };
        if (onFoot(p)) return plates();  // you can write it anywhere
        for (int s = 0; s < kSections; ++s) {
            g_sections[s].title = kTitles[s];
            g_sections[s].fill = [s](menu::Page& q) { fillSection(q, Section(s)); };
            p.open(kTitles[s], &g_sections[s], "");
        }
        plates();
        p.heading("Whole vehicle");
        p.button("Remove Tracker", "Takes off the tracker it came with.", tracker);
        p.button("Back to Stock", "Undoes everything you changed here.", stock);
    };
    return &s_page;
}

}  // namespace shop
