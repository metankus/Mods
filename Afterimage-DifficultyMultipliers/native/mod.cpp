// Afterimage Difficulty mod - native part (loaded as xinput1_3.dll, see proxy_xinput.cpp).
//
// The game runs its gameplay logic in Lua 5.4 (UKSLua plugin). The plugin calls the Lua C API
// through a static function-pointer table in the exe's .data section. This DLL finds that
// table, swaps the lua_gc entry for a wrapper and, from inside that wrapper (game thread,
// outside any running Lua code), loads AfterimageDifficulty.lua into the game's Lua state.
// No game code bytes and no game files are modified.
//
// The research tools used to build the mod (script dump, API call counters) are kept in
// research\native\mod_research.cpp and are not part of the release DLL.
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#define MOD_VERSION "1.0.0"

// ---------------------------------------------------------------- Lua types
struct lua_State;
typedef intptr_t lua_KContext;
typedef int (*lua_CFunction)(lua_State*);
typedef int (*lua_KFunction)(lua_State*, int, lua_KContext);
typedef const char* (*lua_Reader)(lua_State*, void*, size_t*);

#define LUA_TFUNCTION 6

// Index in the game's API table = index in lua.h declaration order + 3.
enum {
    I_gettop = 10, I_settop = 11, I_toboolean = 26, I_tolstring = 27,
    I_pushnil = 36, I_pushnumber = 37, I_pushstring = 40, I_pushcclosure = 43, I_pushboolean = 44,
    I_getglobal = 47, I_createtable = 54, I_setglobal = 58, I_setfield = 60,
    I_pcallk = 68, I_load = 69, I_gc = 77,
    I_COUNT = 120
};

static void** g_tab = nullptr;  // live table (in the game's .data)
static void* g_orig[I_COUNT];    // original pointers

#define API(idx, T) ((T)g_orig[idx])
static int  l_gettop(lua_State* L) { return API(I_gettop, int (*)(lua_State*))(L); }
static void l_settop(lua_State* L, int i) { API(I_settop, void (*)(lua_State*, int))(L, i); }
static int  l_toboolean(lua_State* L, int i) { return API(I_toboolean, int (*)(lua_State*, int))(L, i); }
static const char* l_tolstring(lua_State* L, int i, size_t* n) { return API(I_tolstring, const char* (*)(lua_State*, int, size_t*))(L, i, n); }
static void l_pushnumber(lua_State* L, double v) { API(I_pushnumber, void (*)(lua_State*, double))(L, v); }
static void l_pushstring(lua_State* L, const char* s) { API(I_pushstring, const char* (*)(lua_State*, const char*))(L, s); }
static void l_pushcclosure(lua_State* L, lua_CFunction f, int n) { API(I_pushcclosure, void (*)(lua_State*, lua_CFunction, int))(L, f, n); }
static void l_pushboolean(lua_State* L, int b) { API(I_pushboolean, void (*)(lua_State*, int))(L, b); }
static int  l_getglobal(lua_State* L, const char* n) { return API(I_getglobal, int (*)(lua_State*, const char*))(L, n); }
static void l_createtable(lua_State* L, int a, int b) { API(I_createtable, void (*)(lua_State*, int, int))(L, a, b); }
static void l_setglobal(lua_State* L, const char* n) { API(I_setglobal, void (*)(lua_State*, const char*))(L, n); }
static void l_setfield(lua_State* L, int i, const char* n) { API(I_setfield, void (*)(lua_State*, int, const char*))(L, i, n); }
typedef int (*pcallk_t)(lua_State*, int, int, int, lua_KContext, lua_KFunction);
typedef int (*load_t)(lua_State*, lua_Reader, void*, const char*, const char*);
static int l_pcall(lua_State* L, int na, int nr) { return ((pcallk_t)g_orig[I_pcallk])(L, na, nr, 0, 0, nullptr); }

// ---------------------------------------------------------------- config / log
static wchar_t g_dir[MAX_PATH];  // folder of this DLL (with trailing backslash)
static double g_dealt = 0.5, g_taken = 2.0, g_hazard = -1.0;
static int g_enabled = 1, g_log = 1, g_debug = 0;
static CRITICAL_SECTION g_logcs;
static FILE* g_logf = nullptr;

static void Log(const char* fmt, ...) {
    if (!g_log) return;
    EnterCriticalSection(&g_logcs);
    if (!g_logf) {
        wchar_t p[MAX_PATH];
        lstrcpyW(p, g_dir); lstrcatW(p, L"AfterimageDifficulty.log");
        g_logf = _wfopen(p, L"w");
    }
    if (g_logf) {
        SYSTEMTIME t; GetLocalTime(&t);
        fprintf(g_logf, "[%02d:%02d:%02d.%03d] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
        va_list a; va_start(a, fmt); vfprintf(g_logf, fmt, a); va_end(a);
        fputc('\n', g_logf); fflush(g_logf);
    }
    LeaveCriticalSection(&g_logcs);
}

static double IniNum(const wchar_t* ini, const wchar_t* sec, const wchar_t* key, double def) {
    wchar_t buf[64];
    GetPrivateProfileStringW(sec, key, L"", buf, 64, ini);
    if (!buf[0]) return def;
    wchar_t* end = nullptr;
    double v = wcstod(buf, &end);
    return (end == buf) ? def : v;
}

static void LoadConfig() {
    wchar_t ini[MAX_PATH];
    lstrcpyW(ini, g_dir); lstrcatW(ini, L"AfterimageDifficulty.ini");
    g_enabled = IniNum(ini, L"Difficulty", L"Enabled", 1) != 0;
    g_dealt = IniNum(ini, L"Difficulty", L"DamageDealt", 0.5);
    g_taken = IniNum(ini, L"Difficulty", L"DamageTaken", 2.0);
    g_hazard = IniNum(ini, L"Difficulty", L"HazardDamageTaken", -1.0);
    g_log = IniNum(ini, L"Debug", L"Log", 1) != 0;
    g_debug = (int)IniNum(ini, L"Debug", L"Debug", 0);  // 1 = log hits, 2 = also test commands
    if (g_debug < 0) g_debug = 0;
    // out-of-range values fall back to the game's normal damage (x1)
    if (!(g_dealt >= 0.0 && g_dealt <= 100.0)) g_dealt = 1.0;
    if (!(g_taken >= 0.0 && g_taken <= 100.0)) g_taken = 1.0;
    if (!(g_hazard >= 0.0 && g_hazard <= 100.0)) g_hazard = -1.0;  // -1 = same as DamageTaken
}

// ---------------------------------------------------------------- script injection
static thread_local int t_inside = 0;
// One slot per Lua global state seen by the hook (the game can run more than one state).
struct StateSlot { void* G; ULONGLONG nextTry; bool dead; };
static StateSlot g_slots[8];
static int g_slotN = 0;
static CRITICAL_SECTION g_injcs;

static void* StateG(lua_State* L) { return *(void**)((char*)L + 0x18); }  // L->l_G

static int C_Log(lua_State* L) {
    size_t n = 0;
    const char* s = l_tolstring(L, 1, &n);
    Log("[lua] %s", s ? s : "(non-string)");
    return 0;
}

static char* ReadFileAll(const wchar_t* path, size_t* len) {
    FILE* f = _wfopen(path, L"rb");
    if (!f) return nullptr;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char* b = (n >= 0) ? (char*)malloc((size_t)n + 1) : nullptr;
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = nullptr; }
    fclose(f);
    if (b) { b[n] = 0; *len = (size_t)n; }
    return b;
}

struct StrReader { const char* s; size_t n; };
static const char* StrRead(lua_State*, void* ud, size_t* sz) {
    StrReader* r = (StrReader*)ud;
    if (!r->n) { *sz = 0; return nullptr; }
    *sz = r->n; r->n = 0; return r->s;
}

static void LogError(lua_State* L, const char* what) {
    size_t n; const char* e = l_tolstring(L, -1, &n);
    Log("ERROR: %s: %s", what, e ? e : "?");
}

// Debug=2 only (developer testing aid): runs aidiff_cmd.lua from the DLL folder once in the game's Lua
// state and deletes it. Never active with Debug=0 or 1.
static void RunDebugCommand(lua_State* L, int top) {
    wchar_t p[MAX_PATH];
    lstrcpyW(p, g_dir); lstrcatW(p, L"aidiff_cmd.lua");
    size_t len = 0;
    char* src = ReadFileAll(p, &len);
    if (!src) return;
    DeleteFileW(p);
    StrReader r = {src, len};
    int st = ((load_t)g_orig[I_load])(L, StrRead, &r, "@aidiff_cmd.lua", "t");
    free(src);
    if (st == 0) st = l_pcall(L, 0, 0);
    if (st != 0) LogError(L, "debug command");
    else Log("debug command done");
    l_settop(L, top);
}

// Runs the mod script in state L (once per global state). The script's __AIDIFF_INIT returns
// true once it has installed its hooks; until then it is retried every 500 ms (the game's
// modules load after the Lua state is created). After success it is still called every 2 s:
// it returns at once unless the game reloaded PropertyCalculate, in which case it patches
// the new copy.
static void TryInject(lua_State* L) {
    void* G = StateG(L);
    StateSlot* slot = nullptr;
    for (int i = 0; i < g_slotN; i++) if (g_slots[i].G == G) slot = &g_slots[i];
    if (!slot) {
        if (g_slotN >= 8) return;
        slot = &g_slots[g_slotN++];
        slot->G = G; slot->nextTry = 0; slot->dead = false;
    }
    if (slot->dead) return;
    ULONGLONG now = GetTickCount64();
    if (now < slot->nextTry) return;
    slot->nextTry = now + 500;

    int top = l_gettop(L);
    int t = l_getglobal(L, "__AIDIFF_INIT");
    l_settop(L, top);
    if (t != LUA_TFUNCTION) {
        // wait until the base library is open
        if (l_getglobal(L, "pcall") != LUA_TFUNCTION) { l_settop(L, top); return; }
        l_settop(L, top);
        wchar_t p[MAX_PATH];
        lstrcpyW(p, g_dir); lstrcatW(p, L"AfterimageDifficulty.lua");
        size_t len = 0;
        char* src = ReadFileAll(p, &len);
        if (!src) {
            Log("ERROR: AfterimageDifficulty.lua not found next to xinput1_3.dll - mod inactive");
            slot->dead = true;
            return;
        }
        l_createtable(L, 0, 8);
        l_pushnumber(L, g_dealt); l_setfield(L, -2, "DamageDealt");
        l_pushnumber(L, g_taken); l_setfield(L, -2, "DamageTaken");
        l_pushnumber(L, g_hazard); l_setfield(L, -2, "HazardDamageTaken");
        l_pushboolean(L, g_debug > 0); l_setfield(L, -2, "Debug");
        l_pushboolean(L, g_log); l_setfield(L, -2, "Log");
        l_pushstring(L, MOD_VERSION); l_setfield(L, -2, "Version");
        l_setglobal(L, "__AIDIFF_CFG");
        l_pushcclosure(L, C_Log, 0); l_setglobal(L, "__AIDIFF_LOG");
        StrReader r = {src, len};
        int st = ((load_t)g_orig[I_load])(L, StrRead, &r, "@AfterimageDifficulty.lua", "t");
        free(src);
        if (st == 0) st = l_pcall(L, 0, 0);
        if (st != 0) {
            LogError(L, "AfterimageDifficulty.lua failed to load");
            l_settop(L, top);
            slot->dead = true;
            return;
        }
        l_settop(L, top);
        if (l_getglobal(L, "__AIDIFF_INIT") != LUA_TFUNCTION) {
            Log("ERROR: AfterimageDifficulty.lua did not define __AIDIFF_INIT");
            l_settop(L, top);
            slot->dead = true;
            return;
        }
        l_settop(L, top);
        Log("script loaded into Lua state %p", G);
    }
    l_getglobal(L, "__AIDIFF_INIT");
    int st = l_pcall(L, 0, 1);
    if (st != 0) {
        LogError(L, "__AIDIFF_INIT");
        slot->dead = true;
    } else if (l_toboolean(L, -1)) {
        slot->nextTry = now + (g_debug ? 300 : 2000);
        if (g_debug >= 2) RunDebugCommand(L, top);
    }
    l_settop(L, top);
}

// lua_gc(L, what, ...) is called by the game every frame on the game thread, outside of any
// running Lua code: a safe place to run the mod script. The fast path is one TLS check, one
// TryEnterCriticalSection and one GetTickCount64.
typedef int (*gc_t)(lua_State*, int, intptr_t, intptr_t, intptr_t);
static int Hook_gc(lua_State* L, int what, intptr_t a, intptr_t b, intptr_t c) {
    if (!t_inside && TryEnterCriticalSection(&g_injcs)) {
        t_inside = 1;
        TryInject(L);
        t_inside = 0;
        LeaveCriticalSection(&g_injcs);
    }
    return ((gc_t)g_orig[I_gc])(L, what, a, b, c);  // lua_gc is varargs: forward the extra args
}

// ---------------------------------------------------------------- table discovery
static bool InRange(void* p, BYTE* lo, size_t n) { return (BYTE*)p >= lo && (BYTE*)p < lo + n; }

static bool FindTable() {
    BYTE* base = (BYTE*)GetModuleHandleW(nullptr);
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    BYTE *text = nullptr, *data = nullptr; size_t textN = 0, dataN = 0;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        if (!memcmp(sec[i].Name, ".text", 5)) { text = base + sec[i].VirtualAddress; textN = sec[i].Misc.VirtualSize; }
        if (!memcmp(sec[i].Name, ".data", 5)) { data = base + sec[i].VirtualAddress; dataN = sec[i].Misc.VirtualSize; }
    }
    if (!text || !data) { Log("ERROR: exe sections not found - mod inactive"); return false; }
    // lua_gettop: mov rax,[rcx+20h]; mov rdx,[rcx+10h]; sub rdx,[rax]; lea rax,[rdx-10h]; sar rax,4; ret
    static const BYTE sig[] = {0x48, 0x8B, 0x41, 0x20, 0x48, 0x8B, 0x51, 0x10, 0x48, 0x2B, 0x10, 0x48, 0x8D, 0x42, 0xF0, 0x48, 0xC1, 0xF8, 0x04, 0xC3};
    // lua_pushnil: mov rax,[rcx+10h]; mov byte [rax+8],0; add qword [rcx+10h],10h; ret
    static const BYTE pnil[] = {0x48, 0x8B, 0x41, 0x10, 0xC6, 0x40, 0x08, 0x00, 0x48, 0x83, 0x41, 0x10, 0x10, 0xC3};
    for (size_t i = 0; i + sizeof(sig) < textN; i++) {
        if (text[i] != 0x48 || memcmp(text + i, sig, sizeof(sig))) continue;
        BYTE* fn = text + i;
        for (size_t j = I_gettop * 8; j + 8 <= dataN; j += 8) {
            if (*(BYTE**)(data + j) != fn) continue;
            if (j - I_gettop * 8 + I_COUNT * 8 > dataN) continue;
            void** t = (void**)(data + j - I_gettop * 8);
            bool ok = true;
            for (int k = 3; k < 0x5f && ok; k++) ok = InRange(t[k], text, textN);
            if (!ok || memcmp(t[I_pushnil], pnil, sizeof(pnil))) continue;
            g_tab = t;
            Log("Lua API table at exe+0x%llX", (unsigned long long)((BYTE*)t - base));
            return true;
        }
    }
    Log("ERROR: Lua API table not found (game version not supported?) - mod inactive");
    return false;
}

static void Init() {
    LoadConfig();
    Log("Afterimage Difficulty %s - Enabled=%d DamageDealt=%g DamageTaken=%g HazardDamageTaken=%g Debug=%d",
        MOD_VERSION, g_enabled, g_dealt, g_taken, g_hazard, g_debug);
    if (!g_enabled) { Log("Enabled=0 in AfterimageDifficulty.ini - mod inactive"); return; }
    if (!FindTable()) return;
    memcpy(g_orig, g_tab, sizeof(g_orig));
    DWORD old;
    if (!VirtualProtect(&g_tab[I_gc], sizeof(void*), PAGE_READWRITE, &old)) {
        Log("ERROR: cannot unprotect the Lua API table - mod inactive");
        return;
    }
    InterlockedExchangePointer(&g_tab[I_gc], (void*)Hook_gc);
    Log("lua_gc hook installed");
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        InitializeCriticalSection(&g_logcs);
        InitializeCriticalSection(&g_injcs);
        GetModuleFileNameW(h, g_dir, MAX_PATH);
        wchar_t* s = wcsrchr(g_dir, L'\\');
        if (s) s[1] = 0;
        // Done synchronously (about 15 ms): the table is static data and the game creates its
        // Lua state long after the DLL import phase, so the hook is in place before first use.
        Init();
    }
    return TRUE;
}
