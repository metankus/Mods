// Aeterna Noctis ultrawide fix - native loader.
//
// version.dll proxy that loads the managed part of the mod (AeternaNoctisUltrawide.dll) into
// the game's Mono runtime:
//   1. UnityPlayer.dll resolves every Mono function through GetProcAddress; its import of
//      GetProcAddress is redirected here.
//   2. mono_runtime_invoke is wrapped. The first time the engine invokes a method of the game
//      (Assembly-CSharp) on the main thread, the engine and the game's assemblies are ready:
//      the managed assembly is loaded and UltrawideFix.Entry.Init() is called once.
//   3. After that the wrapper only forwards calls.
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <share.h>

void LoadRealVersionDll();

// ---- log -------------------------------------------------------------------------------
static wchar_t g_dir[MAX_PATH];
static wchar_t g_logPath[MAX_PATH];
static bool g_log = true;

static void Log(const char* fmt, ...) {
    if (!g_log) return;
    FILE* f = _wfsopen(g_logPath, L"a", _SH_DENYNO);
    if (!f) return;
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(f, "%02d:%02d:%02d.%03d [loader] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fputc('\n', f);
    fclose(f);
}

// ---- mono API ----------------------------------------------------------------------------
typedef void MonoDomain; typedef void MonoAssembly; typedef void MonoImage; typedef void MonoClass;
typedef void MonoMethod; typedef void MonoObject; typedef void MonoString;

typedef MonoDomain* (*t_mono_jit_init_version)(const char*, const char*);
typedef MonoObject* (*t_mono_runtime_invoke)(MonoMethod*, void*, void**, MonoObject**);
typedef MonoDomain* (*t_mono_domain_get)();
typedef MonoImage* (*t_mono_image_open_from_data_with_name)(char*, unsigned, int, int*, int, const char*);
typedef MonoAssembly* (*t_mono_assembly_load_from_full)(MonoImage*, const char*, int*, int);
typedef MonoImage* (*t_mono_assembly_get_image)(MonoAssembly*);
typedef MonoClass* (*t_mono_class_from_name)(MonoImage*, const char*, const char*);
typedef MonoMethod* (*t_mono_class_get_method_from_name)(MonoClass*, const char*, int);
typedef MonoClass* (*t_mono_method_get_class)(MonoMethod*);
typedef MonoImage* (*t_mono_class_get_image)(MonoClass*);
typedef const char* (*t_mono_image_get_name)(MonoImage*);
typedef MonoString* (*t_mono_object_to_string)(MonoObject*, MonoObject**);
typedef char* (*t_mono_string_to_utf8)(MonoString*);
typedef void (*t_mono_free)(void*);

static HMODULE g_mono = nullptr;
static t_mono_jit_init_version o_jit_init = nullptr;
static t_mono_runtime_invoke o_invoke = nullptr;
static t_mono_domain_get p_domain_get;
static t_mono_image_open_from_data_with_name p_image_open;
static t_mono_assembly_load_from_full p_assembly_load;
static t_mono_assembly_get_image p_assembly_image;
static t_mono_class_from_name p_class_from_name;
static t_mono_class_get_method_from_name p_get_method;
static t_mono_method_get_class p_method_class;
static t_mono_class_get_image p_class_image;
static t_mono_image_get_name p_image_name;
static t_mono_object_to_string p_to_string;
static t_mono_string_to_utf8 p_to_utf8;
static t_mono_free p_free;

static FARPROC(WINAPI* o_GetProcAddress)(HMODULE, LPCSTR) = nullptr;
static DWORD g_mainThread = 0;
static volatile LONG g_started = 0;

template <class T> static void Resolve(T& out, const char* name) {
    out = (T)o_GetProcAddress(g_mono, name);
    if (!out) Log("missing mono export %s", name);
}

static void ResolveMono(HMODULE mono) {
    if (g_mono) return;
    g_mono = mono;
    Resolve(p_domain_get, "mono_domain_get");
    Resolve(p_image_open, "mono_image_open_from_data_with_name");
    Resolve(p_assembly_load, "mono_assembly_load_from_full");
    Resolve(p_assembly_image, "mono_assembly_get_image");
    Resolve(p_class_from_name, "mono_class_from_name");
    Resolve(p_get_method, "mono_class_get_method_from_name");
    Resolve(p_method_class, "mono_method_get_class");
    Resolve(p_class_image, "mono_class_get_image");
    Resolve(p_image_name, "mono_image_get_name");
    Resolve(p_to_string, "mono_object_to_string");
    Resolve(p_to_utf8, "mono_string_to_utf8");
    Resolve(p_free, "mono_free");
}

static void LogException(MonoObject* exc) {
    if (!exc || !p_to_string || !p_to_utf8) return;
    MonoObject* e2 = nullptr;
    MonoString* s = p_to_string(exc, &e2);
    if (!s || e2) { Log("managed exception (no text)"); return; }
    char* txt = p_to_utf8(s);
    Log("managed exception: %s", txt ? txt : "?");
    if (txt && p_free) p_free(txt);
}

// Loads the managed assembly from memory (the file stays unlocked) and runs Entry.Init().
static void StartManaged() {
    wchar_t path[MAX_PATH];
    swprintf(path, MAX_PATH, L"%s\\AeternaNoctisUltrawide.dll", g_dir);
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) { Log("AeternaNoctisUltrawide.dll not found next to the game exe"); return; }
    DWORD size = GetFileSize(h, nullptr), read = 0;
    char* data = (char*)HeapAlloc(GetProcessHeap(), 0, size);
    BOOL ok = data && ReadFile(h, data, size, &read, nullptr) && read == size;
    CloseHandle(h);
    if (!ok) { Log("cannot read AeternaNoctisUltrawide.dll"); return; }

    char apath[MAX_PATH * 3];
    WideCharToMultiByte(CP_UTF8, 0, path, -1, apath, sizeof(apath), nullptr, nullptr);
    int status = 0;
    MonoImage* img = p_image_open(data, size, 1, &status, 0, apath);
    HeapFree(GetProcessHeap(), 0, data);
    if (!img || status) { Log("mono_image_open failed (%d)", status); return; }
    MonoAssembly* asmb = p_assembly_load(img, apath, &status, 0);
    if (!asmb || status) { Log("mono_assembly_load failed (%d)", status); return; }
    MonoClass* cls = p_class_from_name(p_assembly_image(asmb), "UltrawideFix", "Entry");
    MonoMethod* init = cls ? p_get_method(cls, "Init", 0) : nullptr;
    if (!init) { Log("UltrawideFix.Entry.Init not found"); return; }
    MonoObject* exc = nullptr;
    o_invoke(init, nullptr, nullptr, &exc);
    if (exc) LogException(exc);
    else Log("managed part started");
}

static MonoObject* H_mono_runtime_invoke(MonoMethod* method, void* obj, void** params, MonoObject** exc) {
    if (!g_started && GetCurrentThreadId() == g_mainThread && p_method_class) {
        MonoClass* k = p_method_class(method);
        const char* img = k ? p_image_name(p_class_image(k)) : nullptr;
        if (img && strcmp(img, "Assembly-CSharp") == 0 && !InterlockedExchange(&g_started, 1)) {
            Log("first game script call; starting the managed part");
            StartManaged();
        }
    }
    return o_invoke(method, obj, params, exc);
}

static MonoDomain* H_mono_jit_init_version(const char* name, const char* ver) {
    g_mainThread = GetCurrentThreadId();
    MonoDomain* d = o_jit_init(name, ver);
    Log("mono initialised (%s, %s)", name ? name : "", ver ? ver : "");
    return d;
}

static FARPROC WINAPI H_GetProcAddress(HMODULE mod, LPCSTR name) {
    FARPROC p = o_GetProcAddress(mod, name);
    if (!p || ((ULONG_PTR)name >> 16) == 0) return p;
    if (name[0] != 'm' || strncmp(name, "mono_", 5) != 0) return p;
    if (strcmp(name, "mono_jit_init_version") == 0) {
        ResolveMono(mod);
        o_jit_init = (t_mono_jit_init_version)p;
        return (FARPROC)H_mono_jit_init_version;
    }
    if (strcmp(name, "mono_runtime_invoke") == 0) {
        ResolveMono(mod);
        o_invoke = (t_mono_runtime_invoke)p;
        return (FARPROC)H_mono_runtime_invoke;
    }
    return p;
}

// Redirects one import of `module` (by DLL and function name) and returns the old pointer.
static void* PatchImport(HMODULE module, const char* dll, const char* func, void* hook) {
    auto base = (BYTE*)module;
    auto dos = (IMAGE_DOS_HEADER*)base;
    auto nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    auto& dirEntry = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dirEntry.VirtualAddress) return nullptr;
    for (auto imp = (IMAGE_IMPORT_DESCRIPTOR*)(base + dirEntry.VirtualAddress); imp->Name; imp++) {
        if (_stricmp((char*)(base + imp->Name), dll) != 0) continue;
        auto names = (IMAGE_THUNK_DATA*)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto funcs = (IMAGE_THUNK_DATA*)(base + imp->FirstThunk);
        for (; names->u1.AddressOfData; names++, funcs++) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            auto ibn = (IMAGE_IMPORT_BY_NAME*)(base + names->u1.AddressOfData);
            if (strcmp((char*)ibn->Name, func) != 0) continue;
            DWORD old;
            VirtualProtect(&funcs->u1.Function, sizeof(void*), PAGE_READWRITE, &old);
            void* prev = (void*)funcs->u1.Function;
            funcs->u1.Function = (ULONG_PTR)hook;
            VirtualProtect(&funcs->u1.Function, sizeof(void*), old, &old);
            return prev;
        }
    }
    return nullptr;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(inst);
    LoadRealVersionDll();

    GetModuleFileNameW(nullptr, g_dir, MAX_PATH);
    wchar_t* slash = wcsrchr(g_dir, L'\\');
    if (slash) *slash = 0;
    swprintf(g_logPath, MAX_PATH, L"%s\\ultrawide_log.txt", g_dir);
    wchar_t ini[MAX_PATH];
    swprintf(ini, MAX_PATH, L"%s\\ultrawide.ini", g_dir);
    g_log = GetPrivateProfileIntW(L"Debug", L"Log", 1, ini) != 0;
    if (GetPrivateProfileIntW(L"Ultrawide", L"Enabled", 1, ini) == 0) return TRUE;

    // Only the game process (version.dll is also loaded by the crash handler).
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const wchar_t* exeName = wcsrchr(exe, L'\\');
    if (!exeName || _wcsicmp(exeName + 1, L"UnityCrashHandler64.exe") == 0) return TRUE;

    DeleteFileW(g_logPath);
    HMODULE up = GetModuleHandleW(L"UnityPlayer.dll");
    if (!up) { Log("UnityPlayer.dll is not loaded"); return TRUE; }
    o_GetProcAddress = (FARPROC(WINAPI*)(HMODULE, LPCSTR))GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetProcAddress");
    if (!PatchImport(up, "KERNEL32.dll", "GetProcAddress", (void*)H_GetProcAddress))
        Log("cannot redirect GetProcAddress in UnityPlayer.dll");
    else
        Log("loader ready");
    return TRUE;
}
