#include "guard.h"

#include <atomic>
#include <cstring>

namespace guard {
namespace {

constexpr int kGamepadKind = 0x00040000;
// Places in the interfaces' function tables, counted from the public description (v0); the first three are IUnknown's.
constexpr int kRelease = 2, kGetCurrentReading = 4, kGetInputKind = 3, kGetMouseState = 16, kGetGamepadState = 22;

using Create = HRESULT(__stdcall*)(void**);
using Release = ULONG(__stdcall*)(void*);
using CurrentReading = HRESULT(__stdcall*)(void*, int kind, void* device, void** reading);
using InputKind = int(__stdcall*)(void*);
using GetState = bool(__stdcall*)(void*, void* state);

std::atomic<uint32_t> g_what{0}, g_hidden{0}, g_hiddenTriggers{0}, g_reads{0}, g_shortcuts{0}, g_down{0};
std::atomic<ULONGLONG> g_asked{0};
std::atomic<int> g_inside{0};   // calls of the game's that are in our code right now
uint32_t g_next = 0;

void* g_input = nullptr;        // the game's IGameInput
void** g_table = nullptr;       // the function table of its readings
GetState g_gamepad = nullptr, g_mouse = nullptr;  // the functions that were there

template <typename Fn>
Fn at(void* object, int place) { return reinterpret_cast<Fn>((*static_cast<void***>(object))[place]); }

// In force only while frames keep coming: in a loading screen or the pause menu the pad is always the game's.
uint32_t inForce() { return GetTickCount64() - g_asked.load() < 500 ? g_what.load() : 0; }

bool __stdcall gamepadState(void* reading, void* state) {
    ++g_inside;
    const bool ok = g_gamepad(reading, state);
    if (ok && state) {
        g_reads.fetch_add(1, std::memory_order_relaxed);
        filter(static_cast<PadState*>(state), inForce());
    }
    --g_inside;
    return ok;
}

bool __stdcall mouseState(void* reading, void* state) {
    ++g_inside;
    const bool ok = g_mouse(reading, state);
    if (ok && state && (inForce() & kTriggers)) std::memset(state, 0, sizeof(uint32_t));  // its buttons come first
    --g_inside;
    return ok;
}

bool canRun(const void* code) {
    MEMORY_BASIC_INFORMATION m{};
    return code && VirtualQuery(code, &m, sizeof m) && m.State == MEM_COMMIT &&
           (m.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}
bool canRead(const void* from, size_t size) {
    MEMORY_BASIC_INFORMATION m{};
    if (!from || !VirtualQuery(from, &m, sizeof m) || m.State != MEM_COMMIT || (m.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    return static_cast<const char*>(from) + size <= static_cast<const char*>(m.BaseAddress) + m.RegionSize;
}

bool put(int place, void* function) {
    DWORD before = 0;
    if (!VirtualProtect(&g_table[place], sizeof(void*), PAGE_READWRITE, &before)) return false;
    InterlockedExchangePointer(&g_table[place], function);
    VirtualProtect(&g_table[place], sizeof(void*), before, &before);
    return true;
}

// GameInputCreate as the game itself imports it: that is the emulator's, not Windows' own. jaxe fills the imports in by itself and
// leaves Windows an empty list: the directory points at the blank entry that ends the real list, so that one is walked backwards.
Create createOfGame() {
    const auto base = static_cast<const uint8_t*>(getGameBase());
    if (!canRead(base, sizeof(IMAGE_DOS_HEADER))) return nullptr;
    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || !canRead(nt, sizeof *nt) || nt->Signature != IMAGE_NT_SIGNATURE) return nullptr;
    const DWORD size = nt->OptionalHeader.SizeOfImage, imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    auto dll = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + imports);
    auto isEntry = [&](const IMAGE_IMPORT_DESCRIPTOR* d) {
        return canRead(d, sizeof *d) && d->Name && d->FirstThunk && d->Name < size && d->FirstThunk < size && canRead(base + d->Name, 16);
    };
    if (!imports) return nullptr;
    const int step = isEntry(dll) ? 1 : -1;
    for (dll += step < 0 ? -1 : 0; isEntry(dll); dll += step) {
        if (lstrcmpiA(reinterpret_cast<const char*>(base + dll->Name), "GameInput.dll")) continue;
        void* const* slot = reinterpret_cast<void* const*>(base + dll->FirstThunk);  // the game imports this one function
        return canRead(slot, sizeof *slot) && canRun(*slot) ? reinterpret_cast<Create>(*slot) : nullptr;
    }
    return nullptr;
}

const char* g_why = "";         // for the log, when it can't be done

enum class Found { Yes, NotYet, Never };

Found install() {
    if (!g_input) {
        const Create create = createOfGame();
        g_why = "no GameInputCreate among the game's imports";
        if (!create) return Found::Never;
        g_why = "GameInputCreate failed";
        if (FAILED(create(&g_input)) || !g_input) return Found::Never;
    }
    void* reading = nullptr;
    if (FAILED(at<CurrentReading>(g_input, kGetCurrentReading)(g_input, kGamepadKind, nullptr, &reading)) || !reading)
        return Found::NotYet;  // no pad was touched so far
    void** table = *static_cast<void***>(reading);
    bool fits = canRead(table, sizeof(void*) * 25);
    for (int i = 0; fits && i < 25; ++i) fits = canRun(table[i]);
    // The interface is what we take it for only if it says "gamepad" and answers with sticks between -1 and 1.
    g_why = "its readings are not laid out as expected";
    if (fits) fits = (at<InputKind>(reading, kGetInputKind)(reading) & kGamepadKind) != 0;
    if (fits) {
        uint64_t room[32] = {};
        PadState s{};
        fits = at<GetState>(reading, kGetGamepadState)(reading, room);
        std::memcpy(&s, room, sizeof s);
        for (float v : {s.leftTrigger, s.rightTrigger, s.leftX, s.leftY, s.rightX, s.rightY}) fits = fits && v >= -1.01f && v <= 1.01f;
    }
    if (fits) {
        g_table = table;
        g_gamepad = reinterpret_cast<GetState>(table[kGetGamepadState]);
        g_mouse = reinterpret_cast<GetState>(table[kGetMouseState]);
        fits = put(kGetGamepadState, reinterpret_cast<void*>(&gamepadState)) && put(kGetMouseState, reinterpret_cast<void*>(&mouseState));
    }
    at<Release>(reading, kRelease)(reading);
    return fits ? Found::Yes : Found::Never;
}

}  // namespace

void filter(PadState* pad, uint32_t what) {
    const uint32_t down = pad->buttons, pressed = down & ~g_down.exchange(down);
    uint32_t hide = (what & kButtons) ? down & ~uint32_t(kMenuButton) : down & g_hidden.load();
    // The press that opens the menu, and shortcuts. Only what is pressed after R1: L1 held for the game's wheel, where R1 turns the
    // page, stays the game's.
    if (down & kRightShoulder) hide |= pressed & (kDpadLeft | g_shortcuts.load());
    g_hidden = hide;
    pad->buttons = down & ~hide;
    uint32_t triggers = g_hiddenTriggers.load();
    float* const value[] = {&pad->leftTrigger, &pad->rightTrigger};
    for (uint32_t i = 0; i < 2; ++i) {
        const bool pulled = *value[i] > 0.08f, mine = pulled && ((what & kTriggers) || (triggers >> i & 1));
        triggers = (triggers & ~(1u << i)) | uint32_t(mine) << i;
        if (mine || (what & kTriggers)) *value[i] = 0;
    }
    g_hiddenTriggers = triggers;
    if (what & kMove) pad->leftX = pad->leftY = 0;
    if (what & kLook) pad->rightX = pad->rightY = 0;
}

void hold(uint32_t what) { g_next |= what; }

uint32_t bitOf(DWORD code) {
    static const struct { DWORD code; uint32_t bit; } kBits[] = {
        {VK_GAMEPAD_MENU, 0x1}, {VK_GAMEPAD_VIEW, 0x2}, {VK_GAMEPAD_A, 0x4}, {VK_GAMEPAD_B, 0x8}, {VK_GAMEPAD_X, 0x10},
        {VK_GAMEPAD_Y, 0x20}, {VK_GAMEPAD_DPAD_UP, 0x40}, {VK_GAMEPAD_DPAD_DOWN, 0x80}, {VK_GAMEPAD_DPAD_LEFT, 0x100},
        {VK_GAMEPAD_DPAD_RIGHT, 0x200}, {VK_GAMEPAD_LEFT_SHOULDER, 0x400}, {VK_GAMEPAD_RIGHT_SHOULDER, 0x800},
        {VK_GAMEPAD_LEFT_THUMBSTICK_BUTTON, 0x1000}, {VK_GAMEPAD_RIGHT_THUMBSTICK_BUTTON, 0x2000},
    };
    for (const auto& b : kBits) if (b.code == code) return b.bit;
    return 0;
}

void shortcuts(uint32_t bits) { g_shortcuts = bits; }

void tick(double now) {
    g_what = g_next;
    g_next = 0;
    g_asked = GetTickCount64();

    static Timer look{2.0};
    static bool s_over = false;
    static double s_since = 0;
    if (g_table) {  // once: does the game really read its pad here?
        if (!s_over && now - s_since > 10) {
            s_over = true;
            note(format("pad: the game read it %u times in 10 seconds through Octane", g_reads.load()));
        }
        return;
    }
    if (s_over || !look.due(now)) return;
    const Found found = install();
    if (found == Found::NotYet) return;
    s_since = now;
    s_over = found == Found::Never;
    note(s_over ? format("pad: can't be kept from the game: %s", g_why) : "pad: kept from the game while the menu is open (GameInput)");
}

void close() {
    if (g_table) {
        if (g_table[kGetGamepadState] == reinterpret_cast<void*>(&gamepadState)) put(kGetGamepadState, reinterpret_cast<void*>(g_gamepad));
        if (g_table[kGetMouseState] == reinterpret_cast<void*>(&mouseState)) put(kGetMouseState, reinterpret_cast<void*>(g_mouse));
        for (int i = 0; i < 50 && (i < 3 || g_inside.load()); ++i) Sleep(1);  // a call may be on its way through
    }
    g_table = nullptr;
    if (g_input) at<Release>(g_input, kRelease)(g_input);
    g_input = nullptr;
}

}  // namespace guard
