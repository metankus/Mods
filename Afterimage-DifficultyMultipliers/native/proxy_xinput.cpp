// xinput1_3.dll proxy: forwards every export to the system xinput1_3.dll (or xinput1_4.dll).
#include <windows.h>

static HMODULE g_real = nullptr;
static FARPROC g_fn[11] = {};

static void LoadReal() {
    if (g_real) return;
    wchar_t path[MAX_PATH];
    UINT n = GetSystemDirectoryW(path, MAX_PATH);
    if (n == 0 || n > MAX_PATH - 20) return;
    lstrcatW(path, L"\\xinput1_3.dll");
    g_real = LoadLibraryW(path);
    if (!g_real) {
        GetSystemDirectoryW(path, MAX_PATH);
        lstrcatW(path, L"\\xinput1_4.dll");
        g_real = LoadLibraryW(path);
    }
    if (!g_real) return;
    const char* names[7] = {"XInputGetState", "XInputSetState", "XInputGetCapabilities", "XInputEnable",
                            "XInputGetDSoundAudioDeviceGuids", "XInputGetBatteryInformation", "XInputGetKeystroke"};
    for (int i = 0; i < 7; i++) g_fn[i] = GetProcAddress(g_real, names[i]);
    for (int i = 0; i < 4; i++) g_fn[7 + i] = GetProcAddress(g_real, MAKEINTRESOURCEA(100 + i));
}

template <typename T> static T Fn(int i) { LoadReal(); return reinterpret_cast<T>(g_fn[i]); }

extern "C" {
DWORD WINAPI P_XInputGetState(DWORD a, void* b) { auto f = Fn<DWORD(WINAPI*)(DWORD, void*)>(0); return f ? f(a, b) : ERROR_DEVICE_NOT_CONNECTED; }
DWORD WINAPI P_XInputSetState(DWORD a, void* b) { auto f = Fn<DWORD(WINAPI*)(DWORD, void*)>(1); return f ? f(a, b) : ERROR_DEVICE_NOT_CONNECTED; }
DWORD WINAPI P_XInputGetCapabilities(DWORD a, DWORD b, void* c) { auto f = Fn<DWORD(WINAPI*)(DWORD, DWORD, void*)>(2); return f ? f(a, b, c) : ERROR_DEVICE_NOT_CONNECTED; }
void WINAPI P_XInputEnable(BOOL a) { auto f = Fn<void(WINAPI*)(BOOL)>(3); if (f) f(a); }
DWORD WINAPI P_XInputGetDSoundAudioDeviceGuids(DWORD a, GUID* b, GUID* c) { auto f = Fn<DWORD(WINAPI*)(DWORD, GUID*, GUID*)>(4); return f ? f(a, b, c) : ERROR_DEVICE_NOT_CONNECTED; }
DWORD WINAPI P_XInputGetBatteryInformation(DWORD a, BYTE b, void* c) { auto f = Fn<DWORD(WINAPI*)(DWORD, BYTE, void*)>(5); return f ? f(a, b, c) : ERROR_DEVICE_NOT_CONNECTED; }
DWORD WINAPI P_XInputGetKeystroke(DWORD a, DWORD b, void* c) { auto f = Fn<DWORD(WINAPI*)(DWORD, DWORD, void*)>(6); return f ? f(a, b, c) : ERROR_DEVICE_NOT_CONNECTED; }
DWORD WINAPI P_XInputGetStateEx(DWORD a, void* b) { auto f = Fn<DWORD(WINAPI*)(DWORD, void*)>(7); if (!f) f = Fn<DWORD(WINAPI*)(DWORD, void*)>(0); return f ? f(a, b) : ERROR_DEVICE_NOT_CONNECTED; }
DWORD WINAPI P_XInputWaitForGuideButton(DWORD a, DWORD b, void* c) { auto f = Fn<DWORD(WINAPI*)(DWORD, DWORD, void*)>(8); return f ? f(a, b, c) : ERROR_DEVICE_NOT_CONNECTED; }
DWORD WINAPI P_XInputCancelGuideButtonWait(DWORD a) { auto f = Fn<DWORD(WINAPI*)(DWORD)>(9); return f ? f(a) : ERROR_DEVICE_NOT_CONNECTED; }
DWORD WINAPI P_XInputPowerOffController(DWORD a) { auto f = Fn<DWORD(WINAPI*)(DWORD)>(10); return f ? f(a) : ERROR_DEVICE_NOT_CONNECTED; }
}
