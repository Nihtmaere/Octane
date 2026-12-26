#include "pad.h"

#include <algorithm>
#include <vector>

namespace pad {
namespace {

constexpr DWORD kSony = 0x054C;
bool isDualSense(DWORD product) { return product == 0x0CE6 || product == 0x0DF2; }                       // and the Edge
bool isDualShock(DWORD product) { return product == 0x05C4 || product == 0x09CC || product == 0x0BA0; }  // and its USB adapter

HANDLE g_pad = INVALID_HANDLE_VALUE;
bool g_dualSense = false, g_reading = false, g_known = false;
OVERLAPPED g_read;
uint8_t g_report[1024];
VhPad g_now{};
bool g_disguised = false;       // ViceHook sees our PlayStation pad too, as an Xbox one (DS4Windows and the like do that)
WORD g_told = 0;                // the buttons `key` knows to be down

const struct { WORD bit; DWORD code; } kKeys[] = {
    {0x0001, VK_GAMEPAD_DPAD_UP}, {0x0002, VK_GAMEPAD_DPAD_DOWN}, {0x0004, VK_GAMEPAD_DPAD_LEFT}, {0x0008, VK_GAMEPAD_DPAD_RIGHT},
    {0x0010, VK_GAMEPAD_MENU}, {0x0020, VK_GAMEPAD_VIEW}, {0x0040, VK_GAMEPAD_LEFT_THUMBSTICK_BUTTON},
    {0x0080, VK_GAMEPAD_RIGHT_THUMBSTICK_BUTTON}, {0x0100, VK_GAMEPAD_LEFT_SHOULDER}, {0x0200, VK_GAMEPAD_RIGHT_SHOULDER},
    {0x1000, VK_GAMEPAD_A}, {0x2000, VK_GAMEPAD_B}, {0x4000, VK_GAMEPAD_X}, {0x8000, VK_GAMEPAD_Y},
};

SHORT stick(uint8_t raw, bool flip) {
    const int v = (int(raw) - 128) * 257;
    return SHORT(std::clamp(flip ? -v : v, -32768, 32767));
}

bool startRead() {
    ResetEvent(g_read.hEvent);
    const HANDLE event = g_read.hEvent;
    g_read = OVERLAPPED{};
    g_read.hEvent = event;
    g_reading = ReadFile(g_pad, g_report, sizeof g_report, nullptr, &g_read) || GetLastError() == ERROR_IO_PENDING;
    return g_reading;
}

void open() {
    UINT count = 0;
    GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST));
    std::vector<RAWINPUTDEVICELIST> devices(count);
    if (!count) return;
    const UINT got = GetRawInputDeviceList(devices.data(), &count, sizeof(RAWINPUTDEVICELIST));
    if (got == UINT(-1)) return;
    for (UINT i = 0; i < got; ++i) {
        if (devices[i].dwType != RIM_TYPEHID) continue;
        RID_DEVICE_INFO info{};
        UINT size = info.cbSize = sizeof info;
        if (GetRawInputDeviceInfoW(devices[i].hDevice, RIDI_DEVICEINFO, &info, &size) == UINT(-1)) continue;
        const DWORD product = info.hid.dwProductId;
        if (info.hid.dwVendorId != kSony || !(isDualSense(product) || isDualShock(product)) || info.hid.usUsagePage != 1 ||
            info.hid.usUsage != 5)
            continue;
        wchar_t path[512] = L"";
        size = 511;
        if (GetRawInputDeviceInfoW(devices[i].hDevice, RIDI_DEVICENAME, path, &size) == UINT(-1)) continue;
        g_pad = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (g_pad == INVALID_HANDLE_VALUE) continue;
        g_dualSense = isDualSense(product);
        g_read.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (g_read.hEvent && startRead()) return note(g_dualSense ? "pad: DualSense" : "pad: DualShock 4");
        close();
    }
}

bool inFront() {
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId();
}

}  // namespace

bool lookForPads = true;

bool decode(const uint8_t* r, size_t length, bool dualSense, VhPad* out) {
    size_t sticks, buttons, triggers;
    if (length < 12) return false;
    if (r[0] == 0x31 && dualSense) sticks = 2, triggers = 6, buttons = 9;                        // DualSense, Bluetooth
    else if (r[0] == 0x11 && !dualSense) sticks = 3, buttons = 7, triggers = 10;                 // DualShock 4, Bluetooth
    else if (r[0] == 0x01 && dualSense && length == 64) sticks = 1, triggers = 5, buttons = 8;   // DualSense, USB
    else if (r[0] == 0x01) sticks = 1, buttons = 5, triggers = 8;                                // DualShock 4, and the short form
    else return false;
    // The d-pad is a compass: 0 is up, then clockwise in eighths; 8 is nothing.
    static const WORD kCompass[] = {0x1, 0x9, 0x8, 0xA, 0x2, 0x6, 0x4, 0x5};
    const uint8_t a = r[buttons], b = r[buttons + 1];
    WORD bits = (a & 15) < 8 ? kCompass[a & 15] : WORD(0);
    const struct { uint8_t from, mask; WORD to; } map[] = {
        {a, 0x10, 0x4000}, {a, 0x20, 0x1000}, {a, 0x40, 0x2000}, {a, 0x80, 0x8000},              // square, cross, circle, triangle
        {b, 0x01, 0x0100}, {b, 0x02, 0x0200}, {b, 0x10, 0x0020}, {b, 0x20, 0x0010},              // L1, R1, create, options
        {b, 0x40, 0x0040}, {b, 0x80, 0x0080},                                                    // L3, R3
    };
    for (const auto& m : map) if (m.from & m.mask) bits = WORD(bits | m.to);
    out->buttons = bits;
    out->thumbLX = stick(r[sticks], false);
    out->thumbLY = stick(r[sticks + 1], true);
    out->thumbRX = stick(r[sticks + 2], false);
    out->thumbRY = stick(r[sticks + 3], true);
    out->leftTrigger = r[triggers];
    out->rightTrigger = r[triggers + 1];
    return true;
}

void close() {
    if (g_pad != INVALID_HANDLE_VALUE) {
        if (g_reading) {  // Windows writes into g_report until this is over
            DWORD n = 0;
            CancelIoEx(g_pad, &g_read);
            GetOverlappedResult(g_pad, &g_read, &n, TRUE);
        }
        CloseHandle(g_pad);
    }
    if (g_read.hEvent) CloseHandle(g_read.hEvent);
    g_pad = INVALID_HANDLE_VALUE;
    g_read = OVERLAPPED{};
    g_reading = g_known = false;
    g_now = VhPad{};
}

void tick(double now, void (*key)(DWORD code, bool down)) {
    static Timer look{3.0};
    if (lookForPads && g_pad == INVALID_HANDLE_VALUE && look.due(now)) open();
    // A pad sends hundreds of reports a second: take them all in, so the last one is from now.
    for (int i = 0; i < 64 && g_pad != INVALID_HANDLE_VALUE; ++i) {
        DWORD n = 0;
        if (!GetOverlappedResult(g_pad, &g_read, &n, FALSE)) {
            if (GetLastError() == ERROR_IO_INCOMPLETE) break;
            g_reading = false;
            note("pad: gone");
            close();
            break;
        }
        g_reading = false;
        if (decode(g_report, n, g_dualSense, &g_now)) g_known = true;
        if (!startRead()) close();
    }
    VhPad other;
    const bool seen = hook::pad(&other);
    const bool ours = g_known && inFront() && !seen;  // a pad ViceHook sees comes through its key handler
    if (seen && other.buttons) g_disguised = g_known && (g_now.buttons & other.buttons) != 0;
    const WORD down = ours ? g_now.buttons : WORD(0);
    const WORD changed = WORD(down ^ g_told);
    g_told = down;
    // R1 first: pressed together with another button, within one frame, the two are a combo.
    constexpr WORD kR1 = 0x0200;
    if (changed & kR1) key(VK_GAMEPAD_RIGHT_SHOULDER, (down & kR1) != 0);
    for (const auto& k : kKeys) if (changed & k.bit & ~kR1) key(k.code, (down & k.bit) != 0);
}

bool state(VhPad* out) {
#ifdef OCTANE_TEST
    if (testState(out)) return true;
#endif
    if (hook::pad(out)) return true;
    if (g_known) *out = g_now;
    return g_known;
}

bool playStation() {
    VhPad other;
#ifdef OCTANE_TEST
    if (testState(&other)) return true;
#endif
    return g_known && (g_disguised || !hook::pad(&other));
}

}  // namespace pad
