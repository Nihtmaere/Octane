#include "common.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <vector>

namespace config {
namespace {

struct Binding {
    std::string name;
    bool* flag = nullptr;
    int* whole = nullptr;
    float* real = nullptr;
    std::string* text = nullptr;
    float low = 0, high = 0;
    bool firstFlag = false;     // the value when it was bound, before settings.ini: its default
    int firstWhole = 0;
    float firstReal = 0;
    std::string firstText;
};
std::vector<Binding> g_bindings;
std::vector<std::string> g_unknown;  // lines of another version: kept as they are
std::string g_saved;
bool g_loaded = false;

std::wstring path() { return hook::home() + L"settings.ini"; }

std::string write() {
    std::ostringstream out;
    out << "# Octane's settings. Edit only while the game is closed.\n";
    for (const Binding& b : g_bindings) {
        out << b.name << '=';
        if (b.flag) out << (*b.flag ? 1 : 0);
        if (b.whole) out << *b.whole;
        if (b.real) out << *b.real;
        if (b.text) out << *b.text;
        out << '\n';
    }
    for (const std::string& line : g_unknown) out << line << '\n';
    return out.str();
}

void read(const std::string& line) {
    const size_t eq = line.find('=');
    if (line.empty() || line[0] == '#' || eq == std::string::npos) return;
    const std::string name = line.substr(0, eq), value = line.substr(eq + 1);
    for (Binding& b : g_bindings) {
        if (b.name != name) continue;
        if (b.text) {
            *b.text = value;
            return;
        }
        char* end = nullptr;
        const double number = std::strtod(value.c_str(), &end);
        if (end == value.c_str() || !std::isfinite(number)) return;  // not a number: the default stays
        const double kept = std::min(double(b.high), std::max(double(b.low), number));
        if (b.flag) *b.flag = number != 0;
        if (b.whole) *b.whole = int(kept);
        if (b.real) *b.real = float(kept);
        return;
    }
    g_unknown.push_back(line);
}

// Written beside the old file and then swapped in, so a crash in between can't leave half a file.
bool save(const std::string& text) {
    CreateDirectoryW(hook::home().c_str(), nullptr);
    const std::wstring target = path(), fresh = target + L".new";
    {
        std::ofstream file(fresh.c_str(), std::ios::binary | std::ios::trunc);
        file << text;
        file.close();
        if (!file) return false;
    }
    return MoveFileExW(fresh.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

}  // namespace

void bind(const char* name, bool* value) {
    Binding b;
    b.name = name;
    b.flag = value;
    b.firstFlag = *value;
    g_bindings.push_back(b);
}
void bind(const char* name, int* value, int low, int high) {
    Binding b;
    b.name = name;
    b.whole = value;
    b.firstWhole = *value;
    b.low = float(low);
    b.high = float(high);
    g_bindings.push_back(b);
}
void bind(const char* name, float* value, float low, float high) {
    Binding b;
    b.name = name;
    b.real = value;
    b.firstReal = *value;
    b.low = low;
    b.high = high;
    g_bindings.push_back(b);
}
void bind(const char* name, std::string* value) {
    Binding b;
    b.name = name;
    b.text = value;
    b.firstText = *value;
    g_bindings.push_back(b);
}

int reset(const std::vector<std::string>& keep) {
    int changed = 0;
    for (Binding& b : g_bindings) {
        if (std::find(keep.begin(), keep.end(), b.name) != keep.end()) continue;
        if (b.flag && *b.flag != b.firstFlag) *b.flag = b.firstFlag, ++changed;
        if (b.whole && *b.whole != b.firstWhole) *b.whole = b.firstWhole, ++changed;
        if (b.real && *b.real != b.firstReal) *b.real = b.firstReal, ++changed;
        if (b.text && *b.text != b.firstText) *b.text = b.firstText, ++changed;
    }
    return changed;
}

void load() {
    std::ifstream file(path().c_str(), std::ios::binary);
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        read(line);
    }
    g_saved = file.is_open() ? write() : std::string();
    g_loaded = true;
}

void tick(double now) {
    static Timer timer{1.0};
    if (!g_loaded || !timer.due(now)) return;
    const std::string text = write();
    if (text == g_saved) return;
    g_saved = text;  // also when it fails: one line in the log, not one a second
    if (!save(text)) note("settings.ini could not be written");
}

}  // namespace config
