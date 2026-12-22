// Octane.dll: the one file of Octane a layer (jaxe, larp, ...) loads from its mods folder. It starts ViceHook and Octane from
// mods\Octane, so no layer's update or Kerosene switch replaces or removes them: those only know ViceHook.dll and Kerosene.asi
// in the mods folder itself.
//   mods\Octane.dll, mods\Octane\ViceHook.dll, mods\Octane\Octane.asi
// What it did is in mods\Octane\start.log.
#include <windows.h>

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

bool load(const wchar_t* file, const char* name) {
    // With the folder's full path, and the DLL's own folder searched first for what it needs.
    const HMODULE dll = LoadLibraryExW((g_mods + file).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    const DWORD error = dll ? 0 : GetLastError();
    note(dll ? std::string(name) + " started" : std::string(name) + " did not start (Windows error " + std::to_string(error) + ")");
    return dll != nullptr;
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
        load(L"Octane\\ViceHook.dll", "ViceHook");  // it starts every .asi beside it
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
