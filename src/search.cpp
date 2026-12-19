// Octane - the search of the whole menu: every row of every page, found by a part of its name. The rows found work as they do on
// their own page: a switch switches, Left and Right change a value, Enter runs a button or opens the page behind it.
#include "features.h"

#include <algorithm>

namespace search {
namespace {

struct Entry {
    menu::Row row;       // a copy, made when the search opened: what it changes and shows is the feature's own
    std::string where;   // the pages on the way to it: "Player > Movement"
};

std::vector<Entry> g_rows;
bool g_looking = false;
menu::Finder g_find;
menu::Page g_page;

// Fills every page that can be reached from Home and keeps its rows. A row that does something before it opens a page (one race,
// one saved place, a kind of clothing) opens a page about what it picked: that page isn't looked into, the row itself is kept.
void gather() {
    g_rows.clear();
    struct Todo { menu::Page* page; std::string where; };
    std::vector<Todo> todo{{menu::first(), ""}};
    std::vector<const menu::Page*> seen{&g_page};
    g_looking = true;
    for (size_t at = 0; at < todo.size(); ++at) {  // in the menu's order: a page's rows before the pages below it
        menu::Page* p = todo[at].page;
        if (std::find(seen.begin(), seen.end(), p) != seen.end() || p->hidden || !p->fill) continue;
        seen.push_back(p);
        const std::string where = todo[at].where;
        p->rows.clear();
        p->typing = nullptr;
        p->fill(*p);
        if (p->typing) continue;  // a page you type on: what it lists depends on what was typed
        for (const menu::Row& row : p->rows) {
            if (row.quiet || row.heading || row.field) continue;
            g_rows.push_back({row, where});
            if (row.target && !row.pick) todo.push_back({row.target, where.empty() ? row.label : where + " > " + row.label});
        }
    }
    g_looking = false;
}

void fill(menu::Page& p) {
    std::vector<menu::Found> all;
    // A row without help is a thing in a list (a vehicle, a weapon, a part): options come before them.
    for (const Entry& e : g_rows) all.push_back({e.row.label.c_str(), e.where.c_str(), e.row.help.empty() ? 1 : 0});
    const std::vector<int> found = g_find.fill(p, all, "option");
    if (g_find.text.empty()) {
        p.rows.resize(1);  // only the field: a list of everything would be the whole menu again
        if (menu::input() == menu::Input::Keyboard) p.rows[0].value = nullptr;
        p.text(format("%d options on every page", int(g_rows.size())));
        p.text(menu::input() == menu::Input::Keyboard ? "Type part of a name" : "Pick the letters of a name");
        return;
    }
    for (const int i : found) {
        const Entry& e = g_rows[size_t(i)];
        menu::Row& r = p.rows.emplace_back(e.row);
        const std::string page = e.where.empty() ? "Home" : e.where.substr(e.where.rfind("> ") == std::string::npos ? 0 : e.where.rfind("> ") + 2);
        if (!r.value && !r.toggle) r.value = [page] { return page; };  // a button says which page it is on
        const std::string in = "In " + (e.where.empty() ? std::string("Home") : e.where) + ".";
        r.help = r.help.empty() ? in : menu::helpLines(in + " " + r.help).size() <= 4 ? in + " " + r.help : r.help;
        r.fresh.clear();
    }
}

}  // namespace

void row(menu::Page& home) {
    g_page.title = "Search";
    g_page.fill = fill;
    menu::Row& r = home.open("Search", &g_page, "Find any option on any page by a part of its name, and use it right there.");
    r.pick = [] {
        g_find.clear();
        gather();
    };
    r.fresh = "search";
    r.box = true;
}

}  // namespace search

bool menu::looking() { return search::g_looking; }
