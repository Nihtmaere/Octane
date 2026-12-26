// Octane - the menu. A Page has a title and a function that fills in its rows; it runs each time the page is shown, so rows
// always match the game. Rows point at the feature's own variables, and the menu knows nothing about the features.
#pragma once
#include "common.h"

#include <functional>
#include <vector>

namespace menu {

struct Page;

struct Row {
    std::string label, help;
    std::function<void()> pick;              // Enter / A
    std::function<void(int)> turn;           // Left (-1) and Right (+1)
    std::function<std::string()> value;      // the text on the right
    std::function<int()> swatch;             // a color to show beside it, 0xRRGGBB; -1 for none
    Page* target = nullptr;                  // the page it opens
    bool* toggle = nullptr;
    std::function<bool()> star;              // a favorite? Left and Right change that
    bool field = false;                      // shows what is being typed
    bool heading = false;                    // the name of the group of rows below it
    bool quiet = false;                      // text only: the cursor skips it
    bool box = false;                        // drawn as a search box, set apart from the rows under it
    std::string fresh;                       // a new feature: a name of its own for the dot, which goes once you have been on the row
};

struct Page {
    std::string title;
    std::function<void(Page&)> fill;
    std::vector<Row> rows;
    int cursor = 0, top = 0;
    std::vector<std::string> news;           // the `fresh` of the rows in it and in the pages below it: a dot on the row that opens it
    std::string* typing = nullptr;           // letters typed while the page is shown go here, and the page is filled again
    bool hidden = false;                     // the search of the whole menu leaves it out: filling it starts work of its own

    Row& button(const std::string& label, const std::string& help, std::function<void()> run);
    Row& toggle(const std::string& label, bool* on, const std::string& help);
    Row& choice(const std::string& label, int* index, std::vector<std::string> names, const std::string& help);
    Row& number(const std::string& label, float* value, float low, float high, float step, const char* pattern,
                const std::string& help);
    Row& open(const std::string& label, Page* page, const std::string& help);
    Row& text(const std::string& label, std::function<std::string()> value = {});
    void heading(const std::string& label);

private:
    Row& add(const std::string& label, const std::string& help);
};

// The search of a long list. fill() adds the field, and says which of `all` answer to it, the best first: their rows come next.
struct Found { const char* name; const char* also; int later = 0; };  // `also`: another name it can be found by, or null. `later`: after
                                                                      // those as good with a smaller one
struct Finder {
    std::string text;
    int letter = 0;              // the one a pad would add next, of those that can come
    void clear();
    std::vector<int> fill(Page& p, const std::vector<Found>& all, const char* what);
};

// A page to type a name on, or to pick its letters with a pad.
struct Naming {
    std::string text;
    int letter = 0;
    void start(const std::string& now = "");
    // keep: Save was picked, with a name. `what` it is, when it isn't a name.
    void fill(Page& p, size_t most, std::function<void(const std::string&)> keep, const std::string& what = "name");
};

void start(Page* first);                     // before config::load: binds the menu's own settings
void key(DWORD code, bool down, bool repeat);
void frame(double now);                      // once a frame, on the script fiber
bool isOpen();
void close();
void back();                                 // to the page before this one
void backTo(const Page* page);               // out of every page opened from it, if it is one of those on the way here
bool types(DWORD code);                      // the key is being typed into the shown page
void refresh();                              // fill the shown page again before the next frame
std::vector<std::string> helpLines(const std::string& help);  // as the help under the menu breaks it
Page* first();                              // Home
void fillSettings(Page& page);               // the rows of the Settings page
std::string keyName(int code);
// What you play with, going by the last button: a page is filled again when it changes, so its texts can name the right ones.
enum class Input { Keyboard, Xbox, PlayStation };
Input input();
std::string openKeys();                      // how the menu opens, for the greeting
// Shows "press a key" and hands the next one over (0: cancelled with Escape).
void askKey(const std::string& what, std::function<void(int)> done);
bool askingKey();
// The same for a button on the pad, held with R1 / RB: hands over its key code, 0 when cancelled and -1 when removed.
void askCombo(const std::string& what, std::function<void(int)> done);
bool shoulder();                             // R1 / RB is held
int menuKey();                               // the key that opens the menu
bool isPad(DWORD code);                      // a key code of a pad button
std::string padName(int code);               // a pad button as the pad in use names it
// The search of the whole menu is filling pages only to read their rows: a fill starts no work of its own while this is true.
bool looking();

}  // namespace menu
