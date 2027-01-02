// Octane.dll: the one file of Octane a layer (jaxe, larp, ...) loads from its mods folder. It starts ViceHook and Octane from
// mods\Octane, so no layer's update or Kerosene switch replaces or removes them: those only know ViceHook.dll and Kerosene.asi
// in the mods folder itself.
//   mods\Octane.dll, mods\Octane\ViceHook.dll, mods\Octane\Octane.asi
// What it did is in mods\Octane\start.log.
//
// With ViceGarage in that folder it also makes the game's room for more than 40 registered cars, see moreCars().
#include <windows.h>

#include <cstring>
#include <string>

namespace {

std::wstring g_mods;  // with the closing backslash

void note(const std::string& text) {
    const HANDLE f = CreateFileW((g_mods + L"Octane\\start.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS,
                                 FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    const std::string line = text + "\r\n";
    DWORD done = 0;
    WriteFile(f, line.data(), DWORD(line.size()), &done, nullptr);
    CloseHandle(f);
}

bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

HMODULE load(const wchar_t* file, const char* name) {
    // With the folder's full path, and the DLL's own folder searched first for what it needs.
    const HMODULE dll = LoadLibraryExW((g_mods + file).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    const DWORD error = dll ? 0 : GetLastError();
    note(dll ? std::string(name) + " started" : std::string(name) + " did not start (Windows error " + std::to_string(error) + ")");
    return dll;
}

// The game has room for 40 registered cars. It makes that room once, a few seconds after it starts, and with more cars than room the rest are
// gone with the next save. ViceGarage raises it to 400, but ViceHook starts it only about half a second before the game needs it: on a fast start
// that can be too late. So the game's routine gets its 400 here, as soon as ViceHook has found the game: the call that looks the number up
// becomes "mov eax, 400". ViceGarage's own hook sits at the routine's start and works as before. Without ViceGarage nothing is changed.
// The routine, and the name of the number, were found by ViceGarage (MIT).
void moreCars(HMODULE hook) {
    constexpr uint32_t kBuild = 1794606036;  // 1.0.2.1
    constexpr uintptr_t kRoutine = 0x5D19040, kLookUp = 0x50CEF40, kRoom = 0x7ED5610;
    const auto base = reinterpret_cast<void* (*)()>(reinterpret_cast<void*>(GetProcAddress(hook, "getGameBase")));
    const auto build = reinterpret_cast<uint32_t (*)()>(reinterpret_cast<void*>(GetProcAddress(hook, "getGameVersion")));
    if (!base || !build) return;
    // ViceHook tells the build last: until then (some 50 ms) it is 0, and the address may not be the final one yet.
    for (const ULONGLONG end = GetTickCount64() + 120000; !(build() && base()) && GetTickCount64() < end;) Sleep(1);
    auto* const game = static_cast<uint8_t*>(base());
    if (!game || !build()) return note("cars: the game wasn't found, its room for cars is left to ViceGarage");
    if (build() != kBuild) return note("cars: another game build, its room for cars is left to ViceGarage");
    uint8_t* const call = game + kRoutine + 0x20;  // 8 bytes from an address that divides by 8: written in one go
    const uint8_t name[] = {0x41, 0xB8, 0x2C, 0xFB, 0xCA, 0xC5};  // mov r8d, the number's name
    const int32_t away = int32_t(int64_t(kLookUp) - int64_t(kRoutine + 0x25));
    if (std::memcmp(call - 0x13, name, sizeof(name)) || call[0] != 0xE8 || std::memcmp(call + 1, &away, 4))
        return note("cars: the game's routine is not what was expected, its room for cars is left to ViceGarage");
    LONG64 now;
    std::memcpy(&now, call, 8);
    const LONG64 ours = (now & ~0xFFFFFFFFFFLL) | 0x00000190B8LL;  // mov eax, 400
    DWORD was = 0;
    if (!VirtualProtect(call, 8, PAGE_EXECUTE_READWRITE, &was)) return note("cars: the game's routine can't be changed, its room for cars is left to ViceGarage");
    InterlockedExchange64(reinterpret_cast<volatile LONG64*>(call), ours);
    VirtualProtect(call, 8, was, &was);
    FlushInstructionCache(GetCurrentProcess(), call, 8);
    void* room = nullptr;
    std::memcpy(&room, game + kRoom, sizeof(room));
    note(room ? "cars: too late, the game had made its room already: close it without saving if cars are missing" : "cars: the game will make room for 400");
}

// Another mod brought a ViceHook of its own. Two in one game would both change the same functions, so Octane joins that one.
void join() {
    note("another ViceHook is in the mods folder or already running: Octane uses that one");
    HMODULE hook = nullptr;
    for (int i = 0; i < 600 && !hook; ++i) {  // up to a minute: the layer loads its mods one after the other
        hook = GetModuleHandleW(L"ViceHook.dll");
        if (!hook) Sleep(100);
    }
    if (!hook) {
        note("it never started: is it blocked or damaged? Octane is not running");
        return;
    }
    using Base = uintptr_t (*)();
    const auto base = reinterpret_cast<Base>(reinterpret_cast<void*>(GetProcAddress(hook, "getGameBase")));
    for (int i = 0; i < 1200 && base && !base(); ++i) Sleep(100);
    Sleep(2000);  // its own plugins first
    if (GetModuleHandleW(L"Octane.asi")) note("Octane is already running");
    else load(L"Octane\\Octane.asi", "Octane");
}

DWORD WINAPI start(void*) {
    DeleteFileW((g_mods + L"Octane\\start.log").c_str());
    if (exists(g_mods + L"Octane.asi") && exists(g_mods + L"ViceHook.dll")) {
        note("Octane.asi is beside ViceHook.dll, which starts it: nothing to do here");
    } else if (!exists(g_mods + L"Octane\\Octane.asi")) {
        note("Octane.asi is missing from this folder: copy the whole Octane folder again");
    } else if (GetModuleHandleW(L"ViceHook.dll") || exists(g_mods + L"ViceHook.dll")) {
        join();
    } else if (!exists(g_mods + L"Octane\\ViceHook.dll")) {
        note("ViceHook.dll is missing from this folder: copy the whole Octane folder again");
    } else {
        const HMODULE hook = load(L"Octane\\ViceHook.dll", "ViceHook");  // it starts every .asi beside it
        if (hook && exists(g_mods + L"Octane\\ViceGarage.asi")) moreCars(hook);
    }
    return 0;
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(module);
    wchar_t path[MAX_PATH] = L"";
    const DWORD n = GetModuleFileNameW(module, path, MAX_PATH);
    g_mods.assign(path, n);
    g_mods.resize(g_mods.find_last_of(L"\\/") + 1);
    // Other DLLs may not be loaded from here: a thread does it, right after this one returns.
    if (const HANDLE thread = CreateThread(nullptr, 0, start, nullptr, 0, nullptr)) CloseHandle(thread);
    return TRUE;
}
