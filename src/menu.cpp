#include "menu.h"
#include "guard.h"
#include "pad.h"

#include <algorithm>
#include <cmath>
#include <deque>

namespace menu {
namespace {

enum class Nav { Up, Down, Left, Right, Pick, Back, Toggle, Type, Erase };
struct Press { Nav nav; char letter; };

// ---- state ------------------------------------------------------------------------------------------------------------
Page* g_first = nullptr;
std::vector<Page*> g_path;   // the pages you went through; the last one is shown
std::deque<Press> g_queue;     // filled by the key handler, used up by frame(): natives only run there
bool g_open = false, g_refill = false;
bool g_shoulder = false;     // the pad's RB is held
bool g_onPad = false;        // the last press came from a pad: the footer shows its buttons
int g_heldKey = 0;           // the arrow being held, for repeats
Nav g_heldNav = Nav::Up;
double g_heldNext = 0;
double g_quietUntil = 0;     // just closed: the press that did it is still down
std::string g_askWhat;
std::function<void(int)> g_askDone;
bool g_askPad = false;       // the ask is for a button on the pad, pressed with R1 / RB held

int g_menuKey = VK_F12;
float g_x = 0.03f, g_y = 0.06f;
bool g_blockKeys = true;
std::string g_seen;          // the new features you have been on, each with a comma behind it
std::string g_freshHere;     // the one the cursor is on

// ---- looks: the colours of Octane's own logo ------------------------------------------------------------------------------
constexpr uint32_t kPurple = 0x7B2CFF, kBlue = 0x1F7BFF, kCyan = 0x19F0FF;
constexpr uint32_t kBack = 0x0B0B10E6, kHead = 0x0B0B10FA, kWhite = 0xF2F6FFFF, kDim = 0x9AA3B8FF, kStripe = 0xFFFFFF0A;
constexpr float kWidth = 0.235f, kHeadH = 0.106f, kTitleH = 0.034f, kRowH = 0.036f, kText = 0.021f, kPad = 0.009f, kFootH = 0.034f;
constexpr int kRowsShown = 12;

uint32_t mix(uint32_t a, uint32_t b, float t) {
    uint32_t out = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        const float x = float((a >> shift) & 255), y = float((b >> shift) & 255);
        out |= uint32_t(std::lround(x + (y - x) * t)) << shift;
    }
    return out;
}

// The logo's purple, blue and cyan from left to right.
void gradient(float x, float y, float w, float h, uint32_t alpha) {
    constexpr int kSteps = 24;
    for (int i = 0; i < kSteps; ++i) {
        const float t = float(i) / float(kSteps - 1);
        const uint32_t rgb = t < 0.5f ? mix(kPurple, kBlue, t * 2) : mix(kBlue, kCyan, t * 2 - 1);
        drawRect(x + w * float(i) / kSteps, y, w / kSteps, h, rgb << 8 | alpha);
    }
}

// ---- the dots on new features -----------------------------------------------------------------------------------------------
bool isFresh(const std::string& name) { return !name.empty() && ("," + g_seen).find("," + name + ",") == std::string::npos; }

// The dot goes when the cursor leaves the row or the menu closes: while you are on it, it still says which one is new.
void standOn(const std::string& name) {
    if (name == g_freshHere) return;
    if (isFresh(g_freshHere)) g_seen += g_freshHere + ",";
    g_freshHere = name;
}

void dot(float right, float y) { drawRect(right - 0.0035f, y + 0.0150f, 0.0035f, 0.0062f, kCyan << 8 | 0xFF); }

// ---- moving around --------------------------------------------------------------------------------------------------------
void show(Page& p) {
    p.rows.clear();
    if (p.fill) p.fill(p);
    const int n = int(p.rows.size());
    p.cursor = n ? std::clamp(p.cursor, 0, n - 1) : 0;
    for (int tries = 0; tries < n && p.rows[size_t(p.cursor)].quiet; ++tries) p.cursor = (p.cursor + 1) % n;
}

void move(Page& p, int by) {
    const int n = int(p.rows.size());
    for (int tries = 0; tries < n; ++tries) {
        p.cursor = (p.cursor + by + n) % n;
        if (!p.rows[size_t(p.cursor)].quiet) return;
    }
}

void setOpen(bool open) {
    static bool s_noted = false;
    if (open && !s_noted) note("menu opened");  // once: enough to know the keys arrive
    s_noted = s_noted || open;
    g_open = open;
    g_heldKey = 0;
    if (!open) {
        g_quietUntil = seconds() + 0.25;
        return standOn("");
    }
    if (g_path.empty()) g_path.push_back(g_first);
    show(*g_path.back());
}

// After a letter more or less: the cursor goes to the best match, so Enter picks it.
void typed(Page& p) {
    show(p);
    p.top = 0;
    p.cursor = !g_onPad && p.rows.size() > 1 && !p.rows[1].quiet && !p.typing->empty() ? 1 : 0;
}

void act(Nav nav, char letter) {
    if (nav == Nav::Toggle) return setOpen(!g_open);
    if (!g_open) return;
    Page& p = *g_path.back();
    if (nav == Nav::Type || nav == Nav::Erase) {
        if (!p.typing) return;
        if (nav == Nav::Type && p.typing->size() < 20 && (letter != ' ' || !p.typing->empty())) p.typing->push_back(letter);
        if (nav == Nav::Erase && !p.typing->empty()) p.typing->pop_back();
        return typed(p);
    }
    if (nav == Nav::Back) {
        if (g_path.size() == 1) return setOpen(false);
        g_path.pop_back();
        return show(*g_path.back());
    }
    if (nav == Nav::Up || nav == Nav::Down) return move(p, nav == Nav::Up ? -1 : 1);
    if (p.rows.empty() || p.rows[size_t(p.cursor)].quiet) return;
    const Row row = p.rows[size_t(p.cursor)];  // a copy: running it may fill the page again
    if (nav == Nav::Pick) {
        if (row.pick) row.pick();
        if (row.target) {
            row.target->cursor = row.target->top = 0;
            g_path.push_back(row.target);
            show(*row.target);
        }
    } else if (row.turn) {
        row.turn(nav == Nav::Left ? -1 : 1);
    }
}

bool navOf(DWORD code, Nav* nav) {
    switch (code) {
        case VK_UP: case VK_NUMPAD8: case VK_GAMEPAD_DPAD_UP: *nav = Nav::Up; return true;
        case VK_DOWN: case VK_NUMPAD2: case VK_GAMEPAD_DPAD_DOWN: *nav = Nav::Down; return true;
        case VK_LEFT: case VK_NUMPAD4: case VK_GAMEPAD_DPAD_LEFT: *nav = Nav::Left; return true;
        case VK_RIGHT: case VK_NUMPAD6: case VK_GAMEPAD_DPAD_RIGHT: *nav = Nav::Right; return true;
        case VK_RETURN: case VK_NUMPAD5: case VK_GAMEPAD_A: *nav = Nav::Pick; return true;
        case VK_BACK: case VK_NUMPAD0: case VK_GAMEPAD_B: *nav = Nav::Back; return true;
        default: return false;
    }
}


void keepKeysFromGame() {
    blockGameInput(VH_BLOCK_PAD_NAV);
    if (g_path.back()->typing) blockGameInput(VH_BLOCK_KEYBOARD);
    // Walking and looking around stay possible, and so does driving: in a vehicle R2 and L2 are the gas and the brake.
    guard::hold(guard::kButtons | (game::myVehicle().valid() ? 0u : uint32_t(guard::kTriggers)));
    bool single = true;
    for (int k : {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN, VK_BACK, VK_NUMPAD0, VK_NUMPAD2, VK_NUMPAD4, VK_NUMPAD5,
                  VK_NUMPAD6, VK_NUMPAD8})
        single = hook::blockKey(k) && single;
    // An older ViceHook can only keep the whole keyboard away.
    if (!single && g_blockKeys) blockGameInput(VH_BLOCK_KEYBOARD);
}

// ---- drawing ---------------------------------------------------------------------------------------------------------------
constexpr float kHelpText = 0.0175f;

void drawHelp(const std::string& help, float y) {
    if (help.empty()) return;
    const std::vector<std::string> lines = helpLines(help);
    const float h = 0.012f + 0.023f * float(lines.size());
    drawRect(g_x, y, kWidth, h, kBack);
    gradient(g_x, y, kWidth, 0.002f, 0xFF);
    for (size_t i = 0; i < lines.size(); ++i)
        drawText(lines[i].c_str(), g_x + kPad, y + 0.006f + 0.023f * float(i), kHelpText, kDim, 0);
}

// The bar under the rows: which buttons do what, for the pad or keyboard you used last. What the row can't do is dimmed.
void drawFooter(const Page& p, float y) {
    struct Icon { const char *file, *name; };
    static const Icon kIcons[3][4] = {
        {{"key_updown", "Up/Down"}, {"key_sides", "Left/Right"}, {"key_enter", "Enter"}, {"key_back", "Backspace"}},
        {{"pad_updown", "D-pad"}, {"pad_sides", "D-pad"}, {"a", "A"}, {"b", "B"}},
        {{"pad_updown", "D-pad"}, {"pad_sides", "D-pad"}, {"cross", "Cross"}, {"circle", "Circle"}},
    };
    static int s_textures[3][4];
    static bool s_loaded = false;
    if (!s_loaded)
        for (int i = 0; i < 12; ++i) s_textures[i / 4][i % 4] = hook::picture(format("icons\\%s.png", kIcons[i / 4][i % 4].file));
    s_loaded = true;
    drawRect(g_x, y, kWidth, kFootH, kHead);
    gradient(g_x, y, kWidth, 0.002f, 0xFF);
    if (g_askDone) return drawText(g_askPad ? "Waiting for a button" : "Waiting for a key", g_x + kWidth / 2, y + 0.009f, 0.0175f, kDim, 1);
    const Row* row = p.rows.empty() || p.rows[size_t(p.cursor)].quiet ? nullptr : &p.rows[size_t(p.cursor)];
    const struct { const char* label; bool works; } hints[4] = {
        {"Move", p.rows.size() > 1},
        {row && row->star ? "Favorite" : "Change", row && row->turn},
        {"Select", row && (row->pick || row->target)},
        {!g_onPad && p.typing && !p.typing->empty() ? "Erase" : g_path.size() > 1 ? "Back" : "Close", true},
    };
    const int set = int(input());
    constexpr float kIcon = 0.0125f, kAt[4] = {0, 0.0575f, 0.1215f, 0.1810f};  // even gaps between the four
    for (int i = 0; i < 4; ++i) {
        const float x = g_x + kPad + kAt[i];
        const bool works = hints[i].works;
        if (s_textures[set][i] >= 0) drawImage(s_textures[set][i], x, y + 0.0070f, kIcon, 0, works ? 1.f : 0.3f);
        else {  // the pictures are missing: the buttons by name
            drawText(kIcons[set][i].name, x, y + 0.0105f, 0.013f, works ? kCyan << 8 | 0xFF : 0x9AA3B850, 0);
            continue;
        }
        drawText(hints[i].label, x + kIcon + 0.0035f, y + 0.0085f, 0.0175f, works ? kWhite : 0x9AA3B850, 0);
    }
}

// Where you are, from Home on: "HOME > PLAYER". A long way loses its beginning.
std::string way(float room) {
    std::string out;
    for (const Page* p : g_path) out += (out.empty() ? "" : "  >  ") + p->title;
    for (char& c : out) if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    while (hud::width(out, 0.0165f) > room) {
        const size_t next = out.find('>', out[0] == '>' ? 1 : 0);
        if (next == std::string::npos) break;
        out.erase(0, next);
    }
    return out;
}

void draw() {
    static const int s_banner = hook::picture("banner.png"), s_star = hook::picture("icons\\star.png");
    Page& p = *g_path.back();
    const int n = int(p.rows.size());
    p.top = std::clamp(p.top, std::max(0, p.cursor - kRowsShown + 1), std::max(0, p.cursor));
    p.top = std::min(p.top, std::max(0, n - kRowsShown));
    if (p.top > 0 && p.top == p.cursor && p.rows[size_t(p.top - 1)].heading) --p.top;  // a group keeps its name in sight
    float y = g_y;
    drawRect(g_x, y, kWidth, kHeadH, kHead);
    if (s_banner >= 0) drawImage(s_banner, g_x + 0.0325f, y + 0.008f, kWidth - 0.065f, 0, 1.f);
    else drawText("OCTANE", g_x + kWidth / 2, y + 0.018f, 0.045f, kWhite, 1);
    y += kHeadH;
    gradient(g_x, y, kWidth, 0.003f, 0xFF);
    drawRect(g_x, y + 0.003f, kWidth, kTitleH - 0.003f, kHead);
    const std::string count = n > kRowsShown ? format("%d / %d", p.cursor + 1, n) : "";
    const float room = kWidth - 2 * kPad - (count.empty() ? 0 : hud::width(count, 0.0165f) + 0.01f);
    drawText(way(room).c_str(), g_x + kPad, y + 0.0095f, 0.0165f, kCyan << 8 | 0xFF, 0);
    if (!count.empty()) drawText(count.c_str(), g_x + kWidth - kPad, y + 0.0095f, 0.0165f, kDim, 2);
    y += kTitleH;
    standOn(n ? p.rows[size_t(p.cursor)].fresh : "");
    const int shown = std::min(n, kRowsShown);
    drawRect(g_x, y, kWidth, kRowH * float(std::max(1, shown)), kBack);
    if (!n) drawText("Nothing here", g_x + kPad, y + 0.007f, kText, kDim, 0);
    for (int i = p.top; i < p.top + shown; ++i) {
        const Row& row = p.rows[size_t(i)];
        const bool here = i == p.cursor && !row.quiet;
        if (here) {
            gradient(g_x, y, kWidth, kRowH, 0x70);
            drawRect(g_x, y, 0.0025f, kRowH, kCyan << 8 | 0xFF);
        } else if (i % 2) {
            drawRect(g_x, y, kWidth, kRowH, kStripe);
        }
        if (row.box) {  // a field with a magnifier, and a line under it: not one of the page's rows
            static const int s_glass = hook::picture("icons\\search.png");
            drawRect(g_x, y, kWidth, kRowH, kHead);
            const float bx = g_x + kPad, bw = kWidth - 2 * kPad, by = y + 0.003f, bh = kRowH - 0.006f;
            drawRect(bx, by, bw, bh, here ? 0x19F0FFFF : 0x19F0FF50);  // the edge
            drawRect(bx + 0.001f, by + 0.0018f, bw - 0.002f, bh - 0.0036f, here ? 0x1A1F2EFF : 0x13141CFF);
            if (here) gradient(bx + 0.001f, by + 0.0018f, bw - 0.002f, bh - 0.0036f, 0x38);
            constexpr float kGlass = 0.0115f;
            if (s_glass >= 0) drawImage(s_glass, bx + 0.006f, y + 0.0102f, kGlass, 0, here ? 1.f : 0.75f);
            drawText(row.label.c_str(), bx + 0.006f + kGlass + 0.005f, y + 0.0068f, 0.0175f, here ? kWhite : kDim, 0);
            if (isFresh(row.fresh)) dot(bx + bw - 0.004f, y);
            y += kRowH;
            gradient(g_x, y - 0.0015f, kWidth, 0.0015f, 0xC0);
            continue;
        }
        if (row.heading) {
            drawText(row.label.c_str(), g_x + kPad, y + 0.0125f, 0.0155f, kCyan << 8 | 0xC0, 0);
            drawRect(g_x + kPad, y + kRowH - 0.002f, kWidth - 2 * kPad, 0.001f, 0x19F0FF40);
            y += kRowH;
            continue;
        }
        const std::string caret = row.field && std::fmod(seconds(), 1.0) < 0.5 ? "|" : "";
        drawText((row.label + caret).c_str(), g_x + kPad, y + 0.0065f, kText, row.field ? kCyan << 8 | 0xFF : row.quiet ? kDim : kWhite, 0);
        float right = g_x + kWidth - kPad;
        if (row.star && (here || row.star())) {  // dimmed on the row you are on: what Left and Right would change
            constexpr float kStar = 0.0115f;
            right -= kStar;
            if (s_star >= 0) drawImage(s_star, right, y + 0.0078f, kStar, 0, row.star() ? 1.f : 0.25f);
            else if (row.star()) drawText("*", right, y + 0.0065f, kText, kCyan << 8 | 0xFF, 0);
            right -= 0.005f;
        }
        if (row.toggle) {
            const float w = 0.021f, h = 0.018f, bx = right - w, by = y + (kRowH - h) / 2;
            if (*row.toggle) gradient(bx, by, w, h, 0xFF);
            else drawRect(bx, by, w, h, 0xFFFFFF30);
            drawText(*row.toggle ? "ON" : "OFF", bx - 0.005f, y + 0.0085f, 0.017f, *row.toggle ? kCyan << 8 | 0xFF : 0x9AA3B890, 2);
            drawRect(*row.toggle ? bx + w - 0.0095f : bx + 0.0015f, by + 0.0025f, 0.008f, h - 0.005f, kWhite);
            if (isFresh(row.fresh)) dot(bx - 0.030f, y);
            y += kRowH;
            continue;
        }
        if (row.target && !(here && row.turn)) {
            drawText(">", right, y + 0.0065f, kText, kDim, 2);
            right -= 0.0115f;
            if (std::any_of(row.target->news.begin(), row.target->news.end(), isFresh)) dot(right, y);
        }
        if (const int color = row.swatch ? row.swatch() : -1; color >= 0) {
            constexpr float w = 0.0130f, h = 0.0200f;
            right -= w;
            drawRect(right, y + (kRowH - h) / 2, w, h, 0xFFFFFF60);  // an edge, or black wouldn't show
            drawRect(right + 0.0007f, y + (kRowH - h) / 2 + 0.0012f, w - 0.0014f, h - 0.0024f, uint32_t(color) << 8 | 0xFF);
            right -= 0.005f;
        }
        if (row.value) {
            const std::string v = row.value();
            const std::string shownValue = here && row.turn && !row.star ? "< " + v + " >" : v;
            drawText(shownValue.c_str(), right, y + 0.0065f, kText, here ? kWhite : kDim, 2);
            if (isFresh(row.fresh)) dot(right - hud::width(shownValue.c_str(), kText) - 0.006f, y);
        } else if (isFresh(row.fresh)) {
            dot(right, y);
        }
        y += kRowH;
    }
    if (!shown) y += kRowH;
    drawFooter(p, y);
    y += kFootH;
    if (g_askDone && g_askPad) drawHelp(input() == Input::Keyboard ?
        "Hold RB or R1 on your controller and press a button for " + g_askWhat + ". Escape leaves it as it is, Delete removes it." :
        "Hold " + padName(VK_GAMEPAD_RIGHT_SHOULDER) + " and press a button for " + g_askWhat + ". " + padName(VK_GAMEPAD_B) +
        " leaves it as it is, " + padName(VK_GAMEPAD_X) + " removes it.", y + 0.004f);
    else if (g_askDone) drawHelp("Press the new key for " + g_askWhat + ". Escape leaves it as it is.", y + 0.004f);
    else if (n) drawHelp(p.rows[size_t(p.cursor)].help, y + 0.004f);
}

}  // namespace

// ---- rows --------------------------------------------------------------------------------------------------------------------
Row& Page::add(const std::string& label, const std::string& help) {
    rows.emplace_back();
    rows.back().label = label;
    rows.back().help = help;
    return rows.back();
}
Row& Page::button(const std::string& label, const std::string& help, std::function<void()> run) {
    Row& r = add(label, help);
    r.pick = std::move(run);
    return r;
}
Row& Page::toggle(const std::string& label, bool* on, const std::string& help) {
    Row& r = add(label, help);
    r.toggle = on;
    r.pick = [on] { *on = !*on; };
    r.turn = [on](int by) { *on = by > 0; };
    return r;
}
Row& Page::choice(const std::string& label, int* index, std::vector<std::string> names, const std::string& help) {
    Row& r = add(label, help);
    const int n = int(names.size());
    r.turn = [index, n](int by) { if (n) *index = (*index + by + n) % n; };
    r.value = [index, names] { return *index >= 0 && size_t(*index) < names.size() ? names[size_t(*index)] : std::string(); };
    return r;
}
Row& Page::number(const std::string& label, float* value, float low, float high, float step, const char* pattern,
                  const std::string& help) {
    Row& r = add(label, help);
    r.turn = [=](int by) {
        const float steps = std::round((*value - low) / step) + float(by);  // whole steps: no 0.30000001
        *value = std::clamp(low + steps * step, low, high);
    };
    r.value = [=] { return format(pattern, double(*value)); };
    return r;
}
Row& Page::open(const std::string& label, Page* page, const std::string& help) {
    Row& r = add(label, help);
    r.target = page;
    return r;
}
Row& Page::text(const std::string& label, std::function<std::string()> value) {
    Row& r = add(label, "");
    r.value = std::move(value);
    r.quiet = true;
    return r;
}

void Page::heading(const std::string& label) {
    Row& r = add(label, "");
    for (char& c : r.label) if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    r.heading = r.quiet = true;
}

// ---- the rest of the program ----------------------------------------------------------------------------------------------------
void start(Page* first) {
    g_first = first;
    config::bind("menu.key", &g_menuKey, 1, 254);
    config::bind("menu.x", &g_x, 0.f, 1.f - kWidth);
    config::bind("menu.y", &g_y, 0.f, 0.36f);
    config::bind("menu.block_keyboard", &g_blockKeys);
    config::bind("menu.seen", &g_seen);
}

bool isOpen() { return g_open; }
bool isPad(DWORD code) { return code >= VK_GAMEPAD_A && code <= VK_GAMEPAD_RIGHT_THUMBSTICK_LEFT; }
void close() { if (g_open) setOpen(false); }
void back() {
    if (g_path.size() < 2) return;
    g_path.pop_back();
    g_refill = true;
}
void backTo(const Page* page) {
    const auto at = std::find(g_path.begin(), g_path.end(), page);
    if (at == g_path.end()) return;
    g_path.erase(at + 1, g_path.end());
    g_refill = true;
}
bool types(DWORD code) {
    return g_open && !g_askDone && g_path.back()->typing && ((code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9') || code == VK_SPACE);
}
Input input() { return !g_onPad ? Input::Keyboard : pad::playStation() ? Input::PlayStation : Input::Xbox; }
void refresh() { g_refill = true; }

Page* first() { return g_first; }

// Lines break where the next word would pass the box's edge.
std::vector<std::string> helpLines(const std::string& help) {
    std::vector<std::string> lines(1);
    size_t at = 0;
    while (at < help.size()) {
        size_t end = help.find(' ', at);
        if (end == std::string::npos) end = help.size();
        const std::string word = help.substr(at, end - at);
        if (!lines.back().empty() && hud::width(lines.back() + " " + word, kHelpText) > kWidth - 2 * kPad) lines.emplace_back();
        if (!lines.back().empty()) lines.back() += ' ';
        lines.back() += word;
        at = end + 1;
    }
    return lines;
}
bool askingKey() { return bool(g_askDone); }

void askKey(const std::string& what, std::function<void(int)> done) {
    g_askWhat = what;
    g_askDone = std::move(done);
    g_askPad = false;
}

void askCombo(const std::string& what, std::function<void(int)> done) {
    askKey(what, std::move(done));
    g_askPad = true;
}

bool shoulder() { return g_shoulder; }
int menuKey() { return g_menuKey; }

std::string padName(int code) {
    static const struct { int code; const char *xbox, *playStation; } kNames[] = {
        {VK_GAMEPAD_A, "A", "Cross"}, {VK_GAMEPAD_B, "B", "Circle"}, {VK_GAMEPAD_X, "X", "Square"}, {VK_GAMEPAD_Y, "Y", "Triangle"},
        {VK_GAMEPAD_DPAD_UP, "D-pad Up", "D-pad Up"}, {VK_GAMEPAD_DPAD_DOWN, "D-pad Down", "D-pad Down"},
        {VK_GAMEPAD_DPAD_LEFT, "D-pad Left", "D-pad Left"}, {VK_GAMEPAD_DPAD_RIGHT, "D-pad Right", "D-pad Right"},
        {VK_GAMEPAD_LEFT_SHOULDER, "LB", "L1"}, {VK_GAMEPAD_RIGHT_SHOULDER, "RB", "R1"},
        {VK_GAMEPAD_LEFT_TRIGGER, "LT", "L2"}, {VK_GAMEPAD_RIGHT_TRIGGER, "RT", "R2"},
        {VK_GAMEPAD_LEFT_THUMBSTICK_BUTTON, "LS", "L3"}, {VK_GAMEPAD_RIGHT_THUMBSTICK_BUTTON, "RS", "R3"},
        {VK_GAMEPAD_MENU, "Menu", "Options"}, {VK_GAMEPAD_VIEW, "View", "Create"},
    };
    for (const auto& n : kNames) if (n.code == code) return pad::playStation() ? n.playStation : n.xbox;
    return format("Button %d", code);
}

void key(DWORD code, bool down, bool repeat) {
    if (code == VK_GAMEPAD_RIGHT_SHOULDER) g_shoulder = down;
    if (!down) {
        if (int(code) == g_heldKey) g_heldKey = 0;
        return;
    }
    if (g_onPad != isPad(code)) g_refill = true;
    g_onPad = isPad(code);
    if (repeat) return;  // frame() makes its own repeats, the same for keyboard and pad
    if (g_askDone && g_askPad) {  // a button pressed with R1 held; alone, Circle keeps what there was and Square removes it
        if (code == VK_GAMEPAD_RIGHT_SHOULDER) return;
        int answer = code == VK_ESCAPE || (code == VK_GAMEPAD_B && !g_shoulder) ? 0 :
                     code == VK_DELETE || (code == VK_GAMEPAD_X && !g_shoulder) ? -1 : isPad(code) && g_shoulder ? int(code) : 1;
        if (answer == 1) return;
        const auto done = std::move(g_askDone);
        g_askDone = nullptr;
        done(answer);
        return;
    }
    if (g_askDone) {
        if (isPad(code)) return;
        const auto done = std::move(g_askDone);
        g_askDone = nullptr;
        done(code == VK_ESCAPE ? 0 : int(code));
        return;
    }
    if (types(code)) return g_queue.push_back({Nav::Type, char(code)});
    if (int(code) == g_menuKey || (code == VK_GAMEPAD_DPAD_LEFT && g_shoulder)) {
        g_queue.push_back({Nav::Toggle, 0});
        return;
    }
    Nav nav;
    if (!g_open) return;
    const std::string* typing = g_path.back()->typing;
    if (typing && (code == VK_GAMEPAD_X || (code == VK_BACK && !typing->empty()))) nav = Nav::Erase;
    else if (!navOf(code, &nav)) return;
    g_queue.push_back({nav, 0});
    if (nav != Nav::Pick && nav != Nav::Back) {
        g_heldKey = int(code);
        g_heldNav = nav;
        g_heldNext = seconds() + 0.35;
    }
}

void frame(double now) {
    if (g_heldKey && now >= g_heldNext) {
        g_queue.push_back({g_heldNav, 0});
        g_heldNext = now + 0.07;
    }
    while (!g_queue.empty()) {
        const Press press = g_queue.front();
        g_queue.pop_front();
        act(press.nav, press.letter);
    }
    if (!g_open) {
        if (now < g_quietUntil) keepKeysFromGame();
        return;
    }
    if (g_refill) show(*g_path.back());
    g_refill = false;
    keepKeysFromGame();
    hud::used();
    draw();
}

std::string keyName(int code) {
    if (!code) return "None";
    if (code >= VK_F1 && code <= VK_F24) return format("F%d", code - VK_F1 + 1);
    UINT scan = MapVirtualKeyW(UINT(code), MAPVK_VK_TO_VSC) << 16;
    switch (code) {  // these share their scan code with the number pad; bit 24 tells them apart
        case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
        case VK_UP: case VK_DOWN: case VK_LEFT: case VK_RIGHT: case VK_DIVIDE: scan |= 1u << 24; break;
        default: break;
    }
    wchar_t wide[64];
    char text[128];
    const int n = GetKeyNameTextW(LONG(scan), wide, 64);
    const int m = n > 0 ? WideCharToMultiByte(CP_UTF8, 0, wide, n, text, sizeof text, nullptr, nullptr) : 0;
    return m > 0 ? std::string(text, size_t(m)) : format("Key %d", code);
}

std::string openKeys() { return keyName(g_menuKey) + " or R1 / RB + D-pad Left"; }

void fillSettings(Page& page) {
    page.button("Menu Key", input() == Input::Keyboard ? "Opens and closes the menu." : input() == Input::Xbox ?
                "Opens and closes the menu. On your controller it is RB + D-pad Left." :
                "Opens and closes the menu. On your controller it is R1 + D-pad Left.", [] {
        askKey("the menu", [](int code) {
            Nav nav;
            if (!code) return;
            if (navOf(DWORD(code), &nav)) return say("The menu itself uses that key");
            g_menuKey = code;
        });
    }).value = [] { return keyName(g_menuKey); };
    page.number("Left to Right", &g_x, 0.f, 1.f - kWidth, 0.01f, "%.2f", "Moves the menu across the screen.");
    page.number("Top to Bottom", &g_y, 0.f, 0.36f, 0.01f, "%.2f", "Moves the menu up and down.");
    page.toggle("Keep Keys From Game", &g_blockKeys, "With an older ViceHook the game gets no keyboard at all while the menu is "
                "open. Off: you can drive with it open, but the arrows also reach the game.");
    page.button("Reset to Default", "Press twice. Every option back to how Octane starts, the menu's key and place too. Your garage, "
                "saved places, races, favorites and training levels stay.", [] {
        static double s_sureUntil = 0;
        const double now = seconds();
        if (now > s_sureUntil) {
            s_sureUntil = now + 3;
            return say("Press again to reset every option");
        }
        s_sureUntil = 0;
        // Not options: what you've seen, your favorites, and where Noclip left you.
        const int changed = config::reset({"menu.seen", "spawner.favorites", "plate.text", "noclip.floating"});
        note(format("settings: reset to default, %d changed", changed));
        say(changed ? "Every option is back to its default" : "Every option was already at its default");
        refresh();
    }).fresh = "reset";
}

}  // namespace menu
