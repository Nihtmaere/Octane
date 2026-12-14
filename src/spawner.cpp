// Octane - the vehicle spawner.
#include "features.h"
#include "models.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <vector>

namespace spawner {
namespace {

constexpr int kKindCount = int(sizeof kKinds / sizeof *kKinds);

bool g_getIn = true, g_replace = true, g_noTracker = true;
std::string g_favorites;        // names of models, with a comma after each
std::string g_search;
int g_letter = 0;               // the one a pad would add next, of those that can come
std::vector<Vehicle> g_made;    // oldest first

// Natives that take a model want the game's whole 64-bit key; the SDK's list still cuts it to 32.
BOOL modelValid(uint64_t key) { return vh::invoke<BOOL>(0xF848F103C6D37271ull, key); }
void requestModel(uint64_t key) { vh::invoke<void>(0x9DB903CF05D701C5ull, key, FALSE); }
BOOL modelLoaded(uint64_t key) { return vh::invoke<BOOL>(0x622A2E49ED7C4747ull, key); }
void releaseModel(uint64_t key) { vh::invoke<void>(0xD742B065B5269106ull, key); }

bool exists(const Vehicle& v) { return v.valid() && ENTITY::DOES_ENTITY_EXIST(v); }

void remove(Vehicle v) {
    if (exists(v)) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&v));  // the native takes the address of the reference
}

// Every vehicle made here but `keep` and the one you sit in. How many went?
int removeOthers(const Vehicle& keep) {
    const Vehicle mine = game::myVehicle();
    std::vector<Vehicle> stay;
    int gone = 0;
    for (const Vehicle& v : g_made) {
        if (v == keep || v == mine) stay.push_back(v);
        else if (exists(v)) remove(v), ++gone;
    }
    g_made = stay;
    return gone;
}

void unlock(const Vehicle& v) {
    VEHICLE::SET_VEHICLE_DOORS_LOCKED(v, 1);
    vh::invoke<void>(0xE0EF4FFB6A7C23C7ull, v, FALSE);  // the immobilizer: without this you would have to hot-wire it
}

void make(const Model& m, const Kind& kind) {
    const uint64_t key = modelKey(m.model);
    if (!modelValid(key)) {
        note(format("spawn %s: the game has no model %016llX", m.model, static_cast<unsigned long long>(key)));
        return say(std::string("The game doesn't have the ") + m.name);
    }
    requestModel(key);
    for (const double until = seconds() + 10; !modelLoaded(key);) {
        if (seconds() > until) {
            releaseModel(key);
            return say(std::string("The ") + m.name + " didn't load");
        }
        WAIT(0);
    }
    const Ped me = game::me();
    const Entity from = game::mover();
    if (!me.valid()) return;
    // In front of you, or of what you drive, on the ground there. High up or at sea there is none near: then at your own height.
    const Vector3 here = game::position(from);
    const float ahead = kind.ahead + (from == me ? 0.f : 5.f), heading = ENTITY::GET_ENTITY_HEADING(from);
    Vector3 at = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(from, game::vec(0, ahead, 0));
    at.z = here.z;
    float ground = 0;
    if (game::ground(game::vec(at.x, at.y, here.z + 4), &ground) && ground > here.z - 12) at.z = ground + 1;

    Vehicle v;
    const bool made = spawnVehicle(key, at, heading, &v) && exists(v);
    releaseModel(key);
    note(format("spawn %s: %s at %.1f %.1f %.1f, ground %.1f", m.model, made ? "made" : "refused", at.x, at.y, at.z, ground));
    if (!made) return say(std::string("The game refused the ") + m.name);
    g_made.push_back(v);
    unlock(v);
    const bool seat = std::strcmp(kind.title, "Trailers") != 0;
    if (g_getIn && seat) {
        PED::SET_PED_INTO_VEHICLE(me, v, -1);
        for (int i = 0; i < 30 && game::myVehicle() != v; ++i) WAIT(0);  // the old one may only go once you are out of it
        VEHICLE::SET_VEHICLE_ENGINE_ON(v, TRUE, TRUE, FALSE);
    }
    if (g_replace) removeOthers(v);
    if (g_noTracker) shop::removeTracker(v);
    say(std::string("Spawned ") + m.name);
}

menu::Page g_pages[kKindCount];

bool isFavorite(const Model& m) { return ("," + g_favorites).find("," + std::string(m.model) + ",") != std::string::npos; }

void setFavorite(const Model& m, bool on) {
    if (on == isFavorite(m)) return;
    const std::string entry = std::string(m.model) + ",";
    if (on) g_favorites += entry;
    else g_favorites.erase(("," + g_favorites).find("," + entry), entry.size());
}

menu::Row& vehicle(menu::Page& p, const Model* m, const Kind* kind) {
    menu::Row& row = p.button(m->name, "", [m, kind] { later::run([m, kind] { make(*m, *kind); }); });
    row.star = [m] { return isFavorite(*m); };
    row.turn = [m](int by) { setFavorite(*m, by > 0); };
    return row;
}

void fillKind(menu::Page& p, const Kind& kind) {
    for (int i = 0; i < kind.count; ++i) vehicle(p, &kind.models[i], &kind);
}

void fillFavorites(menu::Page& p) {  // in the order you added them; one you take off stays here until you leave
    for (size_t at = 0, end; (end = g_favorites.find(',', at)) != std::string::npos; at = end + 1)
        for (const Kind& kind : kKinds)
            for (int i = 0; i < kind.count; ++i)
                if (g_favorites.compare(at, end - at, kind.models[i].model) == 0) vehicle(p, &kind.models[i], &kind).value = [&kind] { return std::string(kind.title); };
    if (p.rows.empty()) p.text("Press right on a vehicle to add it");
}

// Small letters and digits only: "8F", "8-f" and "8 f" are the same to the search.
std::string plain(const std::string& text) {
    std::string out;
    for (const char c : text) if (std::isalnum(static_cast<unsigned char>(c))) out += char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// How well a name answers: 0 starts with it, 1 a word of it does, 2 has it somewhere, 3 only the game's own name does, 4 not at all.
int rank(const Model& m, const std::string& wanted) {
    const std::string name = m.name;
    if (plain(name).compare(0, wanted.size(), wanted) == 0) return 0;
    for (size_t i = name.find(' '); i != std::string::npos; i = name.find(' ', i + 1))
        if (plain(name.substr(i)).compare(0, wanted.size(), wanted) == 0) return 1;
    if (plain(name).find(wanted) != std::string::npos) return 2;
    return plain(m.model).find(wanted) != std::string::npos ? 3 : 4;
}

void fillSearch(menu::Page& p) {
    struct Hit { int rank; const Model* model; const Kind* kind; };
    const std::string wanted = plain(g_search);
    std::vector<Hit> hits;
    std::string next;  // the letters that still lead somewhere
    for (const Kind& kind : kKinds)
        for (int i = 0; i < kind.count; ++i) {
            const Model* m = &kind.models[i];
            const int r = rank(*m, wanted);
            if (r == 4) continue;
            hits.push_back({r, m, &kind});
            const std::string name = plain(m->name);
            for (size_t at = name.find(wanted); at != std::string::npos && at + wanted.size() < name.size(); at = name.find(wanted, at + 1)) {
                next += name[at + wanted.size()];
                if (wanted.empty()) break;  // nothing yet: first letters
            }
        }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) {
        return a.rank != b.rank ? a.rank < b.rank : std::strcmp(a.model->name, b.model->name) < 0;
    });
    std::sort(next.begin(), next.end());
    next.erase(std::unique(next.begin(), next.end()), next.end());

    const bool pad = menu::input() != menu::Input::Keyboard;
    menu::Row& field = p.text(!g_search.empty() ? g_search : pad ? "Pick letters" : "Type a name");
    field.quiet = false;
    field.field = true;
    if (!pad) {
        field.help = "Type part of a name. Enter spawns the vehicle you are on, the arrows move through the list.";
    } else {
        field.help = std::string("Left and right choose a letter, ") + (menu::input() == menu::Input::Xbox ? "A adds it, X" : "cross adds it, square") +
                     " takes the last one off. Only letters that still lead to a vehicle are offered.";
        if (!next.empty()) {
            const int n = int(next.size());
            g_letter = std::clamp(g_letter, 0, n - 1);
            field.turn = [n](int by) { g_letter = (g_letter + by + n) % n; };
            field.value = [next] { return std::string(1, char(std::toupper(static_cast<unsigned char>(next[size_t(g_letter)])))); };
            field.pick = [next] {
                g_search += char(std::toupper(static_cast<unsigned char>(next[size_t(g_letter)])));
                g_letter = 0;
                menu::refresh();
            };
        }
    }
    if (!field.value) {
        const int n = int(hits.size());
        field.value = [n] { return format("%d found", n); };
    }
    for (const Hit& hit : hits) {
        const Kind* kind = hit.kind;
        vehicle(p, hit.model, kind).value = [kind] { return std::string(kind->title); };
    }
    if (hits.empty()) p.text("No vehicle has that name");
}

}  // namespace

// The game's key for a model: the low half of MurmurHash3 (x64, 128 bits, seed 0) of its name.
uint64_t modelKey(const char* name) {
    auto turn = [](uint64_t x, int by) { return x << by | x >> (64 - by); };
    auto mix = [](uint64_t k) {
        k = (k ^ k >> 33) * 0xFF51AFD7ED558CCDull;
        k = (k ^ k >> 33) * 0xC4CEB9FE1A85EC53ull;
        return k ^ k >> 33;
    };
    constexpr uint64_t c1 = 0x87C37B91114253D5ull, c2 = 0x4CF5AD432745937Full;
    const size_t length = std::strlen(name);
    uint64_t h1 = 0, h2 = 0;
    size_t at = 0;
    for (; at + 16 <= length; at += 16) {
        uint64_t k[2];
        std::memcpy(k, name + at, 16);
        h1 ^= turn(k[0] * c1, 31) * c2;
        h1 = (turn(h1, 27) + h2) * 5 + 0x52DCE729;
        h2 ^= turn(k[1] * c2, 33) * c1;
        h2 = (turn(h2, 31) + h1) * 5 + 0x38495AB5;
    }
    uint64_t rest[2] = {0, 0};  // an empty half changes nothing
    std::memcpy(rest, name + at, length - at);
    h2 ^= turn(rest[1] * c2, 33) * c1;
    h1 ^= turn(rest[0] * c1, 31) * c2;
    h1 ^= length;
    h2 ^= length;
    h1 += h2;
    h2 += h1;
    return mix(h1) + mix(h2);
}

void start() {
    config::bind("spawner.get_in", &g_getIn);
    config::bind("spawner.replace", &g_replace);
    config::bind("spawner.no_tracker", &g_noTracker);
    config::bind("spawner.favorites", &g_favorites);
}

void row(menu::Page& page) {
    static menu::Page s_page, s_search, s_favorites;
    s_search.title = "Search Vehicles";
    s_search.typing = &g_search;
    s_search.fill = fillSearch;
    s_favorites.title = "Favorite Vehicles";
    s_favorites.fill = fillFavorites;
    s_page.title = "Spawn Vehicle";
    s_page.fill = [](menu::Page& p) {
        p.open("Search", &s_search, "Finds a vehicle by its name.").pick = [] {
            g_search.clear();
            g_letter = 0;
        };
        p.open("Favorites", &s_favorites, "The vehicles you marked: press right on one in any list, left to take it off.").value = [] {
            return format("%d", int(std::count(g_favorites.begin(), g_favorites.end(), ',')));
        };
        p.toggle("Get In", &g_getIn, "You sit in the new vehicle at once, with the engine running.");
        p.toggle("Replace the Last One", &g_replace, "The vehicles you spawned before are removed when a new one comes.");
        if (hook::canChangeParts()) p.toggle("No Tracker", &g_noTracker, "Takes the tracker off every vehicle you spawn.");
        p.button("Remove Spawned", "Removes every vehicle you spawned but the one you're in.", [] {
            const int gone = removeOthers(Vehicle{});
            say(gone ? format("Removed %d", gone) : std::string("Nothing to remove"));
        });
        for (int i = 0; i < kKindCount; ++i) {
            const Kind* kind = &kKinds[i];
            g_pages[i].title = kind->title;
            g_pages[i].fill = [kind](menu::Page& q) { fillKind(q, *kind); };
            p.open(kind->title, &g_pages[i], "").value = [kind] { return format("%d", kind->count); };
        }
    };
    page.open("Spawn Vehicle", &s_page, "Over 300 vehicles, sorted by kind.");
}

}  // namespace spawner
