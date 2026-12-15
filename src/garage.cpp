// Octane - My Garage: vehicles you saved, each with every part that was on it. Octane\garage.txt has one per line, in the order you
// saved them.
#include "features.h"
#include "race_logic.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace garage {
namespace {

constexpr size_t kMost = 50, kLongestName = 20;

struct Saved { std::string name; uint64_t model = 0; std::vector<uint32_t> parts; };
std::vector<Saved> g_saved;
bool g_read = false;
int g_shown = -1;         // the one its page shows
menu::Naming g_naming;

std::filesystem::path file() { return std::filesystem::path(hook::home() + L"garage.txt"); }
bool valid(int i) { return i >= 0 && size_t(i) < g_saved.size(); }
uint64_t modelOf(const Vehicle& v) { return vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, v); }  // the whole key: the SDK's list cuts it to 32 bits

void read() {
    if (g_read) return;
    g_read = true;
    std::ifstream in(file(), std::ios::binary);
    for (std::string line; std::getline(in, line) && g_saved.size() < kMost;) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const std::vector<std::string> cells = race::logic::cut(line, '|');
        if (cells.size() < 3) continue;
        Saved s;
        s.name = race::logic::cleanName(cells[0]);
        s.model = std::strtoull(cells[1].c_str(), nullptr, 16);
        for (const std::string& part : race::logic::cut(cells[2], ','))
            if (const uint32_t id = uint32_t(std::strtoul(part.c_str(), nullptr, 16))) s.parts.push_back(id);
        if (!s.name.empty() && s.model && !s.parts.empty()) g_saved.push_back(s);
    }
    note(format("garage: %d vehicles", int(g_saved.size())));
}

// Into a file beside it first, so that a crash while writing doesn't cost you the garage.
bool write() {
    std::filesystem::path fresh = file();
    fresh += L".new";
    std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
    out << "# Octane's garage, in the order the vehicles were saved: name|model|parts\n";
    for (const Saved& s : g_saved) {
        out << s.name << format("|%016llX|", static_cast<unsigned long long>(s.model));
        for (size_t i = 0; i < s.parts.size(); ++i) out << format(i ? ",%08X" : "%08X", s.parts[i]);
        out << "\n";
    }
    out.close();
    std::error_code wrong;
    if (out) std::filesystem::rename(fresh, file(), wrong);
    if (out && !wrong) return true;
    say("Couldn't save garage.txt");
    return false;
}

// `but`: the one that is getting the name.
std::string uniqueName(const std::string& base, int but = -1) {
    const auto taken = [but](const std::string& n) {
        for (int i = 0; i < int(g_saved.size()); ++i) if (i != but && g_saved[size_t(i)].name == n) return true;
        return false;
    };
    std::string name = base;
    for (int i = 2; taken(name); ++i) name = format("%s %d", base.c_str(), i);
    return name;
}

// The vehicle you're in as it is now, without a name; no parts when there is nothing to save.
Saved current() {
    Saved s;
    const Vehicle v = game::myVehicle();
    if (!v.valid()) {
        say("Get in a vehicle first");
        return s;
    }
    s.model = modelOf(v);
    s.parts = hook::parts(v);
    if (s.parts.empty() || !s.model) {
        s.parts.clear();
        say("This vehicle can't be saved");
    }
    return s;
}

void save() {
    if (g_saved.size() >= kMost) return say(format("There are %d vehicles already: delete one first", int(kMost)));
    Saved s = current();
    if (s.parts.empty()) return;
    const std::string model = spawner::nameOf(s.model);
    s.name = uniqueName(model.empty() ? "Vehicle" : model);
    g_saved.push_back(s);
    if (write()) say("Saved as " + s.name);
    note(format("garage: saved %016llX with %d parts", static_cast<unsigned long long>(s.model), int(s.parts.size())));
    menu::refresh();
}

void spawn() {
    if (!valid(g_shown)) return;
    const Saved& s = g_saved[size_t(g_shown)];
    later::run([s] {
        spawner::bring(s.model, s.name, [&s](const Vehicle& v) {
            const int off = shop::wear(v, s.parts);
            return off < 0 ? std::string(", but its parts couldn't be put on") : off ? format(", but %d part%s", off, off == 1 ? " differs" : "s differ") : std::string();
        });
    });
}

// A second press within three seconds. Each question is its own.
bool sure(int question, const char* ask) {
    static int s_asked = 0;
    static double s_until = 0;
    const double now = seconds();
    if (s_asked == question && now <= s_until) {
        s_asked = 0;
        return true;
    }
    s_asked = question;
    s_until = now + 3;
    say(ask);
    return false;
}

void update() {
    if (!valid(g_shown)) return;
    const Saved now = current();
    if (now.parts.empty()) return;
    Saved& s = g_saved[size_t(g_shown)];
    if (now.model != s.model) return say("That's another model: save it as a new one");
    if (!sure(1, "Press again to replace what was saved")) return;
    s.parts = now.parts;
    if (write()) say("Updated " + s.name);
}

void remove() {
    if (!valid(g_shown) || !sure(2, "Press again to delete it")) return;
    const std::string name = g_saved[size_t(g_shown)].name;
    g_saved.erase(g_saved.begin() + g_shown);
    g_shown = -1;
    if (write()) say("Deleted " + name);
    menu::back();
}

void fillRename(menu::Page& p) {
    g_naming.fill(p, kLongestName, [](const std::string& name) {
        if (!valid(g_shown)) return;
        g_saved[size_t(g_shown)].name = uniqueName(name, g_shown);
        write();
        menu::back();
    });
}

void fillVehicle(menu::Page& p) {
    static menu::Page s_rename;
    if (!valid(g_shown)) return;
    const Saved& s = g_saved[size_t(g_shown)];
    p.title = s.name;
    p.button("Spawn It", "Brings it with everything that was on it. The options of Spawn Vehicle, such as Get In, count here too.", spawn);
    s_rename.title = "Rename";
    s_rename.fill = fillRename;
    p.open("Rename", &s_rename, "Give it another name.").pick = [] { g_naming.start(); };
    p.button("Update", "Press twice. Saves the vehicle you're in over this one, with what is on it now. It has to be the same model.", update);
    p.button("Delete", "Press twice. It's gone from the garage; one that is out on the street stays.", remove);
    const std::string model = spawner::nameOf(s.model);
    p.text("Model", [model] { return model.empty() ? std::string("Unknown") : model; });
}

}  // namespace

menu::Page* page() {
    static menu::Page s_page, s_vehicle;
    s_vehicle.title = "Saved Vehicle";
    s_vehicle.fill = fillVehicle;
    s_page.title = "My Garage";
    s_page.news = {"garage"};
    s_page.fill = [](menu::Page& p) {
        read();
        p.button("Save This Vehicle", "Keeps the vehicle you're in with its paint, wheels, upgrades and every other part.", save).fresh = "garage";
        if (!g_saved.empty()) p.heading(format("Saved (%d)", int(g_saved.size())));
        for (size_t i = 0; i < g_saved.size(); ++i)
            p.open(g_saved[i].name, &s_vehicle, "Spawn it, rename it, update it, or delete it.").pick = [i] { g_shown = int(i); };
    };
    return &s_page;
}

}  // namespace garage
