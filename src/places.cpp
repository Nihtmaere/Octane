// Octane - Teleport > Places and Saved Places.
// Places: Octane\places.txt, the named places of gtadb.org's landmark map (CC BY 4.0, see that file), read the first time the page
// opens. A group with many places is split into its parts (Vice City: Crosstown, Downtown...). Positions have no height, so the trip
// goes the waypoint's way: held up high until the ground below loads.
// Saved Places: Octane\saved_places.txt, the exact spot and direction, in the order you saved them.
#include "features.h"
#include "race_logic.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace places {
namespace {

constexpr int kSplitAbove = 60;  // a group with more places than this shows its parts first
constexpr size_t kMostSaved = 100, kLongestName = 30;
constexpr float kNear = 400.f;   // a new spot is named after a place this close

struct Place { float x = 0, y = 0; std::string name, group, part; };
struct Spot { Vector3 at{}; float heading = 0; std::string name; };

std::vector<Place> g_places;
std::vector<std::string> g_groups;  // in order of the file
bool g_read = false;
std::string g_group, g_part;        // what the shown pages list
std::vector<Spot> g_saved;
bool g_savedRead = false;
int g_shown = -1;                   // the saved spot its page shows
menu::Finder g_search;
std::string g_typed;
int g_letter = 0;
const char* const kLetters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ";
double g_sureUntil = 0;

std::vector<std::string> split(const std::string& line) {
    std::vector<std::string> out;
    std::stringstream in(line);
    for (std::string cell; std::getline(in, cell, '|');) out.push_back(cell);
    if (!line.empty() && line.back() == '|') out.emplace_back();
    return out;
}

void readPlaces() {
    if (g_read) return;
    g_read = true;
    std::ifstream in(std::filesystem::path(hook::home() + L"places.txt"), std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const std::vector<std::string> c = split(line);
        if (c.size() < 5 || c[2].empty() || c[3].empty()) continue;
        Place p;
        p.x = std::strtof(c[0].c_str(), nullptr);
        p.y = std::strtof(c[1].c_str(), nullptr);
        p.name = c[2], p.group = c[3], p.part = c[4];
        if (std::find(g_groups.begin(), g_groups.end(), p.group) == g_groups.end()) g_groups.push_back(p.group);
        g_places.push_back(std::move(p));
    }
    // The biggest first, and the odds and ends last.
    auto size = [](const std::string& g) { return std::count_if(g_places.begin(), g_places.end(), [&g](const Place& x) { return x.group == g; }); };
    std::stable_sort(g_groups.begin(), g_groups.end(), [&size](const std::string& a, const std::string& b) {
        if ((a == "Elsewhere") != (b == "Elsewhere")) return b == "Elsewhere";
        return size(a) > size(b);
    });
    note(format("places: %d in %d groups", int(g_places.size()), int(g_groups.size())));
}

std::filesystem::path savedFile() { return std::filesystem::path(hook::home() + L"saved_places.txt"); }

void readSaved() {
    if (g_savedRead) return;
    g_savedRead = true;
    std::ifstream in(savedFile(), std::ios::binary);
    for (std::string line; std::getline(in, line) && g_saved.size() < kMostSaved;) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const std::vector<std::string> c = split(line);
        if (c.size() < 5 || race::logic::cleanName(c[4]).empty()) continue;
        Spot s;
        s.at = game::vec(std::strtof(c[0].c_str(), nullptr), std::strtof(c[1].c_str(), nullptr), std::strtof(c[2].c_str(), nullptr));
        s.heading = std::strtof(c[3].c_str(), nullptr);
        s.name = race::logic::cleanName(c[4]);
        g_saved.push_back(s);
    }
}

void writeSaved() {
    std::ofstream out(savedFile(), std::ios::binary | std::ios::trunc);
    out << "# Octane's saved places, in the order they were saved: x|y|z|heading|name\n";
    for (const Spot& s : g_saved) out << format("%.2f|%.2f|%.2f|%.1f|", double(s.at.x), double(s.at.y), double(s.at.z), double(s.heading)) << s.name << "\n";
    out.close();
    if (!out) say("Couldn't save saved_places.txt");
}

bool valid(int i) { return i >= 0 && size_t(i) < g_saved.size(); }

void goTo(const Place& p) {
    if (teleport::toGround(game::vec(p.x, p.y, 0))) say("Going to " + p.name);
}

// A row for a place, its name cut to fit beside the arrow.
menu::Row& placeRow(menu::Page& page, const Place& p) {
    const std::string where = p.part.empty() ? p.group : p.part + ", " + p.group;
    std::string label = p.name;
    constexpr float kRoom = 0.20f, kText = 0.021f;
    if (hud::width(label, kText) > kRoom) {
        while (label.size() > 1 && hud::width(label + "...", kText) > kRoom) label.pop_back();
        while (!label.empty() && label.back() == ' ') label.pop_back();
        label += "...";
    }
    const std::string help = label == p.name ? where + "." : p.name + ", in " + where + ".";
    return page.button(label, help, [&p] { goTo(p); });
}

std::string uniqueName(const std::string& base) {
    auto taken = [](const std::string& n) { return std::any_of(g_saved.begin(), g_saved.end(), [&n](const Spot& s) { return s.name == n; }); };
    if (!taken(base)) return base;
    for (int i = 2;; ++i)
        if (!taken(format("%s %d", base.c_str(), i))) return format("%s %d", base.c_str(), i);
}

std::string nameHere(const Vector3& at) {
    readPlaces();
    const Place* best = nullptr;
    float bestFar = kNear;
    for (const Place& p : g_places) {
        const float away = std::hypot(p.x - at.x, p.y - at.y);
        if (away < bestFar) best = &p, bestFar = away;
    }
    std::string name = best ? "Near " + best->name : format("Spot %d", int(g_saved.size()) + 1);
    if (name.size() > kLongestName) name = name.substr(0, kLongestName);
    return uniqueName(race::logic::cleanName(name));
}

void saveHere() {
    readSaved();
    if (g_saved.size() >= kMostSaved) return say(format("There are %d saved places already: delete one first", int(kMostSaved)));
    const Entity body = game::mover();
    if (!body.valid()) return;
    Spot s;
    s.at = game::position(body);
    s.heading = ENTITY::GET_ENTITY_HEADING(body);
    s.name = nameHere(s.at);
    g_saved.push_back(s);
    writeSaved();
    say("Saved as " + s.name);
    menu::refresh();
}

void rename() {
    std::string name = race::logic::cleanName(g_typed);
    if (name.empty() || !valid(g_shown)) return say("Type a name first");
    // Keys come as capitals: "BEACH HOUSE" becomes "Beach House", as with races.
    for (size_t i = 1; i < name.size(); ++i) if (name[i] >= 'A' && name[i] <= 'Z' && name[i - 1] != ' ') name[i] = char(name[i] - 'A' + 'a');
    g_saved[size_t(g_shown)].name = name;
    writeSaved();
    menu::back();
}

void fillRename(menu::Page& p) {
    const bool onPad = menu::input() != menu::Input::Keyboard;
    p.typing = &g_typed;
    if (g_typed.size() > kLongestName) g_typed.resize(kLongestName);
    menu::Row& field = p.text(!g_typed.empty() ? g_typed : onPad ? "Pick letters" : "Type a name");
    field.quiet = false;
    field.field = true;
    field.help = onPad ? "Left and right choose a letter, and picking it adds it." : "Type the new name, then press Enter.";
    if (onPad) {
        field.turn = [](int by) { g_letter = (g_letter + by + 37) % 37; };
        field.value = [] { return kLetters[g_letter] == ' ' ? std::string("space") : std::string(1, kLetters[g_letter]); };
        field.pick = [] {
            if (g_typed.size() < kLongestName) g_typed += kLetters[g_letter];
            menu::refresh();
        };
    }
    p.button("Save", "Keeps the new name.", rename);
}

void fillSpot(menu::Page& p) {
    static menu::Page s_rename;
    if (!valid(g_shown)) return;
    p.title = g_saved[size_t(g_shown)].name;
    p.button("Go There", "Takes you, and the vehicle you're in, to this spot, facing the way you faced.", [] {
        if (valid(g_shown) && teleport::toSpot(g_saved[size_t(g_shown)].at, g_saved[size_t(g_shown)].heading, true)) say("Going to " + g_saved[size_t(g_shown)].name);
    });
    s_rename.title = "Rename";
    s_rename.fill = fillRename;
    p.open("Rename", &s_rename, "Give it another name.").pick = [] {
        g_typed = valid(g_shown) ? g_saved[size_t(g_shown)].name : std::string();
        g_letter = 0;
    };
    p.button("Move It Here", "The spot becomes where you are now, facing the way you face.", [] {
        const Entity body = game::mover();
        if (!valid(g_shown) || !body.valid()) return;
        g_saved[size_t(g_shown)].at = game::position(body);
        g_saved[size_t(g_shown)].heading = ENTITY::GET_ENTITY_HEADING(body);
        writeSaved();
        say("Moved here");
    });
    p.button("Delete", "Press twice. The spot is gone.", [] {
        const double now = seconds();
        if (now > g_sureUntil) {
            g_sureUntil = now + 3;
            return say("Press again to delete it");
        }
        g_sureUntil = 0;
        if (!valid(g_shown)) return;
        say("Deleted " + g_saved[size_t(g_shown)].name);
        g_saved.erase(g_saved.begin() + g_shown);
        g_shown = -1;
        writeSaved();
        menu::back();
    });
}

void fillSaved(menu::Page& p) {
    static menu::Page s_spot;
    readSaved();
    s_spot.title = "Saved Place";
    s_spot.fill = fillSpot;
    p.button("Save This Spot", "Keeps where you are and the way you face. It is named after the nearest place, and Rename changes that.", saveHere);
    if (!g_saved.empty()) p.heading(format("Saved (%d)", int(g_saved.size())));
    for (size_t i = 0; i < g_saved.size(); ++i)
        p.open(g_saved[i].name, &s_spot, "Go there, rename it, move it, or delete it.").pick = [i] { g_shown = int(i); };
}

void fillPart(menu::Page& p) {
    p.title = g_part;
    for (const Place& x : g_places)
        if (x.group == g_group && x.part == g_part) placeRow(p, x);
}

void fillGroup(menu::Page& p) {
    static menu::Page s_part;
    s_part.fill = fillPart;
    p.title = g_group;
    std::map<std::string, int> parts;
    int count = 0;
    for (const Place& x : g_places)
        if (x.group == g_group) ++count, ++parts[x.part];
    if (count <= kSplitAbove) {
        for (const Place& x : g_places)
            if (x.group == g_group) placeRow(p, x);
        return;
    }
    for (const auto& [part, n] : parts) {
        if (part.empty()) continue;
        p.open(part, &s_part, format("%d place%s.", n, n == 1 ? "" : "s")).pick = [name = part] { g_part = name; };
    }
    if (parts.count("")) {
        p.heading("Elsewhere in " + g_group);  // places with no part, after the parts
        for (const Place& x : g_places)
            if (x.group == g_group && x.part.empty()) placeRow(p, x);
    }
}

void fillSearch(menu::Page& p) {
    static std::vector<menu::Found> s_all;
    if (s_all.empty())
        for (const Place& x : g_places) s_all.push_back({x.name.c_str(), x.part.empty() ? x.group.c_str() : x.part.c_str()});
    for (const int i : g_search.fill(p, s_all, "place")) placeRow(p, g_places[size_t(i)]);
}

void fillPlaces(menu::Page& p) {
    static menu::Page s_group, s_search;
    readPlaces();
    if (g_places.empty()) {
        p.text("places.txt is missing");
        p.text("Copy the whole Octane folder again");
        return;
    }
    s_group.fill = fillGroup;
    s_search.title = "Search";
    s_search.fill = fillSearch;
    p.open("Search", &s_search, format("Find any of the %d places by its name, or by the part of town it is in.", int(g_places.size()))).pick = [] { g_search.clear(); };
    p.heading("Areas");
    for (const std::string& group : g_groups) {
        const int n = int(std::count_if(g_places.begin(), g_places.end(), [&group](const Place& x) { return x.group == group; }));
        p.open(group, &s_group, format("%d places. From the community map at gtadb.org: some are a little off.", n)).pick = [group] { g_group = group; };
    }
}

}  // namespace

menu::Page* page() {
    static menu::Page s_page;
    s_page.title = "Places";
    s_page.fill = fillPlaces;
    return &s_page;
}

menu::Page* saved() {
    static menu::Page s_page;
    s_page.title = "Saved Places";
    s_page.fill = fillSaved;
    return &s_page;
}

}  // namespace places
