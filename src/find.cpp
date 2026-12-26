// Octane - the fields you write in, by typing or by picking letters with a pad: the search of a long list, and a new name.
#include "menu.h"
#include "race_logic.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace menu {
namespace {

// Small letters and digits only: "8F", "8-f" and "8 f" are the same to the search.
std::string plain(const std::string& text) {
    std::string out;
    for (const char c : text) if (std::isalnum(static_cast<unsigned char>(c))) out += char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// How well a name answers: 0 starts with it, 1 a word of it does, 2 has it somewhere, 3 only the other name does, 4 not at all.
int rank(const Found& entry, const std::string& wanted) {
    const std::string name = entry.name;
    if (plain(name).compare(0, wanted.size(), wanted) == 0) return 0;
    for (size_t i = name.find(' '); i != std::string::npos; i = name.find(' ', i + 1))
        if (plain(name.substr(i)).compare(0, wanted.size(), wanted) == 0) return 1;
    if (plain(name).find(wanted) != std::string::npos) return 2;
    return entry.also && plain(entry.also).find(wanted) != std::string::npos ? 3 : 4;
}

char big(char c) { return char(std::toupper(static_cast<unsigned char>(c))); }

}  // namespace

void Finder::clear() {
    text.clear();
    letter = 0;
}

std::vector<int> Finder::fill(Page& p, const std::vector<Found>& all, const char* what) {
    const std::string wanted = plain(text);
    std::vector<std::pair<int, int>> hits;  // rank, place in `all`
    std::string next;                       // the letters that still lead somewhere
    for (int i = 0; i < int(all.size()); ++i) {
        const int r = rank(all[size_t(i)], wanted);
        if (r == 4) continue;
        hits.push_back({r, i});
        const std::string name = plain(all[size_t(i)].name);
        for (size_t at = name.find(wanted); at != std::string::npos && at + wanted.size() < name.size(); at = name.find(wanted, at + 1)) {
            next += name[at + wanted.size()];
            if (wanted.empty()) break;  // nothing yet: first letters
        }
    }
    std::stable_sort(hits.begin(), hits.end(), [&all](const auto& a, const auto& b) {
        const Found &x = all[size_t(a.second)], &y = all[size_t(b.second)];
        if (a.first != b.first) return a.first < b.first;
        return x.later != y.later ? x.later < y.later : std::strcmp(x.name, y.name) < 0;
    });
    std::sort(next.begin(), next.end());
    next.erase(std::unique(next.begin(), next.end()), next.end());

    const bool onPad = input() != Input::Keyboard;
    p.typing = &text;
    Row& field = p.text(!text.empty() ? text : onPad ? "Pick letters" : "Type a name");
    field.quiet = false;
    field.field = true;
    const int count = int(hits.size());
    field.value = [count] { return format("%d found", count); };
    if (!onPad) {
        field.help = "Type part of a name. Enter picks the one you are on, the arrows move through the list.";
    } else {
        field.help = std::string("Left and right choose a letter, ") + (input() == Input::Xbox ? "A adds it, X" : "cross adds it, square") +
                     " takes the last one off. Only letters that still lead somewhere are offered.";
        if (!next.empty()) {
            const int n = int(next.size());
            letter = std::clamp(letter, 0, n - 1);
            field.turn = [this, n](int by) { letter = (letter + by + n) % n; };
            field.value = [this, next] { return std::string(1, big(next[size_t(letter)])); };
            field.pick = [this, next] {
                text += big(next[size_t(letter)]);
                letter = 0;
                refresh();
            };
        }
    }
    std::vector<int> out;
    for (const auto& hit : hits) out.push_back(hit.second);
    if (out.empty()) p.text(std::string("No ") + what + " has that name");
    return out;
}

void Naming::start(const std::string& now) {
    text = now;
    letter = 0;
}

void Naming::fill(Page& p, size_t most, std::function<void(const std::string&)> keep, const std::string& what) {
    static const char* const kLetters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ";
    const bool onPad = input() != Input::Keyboard;
    p.typing = &text;
    if (text.size() > most) text.resize(most);
    Row& field = p.text(!text.empty() ? text : onPad ? std::string("Pick letters") : "Type a " + what);
    field.quiet = false;
    field.field = true;
    field.help = onPad ? std::string("Left and right choose a letter, and picking it adds it.") : "Type the new " + what + ", then press Enter.";
    if (onPad) {
        field.turn = [this](int by) { letter = (letter + by + 37) % 37; };
        field.value = [this] { return kLetters[letter] == ' ' ? std::string("space") : std::string(1, kLetters[letter]); };
        field.pick = [this, most] {
            if (text.size() < most) text += kLetters[letter];
            refresh();
        };
    }
    p.button("Save", "Keeps the new " + what + ".", [this, keep, what] {
        std::string name = race::logic::cleanName(text);
        if (name.empty()) return say("Type a " + what + " first");
        // Keys come as capitals: "BEACH HOUSE" becomes "Beach House".
        for (size_t i = 1; i < name.size(); ++i) if (name[i] >= 'A' && name[i] <= 'Z' && name[i - 1] != ' ') name[i] = char(name[i] - 'A' + 'a');
        keep(name);
    });
}

}  // namespace menu
