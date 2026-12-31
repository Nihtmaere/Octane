// Octane - the vehicle spawner.
#include "features.h"
#include "models.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace spawner {
namespace {

constexpr int kKindCount = int(sizeof kKinds / sizeof *kKinds);

bool g_getIn = true, g_replace = true, g_noTracker = true;
std::string g_favorites;        // names of models, with a comma after each
menu::Finder g_search;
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

// Waits for a model. True: it is there, and has to be released.
bool load(uint64_t key) {
    requestModel(key);
    for (const double until = seconds() + 10; !modelLoaded(key); WAIT(0))
        if (seconds() > until) return releaseModel(key), false;
    return true;
}

using Dress = std::function<std::string(const Vehicle&)>;

// `room` and `seat`: how far in front of you it needs to be, and whether it has a driver's seat.
void make(uint64_t key, const std::string& name, float room, bool seat, const Dress& dress) {
    if (!modelValid(key)) {
        note(format("spawn %s: the game has no model %016llX", name.c_str(), static_cast<unsigned long long>(key)));
        return say("The game doesn't have the " + name);
    }
    if (!load(key)) return say("The " + name + " didn't load");
    const Ped me = game::me();
    const Entity from = game::mover();
    if (!me.valid()) return;
    // In front of you, or of what you drive, on the ground there. High up or at sea there is none near: then at your own height.
    const Vector3 here = game::position(from);
    const float ahead = room + (from == me ? 0.f : 5.f), heading = ENTITY::GET_ENTITY_HEADING(from);
    Vector3 at = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(from, game::vec(0, ahead, 0));
    at.z = here.z;
    float ground = 0;
    if (game::ground(game::vec(at.x, at.y, here.z + 4), &ground) && ground > here.z - 12) at.z = ground + 1;

    Vehicle v;
    const bool made = spawnVehicle(key, at, heading, &v) && exists(v);
    releaseModel(key);
    note(format("spawn %s: %s at %.1f %.1f %.1f, ground %.1f", name.c_str(), made ? "made" : "refused", at.x, at.y, at.z, ground));
    if (!made) return say("The game refused the " + name);
    g_made.push_back(v);
    unlock(v);
    if (g_getIn && seat) {
        PED::SET_PED_INTO_VEHICLE(me, v, -1);
        for (int i = 0; i < 30 && game::myVehicle() != v; ++i) WAIT(0);  // the old one may only go once you are out of it
        VEHICLE::SET_VEHICLE_ENGINE_ON(v, TRUE, TRUE, FALSE);
    }
    if (g_replace) removeOthers(v);
    const std::string more = dress ? dress(v) : std::string();
    if (g_noTracker) shop::removeTracker(v);
    say("Spawned " + name + more);
}

bool hasSeat(const Kind& kind) { return std::strcmp(kind.title, "Trailers") != 0; }
void make(const Model& m, const Kind& kind) { make(modelKey(m.model), m.name, kind.ahead, hasSeat(kind), {}); }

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

void fillSearch(menu::Page& p) {
    static std::vector<menu::Found> s_all;
    static std::vector<std::pair<const Model*, const Kind*>> s_which;
    if (s_all.empty())
        for (const Kind& kind : kKinds)
            for (int i = 0; i < kind.count; ++i) {
                s_all.push_back({kind.models[i].name, kind.models[i].model});
                s_which.push_back({&kind.models[i], &kind});
            }
    for (const int i : g_search.fill(p, s_all, "vehicle")) {
        const Kind* kind = s_which[size_t(i)].second;
        vehicle(p, s_which[size_t(i)].first, kind).value = [kind] { return std::string(kind->title); };
    }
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

std::string nameOf(uint64_t key) {
    for (const Kind& kind : kKinds)
        for (int i = 0; i < kind.count; ++i)
            if (modelKey(kind.models[i].model) == key) return kind.models[i].name;
    return "";
}

void bring(uint64_t model, const std::string& name, const std::function<std::string(const Vehicle&)>& dress) {
    for (const Kind& kind : kKinds)
        for (int i = 0; i < kind.count; ++i)
            if (modelKey(kind.models[i].model) == model) return make(model, name, kind.ahead, hasSeat(kind), dress);
    make(model, name, 12.f, true, dress);  // one the list doesn't have: far enough for most
}

Vehicle create(uint64_t model, const Vector3& at, float heading) {
    Vehicle v;
    if (!modelValid(model) || !load(model)) return v;
    const bool made = spawnVehicle(model, at, heading, &v) && exists(v);
    releaseModel(model);
    return made ? v : Vehicle();
}

Ped person(uint64_t model, const Vector3& at, float heading) {
    Ped p;
    if (!modelValid(model) || !load(model)) return p;
    const bool made = spawnPed(model, at, heading, &p) && exists(p);
    releaseModel(model);
    return made ? p : Ped();
}

std::string kindOf(uint64_t model, float* room) {
    for (const Kind& kind : kKinds)
        for (int i = 0; i < kind.count; ++i)
            if (modelKey(kind.models[i].model) == model) return *room = kind.ahead, kind.title;
    return "";
}

void erase(const Entity& e) { remove(e); }

void start() {
    config::bind("spawner.get_in", &g_getIn);
    config::bind("spawner.replace", &g_replace);
    config::bind("spawner.no_tracker", &g_noTracker);
    config::bind("spawner.favorites", &g_favorites);
}

menu::Page* page() {
    static menu::Page s_page, s_search, s_favorites;
    s_search.title = "Search Vehicles";
    s_search.fill = fillSearch;
    s_favorites.title = "Favorite Vehicles";
    s_favorites.fill = fillFavorites;
    s_page.title = "Spawn Vehicle";
    s_page.fill = [](menu::Page& p) {
        p.open("Search", &s_search, "Finds a vehicle by its name.").pick = [] { g_search.clear(); };
        p.open("Favorites", &s_favorites, "The vehicles you marked: press right on one in any list, left to take it off.").value = [] {
            return format("%d", int(std::count(g_favorites.begin(), g_favorites.end(), ',')));
        };
        p.heading("Options");
        p.toggle("Get In", &g_getIn, "You sit in the new vehicle at once, with the engine running.");
        p.toggle("Replace the Last One", &g_replace, "The vehicles you spawned before are removed when a new one comes.");
        if (hook::canChangeParts()) p.toggle("No Tracker", &g_noTracker, "Takes the tracker off every vehicle you spawn.");
        p.button("Remove Spawned", "Removes every vehicle you spawned but the one you're in.", [] {
            const int gone = removeOthers(Vehicle{});
            say(gone ? format("Removed %d", gone) : std::string("Nothing to remove"));
        });
        p.heading("By kind");
        for (int i = 0; i < kKindCount; ++i) {
            const Kind* kind = &kKinds[i];
            g_pages[i].title = kind->title;
            g_pages[i].fill = [kind](menu::Page& q) { fillKind(q, *kind); };
            p.open(kind->title, &g_pages[i], "").value = [kind] { return format("%d", kind->count); };
        }
    };
    return &s_page;
}

}  // namespace spawner
