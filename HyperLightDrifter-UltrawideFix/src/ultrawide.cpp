// Hyper Light Drifter ultrawide logic.
//
// Display pipeline of the game (logged 2026-12-07, 3440x1440 fullscreen):
//   camera 480x270 (camera_set_view_size every frame in __view_set_internal, views created with
//   camera_create_view/room_set_viewport 480x270) -> application surface 480x270 (surface_resize,
//   application_surface_draw_enable(false)) -> ScreenSurfDraw draws it x4 into a 1920x1080 "screen
//   surface" -> RefreshScreenSurface draws that stretched to application_get_position() (the runner's
//   letterbox rect: 440,0,2560,1440). Helper surfaces are 480x270 / 1920x1080 as well.
// Hor+ = every 16:9 size of this chain gets the window's aspect (same height, wider); the runner's
// letterbox rect then covers the whole window by itself.
#include "ultrawide.h"
#include "gmrt.h"
#include "log.h"
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <string>
#include <cstring>
#include <map>
#include <vector>
#include <intrin.h>

static const double k169 = 16.0 / 9.0;

double g_T = k169;
bool g_active = false;
bool g_pillar = false;

HWND GameWindow() {
    static HWND h = nullptr;
    if (h && IsWindow(h)) return h;
    h = nullptr;
    DWORD pid = GetCurrentProcessId();
    HWND w = nullptr;
    while ((w = FindWindowExW(nullptr, w, L"YYGameMakerYY", nullptr)) != nullptr) {
        DWORD p = 0; GetWindowThreadProcessId(w, &p);
        if (p == pid) { h = w; break; }
    }
    return h;
}

static int g_fsReq = -1;            // last window_set_fullscreen() argument (-1 = not called yet)
static Hook* hSurfResize;

// Fullscreen requested: the monitor's aspect (the window may still be switching over).
// Windowed: the client area of the game window.
static double WindowAspect() {
    HWND w = GameWindow();
    if (!w) return k169;
    if (g_fsReq == 1) {
        MONITORINFO mi = { sizeof(mi) };
        if (GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mi)) {
            double mw = mi.rcMonitor.right - mi.rcMonitor.left, mh = mi.rcMonitor.bottom - mi.rcMonitor.top;
            if (mw > 0 && mh > 0) return mw / mh;
        }
    }
    RECT r;
    if (!GetClientRect(w, &r) || r.right <= 0 || r.bottom <= 0) return k169;
    return (double)r.right / r.bottom;
}

// Rooms no wider than the 16:9 view (intro logos, autosave notice, title, shops, vaults): the whole
// chain stays 16:9 there and the runner pillarboxes them. Level rooms (a <name>.lvl file in a region
// folder) report their width in SCREEN's roomWid; the others (title, intro) keep the data room's
// room_width, and roomWid keeps the last level's value there.
static bool g_roomIsLvl = true;   // unknown before the first room_goto: roomWid (intro is 480)
typedef bool (*TVarGetter)(void* self, int index, RValue* out);
static TVarGetter g_roomWGetter;
// Current room's width in game pixels (0 = unknown).
static double RoomWidth() {
    if (!g_roomIsLvl && g_roomWGetter) {
        RValue w = rv_real(0);
        g_roomWGetter(nullptr, (int)0x80000000, &w);
        return rv_is_number(w) && rv_num(w) > 0 ? rv_num(w) : 0;
    }
    static int id = -1;
    if (id < 0) id = VarId("roomWid");   // resolved by the runner at start-up
    RValue* v = id >= 0 ? GlobalVar(id) : nullptr;
    return v && rv_is_number(*v) && rv_num(*v) > 0 ? rv_num(*v) : 0;
}
static bool NarrowRoom() { double w = RoomWidth(); return w > 0 && w <= 481; }
// names (lower case) of the level files rm_*.lvl in the game's region folders
static std::map<std::string, int> g_lvlRooms;
static void ScanLevels() {
    char exe[MAX_PATH];
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    std::string dir(exe);
    dir = dir.substr(0, dir.find_last_of("\\/") + 1);
    WIN32_FIND_DATAA d, e;
    HANDLE h = FindFirstFileA((dir + "*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || d.cFileName[0] == '.') continue;
        HANDLE h2 = FindFirstFileA((dir + d.cFileName + "\\*.lvl").c_str(), &e);
        if (h2 == INVALID_HANDLE_VALUE) continue;
        do {
            std::string nm(e.cFileName);
            nm = nm.substr(0, nm.size() - 4);
            for (auto& c : nm) c = (char)tolower((unsigned char)c);
            g_lvlRooms[nm] = 1;
        } while (FindNextFileA(h2, &e));
        FindClose(h2);
    } while (FindNextFileA(h, &d));
    FindClose(h);
    LogLine("level files: %u", (unsigned)g_lvlRooms.size());
}
static void UpdateAspect() {
    double t = WindowAspect();
    // Rooms between 16:9 and the wide view (arenas, vaults, challenge rooms 481-644 px): the view is
    // only as wide as the room, the runner pillarboxes the rest.
    double rw = RoomWidth();
    bool narrow = rw > 0 && rw <= 481;
    if (rw > 481 && rw / 270.0 < t) t = rw / 270.0;
    bool act = g_cfg.enabled && t > k169 + 0.02 && !narrow;
    static int lastState = -1;   // 0 inactive, 1 ultrawide, 2 narrow room
    static double lastT = 0;
    int state = act ? 1 : narrow ? 2 : 0;
    if (state != lastState || (act && fabs(t - lastT) > 1e-6)) { lastState = state; lastT = t; LogLine("aspect %.4f (room %g) -> %s", t, rw, act ? "ultrawide" : narrow ? "16:9 (narrow room)" : "inactive (16:9 or narrower)"); }
    g_T = act ? t : k169;
    g_active = act;
}

static bool Is169(double w, double h) { return h > 0 && fabs(w / h - k169) < 0.01; }
// Width for a 16:9 size of the display chain (other shapes unchanged).
double WideW(double w, double h) {
    if (!g_active || !Is169(w, h)) return w;
    return floor(h * g_T + 0.5);
}
// Width of the wide game view in game pixels (645 at 3440x1440), 480 when inactive.
double ViewW() { return WideW(480, 270); }

// The game creates every room's view port at start-up, while its window is still 960x540 (the
// switch to fullscreen comes later) - so keep the current room's port 0 at the wide size here.
static Hook *hGetWport, *hGetHport, *hSetWport;
static void ViewportTick() {
    if (!hGetWport->orig || !hGetHport->orig || !hSetWport->orig) return;
    double w = rv_num(CallBuiltin(hGetWport, { 0 })), h = rv_num(CallBuiltin(hGetHport, { 0 }));
    double want = g_active ? WideW(h * k169, h) : h * k169;
    bool ours = Is169(w, h) || w > h * k169 + 1;   // a 16:9 port or one we widened before
    if (h >= 270 && ours && fabs(w - want) > 0.5) {
        CallBuiltin(hSetWport, { 0, want });
        LogLine("view port 0 %gx%g -> %gx%g", w, h, want, h);
    }
}

// Game size globals (width, height) the game derives its surfaces and layout from:
// vw/vh = view 480x270, app_back_buffer_w/h = screen/back surfaces 1920x1080.
struct WidePair { const char* w; const char* h; int iw = -1, ih = -1; unsigned sets = 0; };
static WidePair g_pairs[] = { { "vw", "vh" }, { "app_back_buffer_w", "app_back_buffer_h" } };
static void WidenPair(WidePair& p) {
    if (p.iw < 0 || p.ih < 0) return;
    RValue* w = GlobalVar(p.iw);
    RValue* h = GlobalVar(p.ih);
    if (!w || !h || !rv_is_number(*w) || !rv_is_number(*h)) return;
    double cur = rv_num(*w), hh = rv_num(*h);
    double want = g_active ? WideW(hh * k169, hh) : hh * k169;
    bool ours = Is169(cur, hh) || cur > hh * k169 + 1;
    if (hh >= 200 && ours && fabs(cur - want) > 0.5) {
        if (++p.sets <= 3 || p.sets % 3600 == 0) LogLine("global %s %g -> %g (%s %g) #%u", p.w, cur, want, p.h, hh, p.sets);
        rv_set_real(*w, want);
    }
}
static const char* kProbe[] = { "vw", "vh", "appW", "appH", "appScale", "app_back_buffer_w", "app_back_buffer_h", "guiW", "guiH", "guiRatio", "WView_0", "HView_0", "vscale", "maxvscale", "roomWid", "roomHei" };
static void ProbeVars(const char* when) {
    std::string s;
    for (const char* n : kProbe) {
        RValue* v = GlobalVar(VarId(n));
        char b[64];
        snprintf(b, sizeof b, " %s=%s", n, v ? FormatRV(*v).c_str() : "null");
        s += b;
    }
    LogLine("globals (%s):%s", when, s.c_str());
}
static void VarsTick() {
    static int frames = 0;
    frames++;
    if (frames == 300 || frames == 1200) ProbeVars(frames == 300 ? "frame 300" : "frame 1200");
    for (auto& p : g_pairs) WidenPair(p);
}

// Built-in variable application_surface: read it each time (its id changes after start-up).
static TVarGetter g_appSurfGetter;
static const int* g_appSurfId;   // older runner: the id is a plain int global, returned as a real
static void FindAppSurface() {
    uint8_t* f = FindVarGetter("application_surface");
    // mov dword [r8+0Ch],VALUE_REF; mov rcx,imm64; mov eax,[rip+id]; or rax,rcx; mov [r8],rax
    static const uint8_t sig[] = { 0x41, 0xC7, 0x40, 0x0C, 0x0F, 0, 0, 0, 0x48, 0xB9 };
    static const uint8_t tail[] = { 0x48, 0x0B, 0xC1, 0x49, 0x89, 0x00 };
    if (f && memcmp(f, sig, sizeof sig) == 0 && f[0x12] == 0x8B && f[0x13] == 0x05 && memcmp(f + 0x18, tail, sizeof tail) == 0)
        g_appSurfGetter = (TVarGetter)f;
    else if (f && f[0] == 0x41 && f[1] == 0xC7 && f[2] == 0x40 && f[3] == 0x0C && *(uint32_t*)(f + 4) == 0 &&
             f[8] == 0xB0 && f[9] == 0x01 && f[10] == 0x66 && f[11] == 0x0F && f[12] == 0x6E && f[13] == 0x05 &&
             g_mod.InData((uintptr_t)(f + 0x12 + *(int32_t*)(f + 0x0E)))) {
        // mov dword [r8+0Ch],VALUE_REAL; mov al,1; movd xmm0,[rip+id]; cvtdq2pd xmm0,xmm0; movsd [r8],xmm0; ret
        g_appSurfId = (const int*)(f + 0x12 + *(int32_t*)(f + 0x0E));
    } else {
        char hex[100] = "";
        if (f) for (int i = 0; i < 30; i++) sprintf(hex + i * 3, "%02X ", f[i]);
        LogLine("NOT found: application_surface getter (%s)", f ? hex : "no registration");
    }
}
static bool CurrentAppSurface(RValue* out) {
    if (g_appSurfId) { *out = rv_real(*g_appSurfId); return *g_appSurfId >= 0; }
    if (!g_appSurfGetter) return false;
    *out = rv_real(0);
    g_appSurfGetter(nullptr, (int)0x80000000, out);
    return rv_kind(*out) == VALUE_REF || rv_is_number(*out);
}

static Hook *hSurfW, *hSurfH, *hSurfExists;
static double SurfDim(Hook* h, const RValue& s) {
    if (!h || !h->orig) return -1;
    RValue res = rv_real(0);
    RValue a[1] = { s };
    h->orig(&res, nullptr, nullptr, 1, a);
    return rv_is_number(res) ? rv_num(res) : -1;
}

// The application surface: 16:9 -> wide while active (and back when inactive).
static void AppSurfaceTick() {
    RValue s;
    if (!CurrentAppSurface(&s)) return;
    double w = SurfDim(hSurfW, s), h = SurfDim(hSurfH, s);
    if (w <= 0 || h <= 0) return;
    double want = g_active ? WideW(h * k169, h) : h * k169;
    bool ours = Is169(w, h) || w > h * k169 + 1;
    if (!ours || fabs(w - want) < 0.5) return;
    static double lastW = -1;
    if (lastW == want) return;   // asked already, the runner resizes at the next frame
    lastW = want;
    RValue res = rv_real(0);
    RValue a[3] = { s, rv_real(want), rv_real(h) };
    hSurfResize->orig(&res, nullptr, nullptr, 3, a);
    LogLine("application surface %gx%g -> %gx%g", w, h, want, h);
}

// app_back_buffer_w is recomputed (1920) every frame by SCREEN's Draw Begin: widen it again right
// after that event and before the scripts that size/validate the back surfaces with it.
// LLVM-built gml prologue: push rbp; push r15..r12; push rsi; push rdi; push rbx; sub rsp,imm32 (19 bytes).
static const char kGmlPrologue[] = "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC ?? ?? 00 00";
typedef void (*FnEvent)(void* self, void* other);
typedef RValue* (*FnScript)(void* self, void* other, RValue* res, int argc, RValue** args);
static FnEvent oDraw72, oDraw75;
static FnScript oSwitchBack, oRefreshBack;
static void WidenBackBuffer() { WidenPair(g_pairs[1]); }
// Pre-Draw also ticks (before the frame draws): rooms without camera_set_view_size calls (title after
// a game) still switch between 16:9 and wide
void UwTick();
static void DebugRoomKeys();
static void D_Draw72(void* s, void* o) { UwTick(); if (g_cfg.debug) DebugRoomKeys(); oDraw72(s, o); WidenBackBuffer(); }
static void D_Draw75(void* s, void* o) { oDraw75(s, o); WidenBackBuffer(); }
static RValue* D_SwitchBack(void* s, void* o, RValue* r, int n, RValue** a) { WidenBackBuffer(); return oSwitchBack(s, o, r, n, a); }
static RValue* D_RefreshBack(void* s, void* o, RValue* r, int n, RValue** a) { WidenBackBuffer(); return oRefreshBack(s, o, r, n, a); }
// ValidateSurface(surface, w, h): (re)creates a surface when its size differs - make 16:9 sizes
// wide here, so surfaces made inside the event that computes their size are wide from the start.
static FnScript oValidate;
extern int g_distortFull;
// DistortionSetup (screen glitch): builds a full-width distortion map (per pixel: source x = r + 256*g,
// shd_DistortScreen) from row strips (draw_surface_part from a sub-surface), but only the first 480
// columns get valid values -> a garbage band at the right while the glitch shows. After each strip
// the columns from 480 on get the identity map (colour = x: no shift, no tint) for the strip's rows.
// (Making the whole map 480 wide and stretching it squeezed the picture: do not retry.)
bool g_inDistort = false;
static int g_distortLogs = 0;
int g_distortFull = 0;   // debug: DistortionSetup calls left to log in full (every builtin call)
static FnScript oDistort;
static RValue* D_Distort(void* s, void* o, RValue* r, int n, RValue** a) {
    if (!g_cfg.distortFix) return oDistort(s, o, r, n, a);
    g_inDistort = true;
    static int calls = 0;
    if (g_cfg.debug && (++calls == 20 || calls == 21 || calls == 300)) { g_distortFull = 1; LogLine("--- DistortionSetup call %d", calls); } else g_distortFull = 0;
    RValue* res = oDistort(s, o, r, n, a);
    g_inDistort = false;
    return res;
}
// ScreenSurfDraw draws the application surface into the screen surface shifted left by the camera's
// subpixel remainder (camXRemainder x scale): at 16:9 the uncovered right strip is black, on the wide
// screen surface it shows garbage -> the right edge flickers while the camera scrolls (user 12-09).
bool g_inScreenDraw = false;
static FnScript oScreenDraw;
static RValue* D_ScreenDraw(void* s, void* o, RValue* r, int n, RValue** a) {
    g_inScreenDraw = true;
    RValue* res = oScreenDraw(s, o, r, n, a);
    g_inScreenDraw = false;
    return res;
}
static RValue* D_Validate(void* s, void* o, RValue* r, int n, RValue** a) {
    static unsigned calls = 0;
    calls++;
    if (n >= 3 && a && a[1] && a[2] && rv_is_number(*a[1]) && rv_is_number(*a[2])) {
        double w = rv_num(*a[1]), h = rv_num(*a[2]);
        double nw = h >= 270 ? WideW(w, h) : w;
        static std::map<std::pair<double, double>, int> seen;
        if ((calls <= 12 && g_cfg.logCalls) || (g_cfg.debug && ((seen.size() < 40 && !seen.count({ w, h })) || (g_inDistort && g_distortFull)))) {
            seen[{ w, h }] = 1;
            LogLine("ValidateSurface(%s, %g, %g)%s%s", FormatRV(*a[0]).c_str(), w, h, nw != w ? " -> wide" : "", g_inDistort ? " (distortion)" : "");
        }
        if (nw != w) {
            RValue w2 = rv_real(nw);
            RValue* args[8];
            for (int i = 0; i < n && i < 8; i++) args[i] = a[i];
            args[1] = &w2;
            return oValidate(s, o, r, n, args);
        }
    }
    return oValidate(s, o, r, n, a);
}

// Big frames: the pushes, then mov eax,size; call __chkstk; sub rsp,rax (17 bytes stolen).
static const char kGmlPrologueBig[] = "55 41 57 41 56 41 55 41 54 56 57 53 B8 ?? ?? ?? ??";
static void HookGml(const char* name, void* detour, void** orig) {
    uint8_t* f = (uint8_t*)GmlFuncAddr(name);
    bool big = f && f[12] == 0xB8;
    *orig = InlineHook(f, big ? kGmlPrologueBig : kGmlPrologue, big ? 17 : 19, detour, name);
}

static void ResizeEarlySurfaces();
static void Tick() {
    UpdateAspect();
    VarsTick();
    ViewportTick();
    AppSurfaceTick();
    ResizeEarlySurfaces();
    GuiApply();
}

void UwTick() {
    static long long last = 0;
    long long now = QpcNow();
    if (last && QpcMs(now - last) < 4.0) return;
    last = now;
    Tick();
    ConfigPoll();
    if (g_cfg.debug) GuiDebugKeys();
}

// Widen args[iw] when args[iw] x args[ih] is a 16:9 size (h >= minH).
static void WidenArgs(const char* what, int argc, RValue* args, int iw, int ih, double minH, bool log) {
    if (argc <= iw || argc <= ih || !rv_is_number(args[iw]) || !rv_is_number(args[ih])) return;
    double w = rv_num(args[iw]), h = rv_num(args[ih]);
    if (h < minH) return;
    double nw = WideW(w, h);
    if (nw != w) {
        if (log) LogLine("%s %gx%g -> %gx%g", what, w, h, nw, h);
        rv_set_real(args[iw], nw);
    }
}

static Hook *hCamViewSize, *hCamCreateView, *hRoomViewport, *hSurfCreate, *hSetFullscreen;

// camera_set_view_size(cam, w, h) - __view_set_internal, every frame
static void H_CamViewSize(RValue* r, void* self, void* other, int argc, RValue* args) {
    UwTick();
    WidenArgs("camera_set_view_size", argc, args, 1, 2, 1, false);
    CallOrig(hCamViewSize, r, self, other, argc, args);
}
// camera_create_view(x, y, w, h, ...)
static void H_CamCreateView(RValue* r, void* self, void* other, int argc, RValue* args) {
    UpdateAspect();
    WidenArgs("camera_create_view", argc, args, 2, 3, 1, false);
    CallOrig(hCamCreateView, r, self, other, argc, args);
}
// room_set_viewport(room, vind, vis, x, y, w, h)
static void H_RoomViewport(RValue* r, void* self, void* other, int argc, RValue* args) {
    UpdateAspect();
    WidenArgs("room_set_viewport", argc, args, 5, 6, 1, false);
    CallOrig(hRoomViewport, r, self, other, argc, args);
}
// surface_resize(id, w, h) - the application surface (SCREEN Create / Step_2)
static void H_SurfResize(RValue* r, void* self, void* other, int argc, RValue* args) {
    UpdateAspect();
    WidenArgs("surface_resize", argc, args, 1, 2, 270, true);
    CallOrig(hSurfResize, r, self, other, argc, args);
}
// 16:9 surfaces (>= 270 high) made while the window was still 16:9 (start-up runs windowed
// 960x540 before the switch to fullscreen): resized when ultrawide becomes active.
static std::map<int, double> g_169Surfs;   // id -> height
static Hook* hSurfFree;
static void ResizeEarlySurfaces() {
    if (!g_active || g_169Surfs.empty()) return;
    for (auto it = g_169Surfs.begin(); it != g_169Surfs.end();) {
        RValue s = rv_real(it->first);
        double w = SurfDim(hSurfW, s), h = SurfDim(hSurfH, s);
        if (w > 0 && h > 0 && Is169(w, h)) {
            RValue res = rv_real(0);
            RValue a[3] = { s, rv_real(WideW(w, h)), rv_real(h) };
            hSurfResize->orig(&res, nullptr, nullptr, 3, a);
            LogLine("early surface %d %gx%g -> %gx%g", it->first, w, h, WideW(w, h), h);
        }
        it = g_169Surfs.erase(it);
    }
}
static void H_SurfFree(RValue* r, void* self, void* other, int argc, RValue* args) {
    if (argc >= 1 && rv_is_number(args[0])) g_169Surfs.erase((int)rv_num(args[0]));
    CallOrig(hSurfFree, r, self, other, argc, args);
}

// surface_create(w, h) - screen/back surfaces 480x270 and 1920x1080
static void H_SurfCreate(RValue* r, void* self, void* other, int argc, RValue* args) {
    UpdateAspect();
    // 16:9 surfaces >= 270 high (with vw/app_back_buffer_w widened the game's own checks agree)
    WidenArgs("surface_create", argc, args, 0, 1, 270, true);
    CallOrig(hSurfCreate, r, self, other, argc, args);
    if (!g_active && argc >= 2 && rv_is_number(args[0]) && rv_is_number(args[1]) && rv_num(args[1]) >= 270 &&
        Is169(rv_num(args[0]), rv_num(args[1])) && rv_is_number(*r))
        g_169Surfs[(int)rv_num(*r)] = rv_num(args[1]);
}
// window_set_fullscreen(full)
static void H_SetFullscreen(RValue* r, void* self, void* other, int argc, RValue* args) {
    if (argc >= 1 && rv_is_number(args[0])) g_fsReq = rv_num(args[0]) != 0 ? 1 : 0;
    CallOrig(hSetFullscreen, r, self, other, argc, args);
    UpdateAspect();
}

// room_goto(room): log the target room's name (test scripts wait for these lines).
static Hook* hRoomGoto;
static Hook* hRoomGetName;
static void H_RoomGoto(RValue* r, void* self, void* other, int argc, RValue* args) {
    if (argc >= 1 && hRoomGetName->orig) {
        RValue n = rv_real(0);
        hRoomGetName->orig(&n, self, other, 1, args);
        std::string nm = FormatRV(n);
        if (nm.size() >= 2 && nm.front() == '"') nm = nm.substr(1, nm.size() - 2);
        for (auto& c : nm) c = (char)tolower((unsigned char)c);
        g_roomIsLvl = g_lvlRooms.empty() || g_lvlRooms.count(nm) > 0;
        LogLine("room -> %s%s", FormatRV(n).c_str(), g_roomIsLvl ? "" : " (no level file: data room size)");
    }
    CallOrig(hRoomGoto, r, self, other, argc, args);
}

// Debug: F7 / F8 = previous / next room of the test list ([Debug] Rooms=a,b,c or the default).
static int RoomIndex(const std::string& name) {
    if (!hRoomGetName->orig) return -1;
    TRoutine fExists = FindBuiltin("room_exists");
    if (!fExists) return -1;
    for (int i = 0; i < 2000; i++) {
        RValue a = rv_real(i), r = rv_real(0);
        fExists(&r, nullptr, nullptr, 1, &a);
        if (!rv_is_number(r) || rv_num(r) == 0) break;
        r = rv_real(0);
        hRoomGetName->orig(&r, nullptr, nullptr, 1, &a);
        if (rv_kind(r) == VALUE_STRING && r.rstr && r.rstr->str && !_stricmp(r.rstr->str, name.c_str())) return i;
    }
    return -1;
}
static void DebugRoomKeys() {
    {   // F9: force the camera's subpixel remainder (camXRemainder) - test of the screen edges
        static bool was9 = false; static int mode = 0; static const double vals[] = { 0, 0.5, -0.5, 0.95 };
        bool d9 = (GetAsyncKeyState(VK_F9) & 0x8000) != 0;
        if (d9 && !was9) { mode = (mode + 1) % 4; LogLine("F9: camXRemainder forced %s %g", mode ? "on" : "off", vals[mode]); }
        was9 = d9;
        static int vr = -2; if (vr == -2) vr = VarId("camXRemainder");
        if (mode && vr >= 0) if (RValue* v = GlobalVar(vr)) if (rv_is_number(*v)) rv_set_real(*v, vals[mode]);
    }
    static bool d7 = false, d8 = false;
    static int cur = -1;
    bool k7 = (GetAsyncKeyState(VK_F7) & 0x8000) != 0, k8 = (GetAsyncKeyState(VK_F8) & 0x8000) != 0;
    int step = (k7 && !d7) ? -1 : (k8 && !d8) ? 1 : 0;
    d7 = k7; d8 = k8;
    if (!step || !hRoomGoto->orig) return;
    static std::vector<std::string> list;
    if (list.empty()) {
        std::string v = IniDebugString(L"Rooms");
        if (v.empty()) v = "rm_S_BulletBaker,rm_S_CountAculard,rm_CArena,rm_NX_JerkPope,rm_C_DrifterWorkshop,"
                           "rm_EA_DockFightLab,rm_NC_CrushArena,rm_IN_HalucinationDeath,rm_IN_01_brokenshallows,rm_WC_BigMeadow";
        size_t p = 0;
        while (p <= v.size()) { size_t q = v.find(',', p); if (q == std::string::npos) q = v.size(); if (q > p) list.push_back(v.substr(p, q - p)); p = q + 1; }
    }
    const int n = (int)list.size();
    cur = ((cur + step) % n + n) % n;
    int idx = RoomIndex(list[cur]);
    if (idx < 0) { LogLine("debug: no room %s", list[cur].c_str()); return; }
    RValue r = rv_real(0), a = rv_real(idx);
    H_RoomGoto(&r, GlobalInstance(), GlobalInstance(), 1, &a);
    LogLine("debug: room_goto %s (%d) [%d/%d]", list[cur].c_str(), idx, cur + 1, n);
}

// ---------------------------------------------------------------------------------------
// GUI. The GUI layer is the application surface's size (display_set_gui_maximise(1,1,0,0)), so it
// is 645x270 while ultrawide; SCREEN's Draw GUI draws the whole HUD, pause menu, map and
// inventory, laid out for 480x270 (fixed coordinates or guiW), into the GUI overlay surface. During
// that event the game sees a 480 wide GUI (guiW, display_get_gui_width); each draw into the overlay
// is moved right by the margin (GuiDxAt: HUD parts by the Hud setting), fills over the whole 480
// width (dimmers, vignette) are widened to the whole surface.
static int g_inGui = 0;
static double g_guiOff = 0;   // margin (GUI units) while SCREEN Draw GUI runs ultrawide
static int g_vGuiW = -1;
static FnEvent oDraw64;
static bool g_menuOpen = false;   // SCREEN: pause menu / inventory / map shown, or no char (this frame)
static int g_charFrames = 0;      // char Step events since the last SCREEN Draw GUI
static double g_reticleSpr = -1;  // char's reticleSprite (drawn at the mouse: never a HUD offset)
// [Debug] F10: dump the draws into the GUI overlay during the next frame.
static int g_dump = 0;
#define DUMP(...) do { if (g_dump > 0 && IntoGuiSurf()) LogLine(__VA_ARGS__); } while (0)
static inline bool IntoGuiSurf();
static bool MenuOpen(void* screen) {
    static int ids[5] = { -2 };
    static const char* names[5] = { "pauseMenuShow", "pauseMenuShowCounter", "inventoryShow", "inventoryShowCounter", "fullWorldMap" };
    if (ids[0] == -2) for (int i = 0; i < 5; i++) ids[i] = VarId(names[i]);
    for (int i = 0; i < 5; i++) {
        if (ids[i] < 0) continue;
        RValue* v = InstVar(screen, ids[i]);
        if (v && rv_is_number(*v) && rv_num(*v) != 0) return true;
    }
    return false;
}
// A Draw GUI event run with guiW (and display_get_gui_width) = 480 while ultrawide.
static int g_inMenuGui = 0;   // inside a menu object's Draw GUI
static void GuiEvent(FnEvent orig, void* s, void* o, bool menu) {
    double off = g_active && !g_pillar ? (ViewW() - 480) / 2 : 0;
    if (off <= 0) { orig(s, o); return; }
    double saved = -1;
    if (RValue* gw = GlobalVar(g_vGuiW)) if (rv_is_number(*gw)) { saved = rv_num(*gw); rv_set_real(*gw, 480); }
    // guiRatio (GUI width / 480, scales the menus' hologram frames) reads 1 like at 16:9
    static int vRatio = -2;
    if (vRatio == -2) vRatio = VarId("guiRatio");
    double savedR = -1;
    if (vRatio >= 0) if (RValue* v = GlobalVar(vRatio)) if (rv_is_number(*v) && fabs(rv_num(*v) * 480 - ViewW()) < 1) { savedR = rv_num(*v); rv_set_real(*v, 1); }
    double keepOff = g_guiOff;
    g_guiOff = off;
    g_inGui++;
    // menus centre texts on WView_0 / 2 (quit confirmation): they see the 16:9 view width
    static int vW = -1;
    if (vW < 0) vW = VarId("WView_0");
    double savedV = -1;
    if (menu && vW >= 0) if (RValue* v = GlobalVar(vW)) if (rv_is_number(*v)) { savedV = rv_num(*v); rv_set_real(*v, savedV * 480 / ViewW()); }
    // world-anchored GUI (tutorial pop-ups, prompts, bubbles, enemy bars) is x - XView_0: move the
    // view origin left by the margin so it lands in the same layout frame as the rest of the GUI
    static int vX = -1;
    if (vX < 0) vX = VarId("XView_0");
    double savedX = 0, wv = 0;
    bool xMoved = false;
    if (vX >= 0 && vW >= 0) if (RValue* x = GlobalVar(vX)) if (RValue* w = GlobalVar(vW)) if (rv_is_number(*x) && rv_is_number(*w)) {
        savedX = rv_num(*x); wv = savedV > 0 ? savedV : rv_num(*w);
        rv_set_real(*x, savedX + off * wv / ViewW());
        xMoved = true;
    }
    if (menu) g_inMenuGui++;
    orig(s, o);
    if (xMoved) if (RValue* x = GlobalVar(vX)) rv_set_real(*x, savedX);
    if (menu) g_inMenuGui--;
    if (savedV > 0) if (RValue* v = GlobalVar(vW)) rv_set_real(*v, savedV);
    g_inGui--;
    g_guiOff = keepOff;
    if (savedR > 0) if (RValue* v = GlobalVar(vRatio)) rv_set_real(*v, savedR);
    if (saved > 0) if (RValue* gw = GlobalVar(g_vGuiW)) rv_set_real(*gw, saved);
}
static void D_Draw64(void* s, void* o) {
    if (g_dump > 0 && --g_dump == 0) LogLine("--- dump end");
    if (g_cfg.debug) {
        static bool was = false;
        bool down = (GetAsyncKeyState(VK_F10) & 0x8000) != 0;
        if (down && !was) {
            g_dump = 2;
            LogLine("--- dump of GUI overlay draws (menu %d, hud %s)", (int)g_menuOpen, HudModeName());
            static const char* sv[] = { "mouseDir", "oldMouseXD", "oldMouseYD", "vMouseX", "vMouseY" };
            static const char* gv[] = { "guiRatio", "WView_0", "XView_0", "YView_0", "appScale", "vw", "camx", "camy" };
            std::string t;
            for (auto n : sv) { int id = VarId(n); RValue* v = id >= 0 ? InstVar(s, id) : nullptr; t += std::string(" ") + n + "=" + (v ? FormatRV(*v) : "?"); }
            for (auto n : gv) { int id = VarId(n); RValue* v = id >= 0 ? GlobalVar(id) : nullptr; t += std::string(" ") + n + "=" + (v ? FormatRV(*v) : "?"); }
            POINT p; GetCursorPos(&p);
            LogLine("  aim:%s cursor %ld,%ld", t.c_str(), p.x, p.y);
        }
        was = down;
    }
    bool menu = MenuOpen(s) || g_charFrames == 0;
    g_charFrames = 0;
    if (menu != g_menuOpen && g_cfg.logCalls) LogLine("GUI: menu %s", menu ? "open" : "closed");
    g_menuOpen = menu;
    GuiEvent(oDraw64, s, o, false);
}
// Draw GUI of the menu objects: laid out on the 480 GUI as well, always centred.
static FnEvent oMenusDraw64, oCreditsDraw64, oTabletDraw64;
static void D_MenusDraw64(void* s, void* o) { GuiEvent(oMenusDraw64, s, o, true); }
static void D_CreditsDraw64(void* s, void* o) { GuiEvent(oCreditsDraw64, s, o, true); }
static void D_TabletDraw64(void* s, void* o) { GuiEvent(oTabletDraw64, s, o, true); }

// surface_get_width: the menus scale their art by the application surface's width / 480 - inside a
// menu's Draw GUI a GUI-sized surface (ViewW x 270) reads as 480 wide.
static void H_SurfW(RValue* r, void* self, void* other, int argc, RValue* args) {
    CallOrig(hSurfW, r, self, other, argc, args);
    if (g_inMenuGui && argc >= 1 && rv_is_number(*r) && fabs(rv_num(*r) - ViewW()) < 1 && fabs(SurfDim(hSurfH, args[0]) - 270) < 1)
        *r = rv_real(480);
    if (g_dump > 0) LogLine("  surface_get_width(%s) -> %s (menu %d)", FormatArgs(argc, args).c_str(), FormatRV(*r).c_str(), g_inMenuGui);
}

// Render targets. The runner's internal SetTarget (used by surface_set_target's fast path and its
// table entry) and its pop (called directly by gml code for surface_reset_target). A stack of
// target ids is kept here: draws while the GUI overlay surface is on top are moved (GuiDx).
typedef bool (*FnSetTarget)(int zero, int id);
typedef uint64_t (*FnPop)(uint64_t a, uint64_t b, uint64_t c, uint64_t d);
static FnSetTarget oSetTarget;
static FnPop oPopTarget;
static int g_tstack[64];
static int g_tdepth = 0;
static bool IsGuiSurface(int id) {
    RValue sv = rv_real(id);
    double w = SurfDim(hSurfW, sv), h = SurfDim(hSurfH, sv);
    return h > 0 && fabs(w - ViewW()) < 1 && fabs(h - 270) < 1;
}
static bool D_SetTarget(int zero, int id) {
    bool ok = oSetTarget(zero, id);
    if (ok) { if (g_tdepth < 64) g_tstack[g_tdepth] = id; g_tdepth++; }
    return ok;
}
static uint64_t D_PopTarget(uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
    uint64_t r = oPopTarget(a, b, c, d);
    if (g_tdepth > 0) g_tdepth--;
    return r;
}

// Detour through a 5-byte jmp to a stub near the exe (for functions whose first 14 bytes are not
// all position-independent). The stub: abs jmp detour; stolen bytes; abs jmp back.
static void* HookNear(uint8_t* at, const uint8_t* sig, size_t steal, void* detour, const char* what) {
    if (!at || memcmp(at, sig, steal) != 0) { LogLine("NOT hooked: %s (bytes differ)", what); return nullptr; }
    uint8_t* stub = AllocNearExe(64);
    if (!stub) { LogLine("NOT hooked: %s (no memory near the exe)", what); return nullptr; }
    static const uint8_t jmpAbs[6] = { 0xFF, 0x25, 0, 0, 0, 0 };
    memcpy(stub, jmpAbs, 6); memcpy(stub + 6, &detour, 8);
    uint8_t* tr = stub + 16;
    memcpy(tr, at, steal);
    uint8_t* back = at + steal;
    memcpy(tr + steal, jmpAbs, 6); memcpy(tr + steal + 6, &back, 8);
    uint8_t patch[16];
    patch[0] = 0xE9;
    *(int32_t*)(patch + 1) = (int32_t)(stub - (at + 5));
    for (size_t i = 5; i < steal; i++) patch[i] = 0x90;
    WriteGameCode(at, patch, steal);
    return tr;
}


// Draws into the GUI overlay surface (ViewW x 270, the GUI's 480 layout drawn at its left): moved
// right by the margin; fills over the whole 480 layout width cover the whole surface instead.
static int g_guiSurf = -1;   // id of the GUI overlay surface (seen at its composite)
static inline bool IntoGuiSurf() {
    return g_guiSurf >= 0 && g_tdepth > 0 && g_tdepth <= 64 && g_tstack[g_tdepth - 1] == g_guiSurf && g_active && !g_pillar && ViewW() > 481;
}
static inline bool GuiFullWidth(double l, double r) { return IntoGuiSurf() && l <= 1 && r >= 479; }
// x offset for a draw into the overlay: the 480 wide layout moves to the centre of the wide surface
static inline double GuiDx() { return IntoGuiSurf() ? (ViewW() - 480) / 2 : 0; }
// Hud: the HUD (drawn while no menu is open, top band y < 48) - parts in the left third of the
// layout move left, in the right third right, by Hud's share of the margin (limited by HudAspect); the middle stays.
static double GuiDxAt(double x, double y) {
    if (!IntoGuiSurf()) return 0;
    double m = (ViewW() - 480) / 2;
    if (g_menuOpen || g_inMenuGui || g_cfg.hudPos <= 0) return m;
    double out = m;
    if (g_cfg.hudAspect > 0) { double a = (270 * g_cfg.hudAspect - 480) / 2; out = a < 0 ? 0 : a < m ? a : m; }
    out *= g_cfg.hudPos > 1 ? 1 : g_cfg.hudPos;
    if (y >= 48) return m;   // the HUD is the top band; tutorial pop-ups, prompts stay centred
    return x < 160 ? m - out : x > 320 ? m + out : m;
}
static inline double SprDx(int spr, double x, double y) { return spr == (int)g_reticleSpr && g_reticleSpr >= 0 ? GuiDx() : GuiDxAt(x, y); }
typedef void (*FnRect)(float x1, float y1, float x2, float y2, bool outline);
static FnRect oRect;
static void D_Rect(float x1, float y1, float x2, float y2, bool outline) {
    float l = x1 < x2 ? x1 : x2, r = x1 < x2 ? x2 : x1;
    if (!outline && GuiFullWidth(l, r)) {
        float L = -2, R = (float)ViewW() + 2;
        if (x1 <= x2) { x1 = L; x2 = R; } else { x2 = L; x1 = R; }
    } else if (double dx = GuiDxAt(l, y1 < y2 ? y1 : y2)) {
        x1 += (float)dx; x2 += (float)dx;
    }
    DUMP("  rect %g,%g %g,%g%s (in %d menu %d)", x1, y1, x2, y2, outline ? " outline" : "", g_inGui, g_inMenuGui);
    oRect(x1, y1, x2, y2, outline);
}
static TRoutine fSprW, fSprXo;
struct SprWX { double w, xo; };
static SprWX SprInfo(int spr) {
    static std::map<int, SprWX> cache;
    auto it = cache.find(spr);
    if (it != cache.end()) return it->second;
    SprWX v = { 0, 0 };
    if (fSprW && fSprXo) {
        RValue a = rv_real(spr), r = rv_real(0);
        fSprW(&r, nullptr, nullptr, 1, &a); v.w = rv_is_number(r) ? rv_num(r) : 0;
        r = rv_real(0);
        fSprXo(&r, nullptr, nullptr, 1, &a); v.xo = rv_is_number(r) ? rv_num(r) : 0;
    }
    cache[spr] = v;
    return v;
}
typedef void (*FnSprExt)(void* self, int spr, float sub, float x, float y, float xs, float ys, float rot, int col, float alpha);
static FnSprExt oSprExt;
static void D_SprExt(void* self, int spr, float sub, float x, float y, float xs, float ys, float rot, int col, float alpha) {
    if (rot == 0 && IntoGuiSurf()) {
        SprWX si = SprInfo(spr);
        double x0 = x - si.xo * xs, x1 = x0 + si.w * xs;
        double l = x0 < x1 ? x0 : x1, r = x0 < x1 ? x1 : x0;
        // a small sprite stretched over the layout = a fill; a 480 wide one = a full-screen image
        if (si.w > 0 && (si.w <= 64 || si.w >= 470) && GuiFullWidth(l, r)) {
            double L = -2, R = ViewW() + 2, k = (R - L) / (r - l);
            x = (float)(L + (x - l) * k);
            xs = (float)(xs * k);
        } else if (l <= 1 && r <= 2) {
            // a 1 px edge column at the 16:9 left edge stays at the screen's left edge - except the
            // game's full-height black frame column (sprite 4, x 0, 1x270): its right twin ends up
            // past the wide screen, so on the wide screen the left one is dropped too (user 12-09)
            if (g_active && ys >= 269) return;
        } else if (l >= 478 && r <= 481) {
            x += (float)(ViewW() - 480);   // and one at the right edge moves to the screen's right edge
        } else {
            x += (float)SprDx(spr, l, y);
        }
    } else if (rot != 0) {
        x += (float)SprDx(spr, x, y);
    }
    DUMP("  sprite_ext %d at %g,%g scale %g,%g rot %g (in %d menu %d)", spr, x, y, xs, ys, rot, g_inGui, g_inMenuGui);
    oSprExt(self, spr, sub, x, y, xs, ys, rot, col, alpha);
}
typedef void (*FnSpr)(void* self, int spr, float sub, float x, float y);
static FnSpr oSpr;
static void D_Spr(void* self, int spr, float sub, float x, float y) {
    x += (float)SprDx(spr, x, y);
    DUMP("  sprite %d at %g,%g (in %d menu %d)", spr, x, y, g_inGui, g_inMenuGui);
    oSpr(self, spr, sub, x, y);
}
typedef void (*FnSprPart)(void* self, int spr, int sub, float left, float top, float w, float h, float x, float y);
static FnSprPart oSprPart;
static void D_SprPart(void* self, int spr, int sub, float left, float top, float w, float h, float x, float y) {
    x += (float)SprDx(spr, x, y);
    DUMP("  sprite_part %d %gx%g at %g,%g (in %d menu %d)", spr, w, h, x, y, g_inGui, g_inMenuGui);
    oSprPart(self, spr, sub, left, top, w, h, x, y);
}

// view_wview / view_xview (GMS1.4 compat __view_get) inside Draw GUI: the 16:9 view, moved by the
// margin - tutorial pop-ups centre on view_wview / 2, world-anchored GUI is x - view_xview.
static Hook *hCamGetW, *hCamGetX;
static void H_CamGetW(RValue* r, void* self, void* other, int argc, RValue* args) {
    CallOrig(hCamGetW, r, self, other, argc, args);
    if (g_inGui && g_guiOff > 0 && rv_is_number(*r)) *r = rv_real(rv_num(*r) * 480 / ViewW());
}
static void H_CamGetX(RValue* r, void* self, void* other, int argc, RValue* args) {
    CallOrig(hCamGetX, r, self, other, argc, args);
    if (g_inGui && g_guiOff > 0 && rv_is_number(*r) && hCamGetW->orig && argc >= 1) {
        RValue w = rv_real(0);
        hCamGetW->orig(&w, self, other, 1, args);
        if (rv_is_number(w)) *r = rv_real(rv_num(*r) + g_guiOff * rv_num(w) / ViewW());
    }
}

// display_get_gui_width(): 480 inside the moved Draw GUI
static Hook* hGuiW;
static void H_GuiW(RValue* r, void* self, void* other, int argc, RValue* args) {
    if (g_inGui && g_guiOff > 0) { *r = rv_real(480); return; }
    CallOrig(hGuiW, r, self, other, argc, args);
}

// draw_sprite_stretched(spr, sub, x, y, w, h) / _ext: a fill over the whole 480 width -> whole window
static Hook *hStretched, *hStretchedExt;
static void StretchedCommon(Hook* h, RValue* r, void* self, void* other, int argc, RValue* args) {
    if (argc >= 6 && rv_is_number(args[2]) && rv_is_number(args[4])) {
        double x = rv_num(args[2]), w = rv_num(args[4]);
        double l = w >= 0 ? x : x + w, rr = w >= 0 ? x + w : x;
        if (GuiFullWidth(l, rr)) {
            double L = -2, R = ViewW() + 2;
            rv_set_real(args[2], w >= 0 ? L : R);
            rv_set_real(args[4], w >= 0 ? R - L : L - R);
        } else if (double dx = GuiDxAt(l, rv_is_number(args[3]) ? rv_num(args[3]) : 0)) {
            rv_set_real(args[2], x + dx);
        }
    }
    DUMP("  %s(%s) (in %d menu %d)", h->name, FormatArgs(argc, args).c_str(), g_inGui, g_inMenuGui);
    CallOrig(h, r, self, other, argc, args);
}
static void H_Stretched(RValue* r, void* s, void* o, int n, RValue* a) { StretchedCommon(hStretched, r, s, o, n, a); }
static void H_StretchedExt(RValue* r, void* s, void* o, int n, RValue* a) { StretchedCommon(hStretchedExt, r, s, o, n, a); }

static Hook* hDSStr;
// RefreshBackSurface composes the GUI overlay surface (ViewW x 270) into the back surface (2x):
// remember its id - draws into it are moved right by the margin (GuiDx), fills widened.
static void H_DSStr(RValue* r, void* s, void* o, int n, RValue* a) {
    if (g_cfg.debug) {   // each distinct call once: surface size + args
        static std::map<std::string, int> seen;
        std::string k = FormatArgs(n, a);
        if (seen.size() < 30 && !seen.count(k)) { seen[k] = 1; LogLine("draw_surface_stretched(%s) surf %gx%g gui %d", k.c_str(), n > 0 ? SurfDim(hSurfW, a[0]) : -1, n > 0 ? SurfDim(hSurfH, a[0]) : -1, g_inGui); }
    }
    if (g_inGui && n >= 5 && rv_is_number(a[0]) && IsGuiSurface((int)rv_num(a[0]))) {
        int id = (int)rv_num(a[0]);
        if (id != g_guiSurf) LogLine("GUI overlay surface: %d", id);
        g_guiSurf = id;
    }
    CallOrig(hDSStr, r, s, o, n, a);
}

// [Debug] F9 toggles "HUD always shown": the char's hud*T timers are held high.
static FnEvent oCharStep;
static bool g_hudHold = false;
static void D_CharStep(void* self, void* other) {
    g_charFrames++;
    if (g_dump > 0) {
        static const char* cv[] = { "mouseDir", "aimDir", "dir", "drawX", "drawY", "drawZ", "z" };
        std::string t;
        for (auto n : cv) { int id = VarId(n); RValue* v = id >= 0 ? InstVar(self, id) : nullptr; t += std::string(" ") + n + "=" + (v ? FormatRV(*v) : "?"); }
        LogLine("  char:%s", t.c_str());
    }
    {
        static int rid = -2;
        if (rid == -2) rid = VarId("reticleSprite");
        if (rid >= 0) if (RValue* v = InstVar(self, rid)) g_reticleSpr = rv_is_number(*v) ? rv_num(*v) : -1;
    }
    if (g_cfg.debug) {
        static bool was = false;
        bool down = (GetAsyncKeyState(VK_F9) & 0x8000) != 0;
        if (down && !was) { g_hudHold = !g_hudHold; LogLine("debug: HUD hold %s", g_hudHold ? "on" : "off"); }
        was = down;
        if (g_hudHold) {
            static int ids[6] = { -2 };
            static const char* names[6] = { "hudHPT", "hudStaminaT", "hudKitsT", "hudWeaponT", "hudSpecialT", "hudBatteryT" };
            if (ids[0] == -2) for (int i = 0; i < 6; i++) ids[i] = VarId(names[i]);
            for (int i = 0; i < 6; i++) if (ids[i] >= 0) { RValue* v = InstVar(self, ids[i]); if (v) rv_set_real(*v, 1000); }
        }
    }
    oCharStep(self, other);
}
// Built-in variable mouse_x (room x of the mouse): moved into the centred 480 layout's frame.
typedef int (*FnMouseRaw)(int dev);
static FnMouseRaw fMouseXRaw;
static bool D_MouseX(void* self, int index, RValue* out) {
    double v = fMouseXRaw(0);
    if (g_active && !g_pillar && ViewW() > 481 && !g_inGui) v -= (ViewW() - 480) / 2;
    *out = rv_real(v);
    return true;
}
// Variable reads go through the instance vtable slot 1 (GetYYVarRef(id)). SCREEN's Draw GUI centres
// tutorial pop-ups on appW / 2 (app surface width) and reads vw once: reads of these made by that
// event's own code (not the surface scripts it calls) see the 16:9 width.
typedef RValue* (*FnVarRef)(void* inst, int id);
static FnVarRef oVarRef;
static int g_vwId = -1, g_appWId = -1;
static uintptr_t g_draw64Lo = 0, g_draw64Hi = 0;
static RValue g_vwTmp, g_appWTmp;
static RValue* D_VarRef(void* inst, int id) {
    RValue* r = oVarRef(inst, id);
    if ((id == g_vwId || id == g_appWId) && g_inGui && g_guiOff > 0 && r && rv_is_number(*r)) {
        uintptr_t ra = (uintptr_t)_ReturnAddress();
        if (ra >= g_draw64Lo && ra < g_draw64Hi) { RValue& t = id == g_vwId ? g_vwTmp : g_appWTmp; t = *r; rv_set_real(t, rv_num(*r) * 480 / ViewW()); return &t; }
    }
    return r;
}
static void HookVarRef() {
    void* g = GlobalInstance();
    void* d64 = GmlFuncAddr("Object_SCREEN_Draw_64");
    size_t n = d64 ? GmlFuncSize(d64) : 0;
    g_vwId = VarId("vw");
    g_appWId = VarId("appW");
    if (!g || !n || g_vwId < 0) { LogLine("NOT hooked: variable reads (global/Draw GUI/vw missing)"); return; }
    g_draw64Lo = (uintptr_t)d64; g_draw64Hi = g_draw64Lo + n;
    void** vt = *(void***)g;
    DWORD old;
    if (!VirtualProtect(&vt[1], sizeof(void*), PAGE_READWRITE, &old)) { LogLine("NOT hooked: variable reads (vtable protect)"); return; }
    oVarRef = (FnVarRef)vt[1];
    vt[1] = (void*)D_VarRef;
    VirtualProtect(&vt[1], sizeof(void*), old, &old);
}
struct ShiftHook { const char* name; int xi; int xi2; Hook* h; };
static ShiftHook g_shift[] = {
    { "draw_text", 0, -1 }, { "draw_text_ext", 0, -1 }, { "draw_text_transformed", 0, -1 }, { "draw_text_ext_transformed", 0, -1 },
    { "draw_text_colour", 0, -1 }, { "draw_text_color", 0, -1 }, { "draw_text_ext_colour", 0, -1 }, { "draw_text_transformed_colour", 0, -1 },
    { "draw_surface", 1, -1 }, { "draw_surface_ext", 1, -1 }, { "draw_surface_part", 5, -1 }, { "draw_surface_part_ext", 5, -1 },
    { "draw_surface_stretched_ext", 1, -1 }, { "draw_surface_general", 5, -1 },
    { "draw_sprite_part_ext", 6, -1 }, { "draw_sprite_general", 6, -1 },
    { "draw_rectangle_colour", 0, 2 }, { "draw_rectangle_color", 0, 2 }, { "draw_line", 0, 2 }, { "draw_line_width", 0, 2 },
    { "draw_line_colour", 0, 2 }, { "draw_line_color", 0, 2 }, { "draw_circle", 0, -1 }, { "draw_roundrect", 0, 2 },
};
static const int kDrawSurfPart = 10;   // g_shift index of draw_surface_part
// Map columns 480..ViewW-1 for a strip's rows: first the strip's last valid column (479) stretched over
// them (keeps b = the tint, e.g. the purple wash of the giant scene), then with only red/green written
// horizontal gradient rectangles whose colour is x (r = x & 255, g = x >> 8: identity, no shift).
static void DistortFillRight(RValue* strip) {
    static TRoutine rc = FindBuiltin("draw_rectangle_colour"), pe = FindBuiltin("draw_surface_part_ext"),
                    cw = FindBuiltin("gpu_set_colourwriteenable");
    if (!cw) cw = FindBuiltin("gpu_set_colorwriteenable");
    static bool warned = false;
    if ((!rc || !pe || !cw) && !warned) { warned = true; LogLine("NOT found: distortion fill builtins (%d %d %d)", rc != nullptr, pe != nullptr, cw != nullptr); }
    double y = rv_num(strip[6]), h = rv_num(strip[4]);
    if (!rc || !pe || !cw || h <= 0) return;
    int W = (int)ViewW();
    RValue r = rv_real(0);
    double col = (rv_is_number(strip[1]) ? rv_num(strip[1]) : 0) + 479 - (rv_is_number(strip[5]) ? rv_num(strip[5]) : 0);
    RValue p[11] = { strip[0], rv_real(col), strip[2], rv_real(1), strip[4], rv_real(480), strip[6], rv_real(W - 480), rv_real(1), rv_real(16777215), rv_real(1) };
    pe(&r, nullptr, nullptr, 11, p);
    RValue m[4] = { rv_real(1), rv_real(1), rv_real(0), rv_real(0) };
    cw(&r, nullptr, nullptr, 4, m);
    for (int x0 = 480; x0 < W;) {
        int x1 = (x0 | 255) < W - 1 ? (x0 | 255) : W - 1;
        RValue a[9] = { rv_real(x0), rv_real(y), rv_real(x1), rv_real(y + h - 1), rv_real(x0), rv_real(x1), rv_real(x1), rv_real(x0), rv_real(0) };
        rc(&r, nullptr, nullptr, 9, a);
        x0 = x1 + 1;
    }
    RValue all[4] = { rv_real(1), rv_real(1), rv_real(1), rv_real(1) };
    cw(&r, nullptr, nullptr, 4, all);
}
template <int I> static void H_Shift(RValue* r, void* s, void* o, int n, RValue* a) {
    const ShiftHook& sh = g_shift[I];
    if (g_inDistort && g_cfg.debug) {   // each distinct call shape once (name, argc, width arg)
        static std::map<std::string, int> seen;
        char key[96]; snprintf(key, sizeof key, "%s/%d/%g", sh.name, n, n > 3 && rv_is_number(a[3]) ? rv_num(a[3]) : -1.0);
        if (g_distortFull || (seen.size() < 60 && !seen.count(key))) { seen[key] = 1; LogLine("distortion: %s(%s) -> target %d", sh.name, FormatArgs(n, a).c_str(), g_tdepth > 0 && g_tdepth <= 64 ? g_tstack[g_tdepth - 1] : -1); }
    }
    // the application surface drawn by ScreenSurfDraw: its last column again, one game pixel wide, right
    // after its right end, and its first column right before its left end - cover the strips a subpixel
    // shift uncovers at either edge
    if (g_inScreenDraw && !g_inDistort && g_active && n >= 8 && !strcmp(sh.name, "draw_surface_ext") && rv_is_number(a[1]) && rv_is_number(a[3]) && rv_is_number(a[5]) && rv_num(a[5]) == 0) {
        double sw = SurfDim(hSurfW, a[0]), shh = SurfDim(hSurfH, a[0]), xs = rv_num(a[3]);
        if (g_cfg.debug) { static int logs = 0; if (logs++ < 12) LogLine("ScreenSurfDraw draw_surface_ext(%s) surf %gx%g", FormatArgs(n, a).c_str(), sw, shh); }
        if (sw > 481 && shh > 0 && xs > 0) {
            static TRoutine pe = FindBuiltin("draw_surface_part_ext");
            RValue keep[8];
            for (int i = 0; i < 8; i++) keep[i] = a[i];
            CallOrig(sh.h, r, s, o, n, a);
            if (pe) {
                RValue p[11] = { keep[0], rv_real(sw - 1), rv_real(0), rv_real(1), rv_real(shh), rv_real(rv_num(keep[1]) + sw * xs), keep[2], keep[3], keep[4], keep[6], keep[7] };
                RValue rr = rv_real(0);
                pe(&rr, nullptr, nullptr, 11, p);
                RValue q[11] = { keep[0], rv_real(0), rv_real(0), rv_real(1), rv_real(shh), rv_real(rv_num(keep[1]) - xs), keep[2], keep[3], keep[4], keep[6], keep[7] };
                pe(&rr, nullptr, nullptr, 11, q);
            }
            return;
        }
    }
    if (I == kDrawSurfPart && g_inDistort && g_active && ViewW() > 481 && n >= 7 && rv_is_number(a[4]) && rv_is_number(a[6])) {
        RValue strip[7];
        for (int i = 0; i < 7; i++) strip[i] = a[i];   // copy: the call may change its arguments
        CallOrig(sh.h, r, s, o, n, a);
        DistortFillRight(strip);
        return;
    }
    if (double dx = GuiDxAt(sh.xi < n && rv_is_number(a[sh.xi]) ? rv_num(a[sh.xi]) : 240,
                            sh.xi + 1 < n && rv_is_number(a[sh.xi + 1]) ? rv_num(a[sh.xi + 1]) : 0)) {
        if (sh.xi < n && rv_is_number(a[sh.xi])) rv_set_real(a[sh.xi], rv_num(a[sh.xi]) + dx);
        if (sh.xi2 >= 0 && sh.xi2 < n && rv_is_number(a[sh.xi2])) rv_set_real(a[sh.xi2], rv_num(a[sh.xi2]) + dx);
    }
    DUMP("  %s(%s) (in %d menu %d)", sh.name, FormatArgs(n, a).c_str(), g_inGui, g_inMenuGui);
    CallOrig(sh.h, r, s, o, n, a);
}
template <int I> static void AddShiftHooks() {
    if constexpr (I < (int)(sizeof g_shift / sizeof g_shift[0])) {
        g_shift[I].h = AddHook(g_shift[I].name, H_Shift<I>, LOG_NONE);
        AddShiftHooks<I + 1>();
    }
}

void UltrawideRegister() {
    AddShiftHooks<0>();
    GuiRegister();
    hGuiW = AddHook("display_get_gui_width", H_GuiW, LOG_NONE);
    hCamGetW = AddHook("camera_get_view_width", H_CamGetW, LOG_NONE);
    hCamGetX = AddHook("camera_get_view_x", H_CamGetX, LOG_NONE);
    hStretched = AddHook("draw_sprite_stretched", H_Stretched, LOG_NONE);
    hDSStr = AddHook("draw_surface_stretched", H_DSStr, LOG_NONE);
    hStretchedExt = AddHook("draw_sprite_stretched_ext", H_StretchedExt, LOG_NONE);
    hRoomGetName = ResolveOnly("room_get_name");
    hRoomGoto = AddHook("room_goto", H_RoomGoto, LOG_NONE);
    hSetFullscreen = AddHook("window_set_fullscreen", H_SetFullscreen, LOG_RARE);
    hCamViewSize = AddHook("camera_set_view_size", H_CamViewSize, LOG_FREQ);
    hCamCreateView = AddHook("camera_create_view", H_CamCreateView, LOG_NONE);
    hRoomViewport = AddHook("room_set_viewport", H_RoomViewport, LOG_NONE);
    hSurfResize = AddHook("surface_resize", H_SurfResize, LOG_RARE);
    hSurfCreate = AddHook("surface_create", H_SurfCreate, LOG_RARE);
    hSurfFree = AddHook("surface_free", H_SurfFree, LOG_RARE);
    hSurfW = AddHook("surface_get_width", H_SurfW, LOG_NONE);
    hSurfH = ResolveOnly("surface_get_height");
    hGetWport = ResolveOnly("view_get_wport");
    hGetHport = ResolveOnly("view_get_hport");
    hSetWport = ResolveOnly("view_set_wport");
    if (g_cfg.logCalls) {
        const char* rare[] = {
            "window_set_size", "window_set_rectangle", "display_set_gui_size",
            "surface_free", "application_surface_draw_enable", "room_restart", "shader_set",
            "surface_set_target", "surface_reset_target", "matrix_set", "camera_apply", "d3d_set_projection_ortho", "view_set_camera", "gpu_set_blendenable",
        };
        const char* freq[] = {
            "display_get_gui_height", "application_get_position",
            "window_get_width", "instance_activate_region",
            "window_mouse_get_x", "device_mouse_x_to_gui",
        };
        for (auto n : rare) AddHook(n, nullptr, LOG_RARE);
        for (auto n : freq) AddHook(n, nullptr, LOG_FREQ);
    }
}

void UltrawideReady() {
    UpdateAspect();
    for (auto& p : g_pairs) { p.iw = VarId(p.w); p.ih = VarId(p.h); }
    HookGml("Object_SCREEN_Draw_72", (void*)D_Draw72, (void**)&oDraw72);
    HookGml("Object_SCREEN_Draw_75", (void*)D_Draw75, (void**)&oDraw75);
    HookGml("Script_SwitchToBackSurface", (void*)D_SwitchBack, (void**)&oSwitchBack);
    HookGml("Script_RefreshBackSurface", (void*)D_RefreshBack, (void**)&oRefreshBack);
    HookGml("Script_ValidateSurface", (void*)D_Validate, (void**)&oValidate);
    HookGml("Script_DistortionSetup", (void*)D_Distort, (void**)&oDistort);
    HookGml("Script_ScreenSurfDraw", (void*)D_ScreenDraw, (void**)&oScreenDraw);
    HookGml("Object_SCREEN_Draw_64", (void*)D_Draw64, (void**)&oDraw64);
    HookGml("Object_char_Step_0", (void*)D_CharStep, (void**)&oCharStep);
    HookGml("Object_Menus_Draw_64", (void*)D_MenusDraw64, (void**)&oMenusDraw64);
    HookGml("Object_Credits_Draw_64", (void*)D_CreditsDraw64, (void**)&oCreditsDraw64);
    HookGml("Object_LibrarianTablet_Draw_64", (void*)D_TabletDraw64, (void**)&oTabletDraw64);

    fSprW = FindBuiltin("sprite_get_width");
    fSprXo = FindBuiltin("sprite_get_xoffset");
    // runner internals (2023 runner, same code as Crypt Custodian's): SetTarget, target pop
    oSetTarget = (FnSetTarget)InlineHook(g_mod.base + 0x16B4300, "48 89 5C 24 18 48 89 6C 24 20 56 57 41 54 41 56 41 57", 18, (void*)D_SetTarget, "SetTarget");
    {
        // push rbx; sub rsp,0A0h (9 bytes; the next instruction is rip-relative)
        static const uint8_t popSig[9] = { 0x40, 0x53, 0x48, 0x81, 0xEC, 0xA0, 0x00, 0x00, 0x00 };
        uint8_t* pop = g_mod.base + 0x16B4030;
        if (pop[9] == 0x44 && pop[10] == 0x8B && pop[11] == 0x05) oPopTarget = (FnPop)HookNear(pop, popSig, 9, (void*)D_PopTarget, "target pop");
        else LogLine("NOT hooked: target pop (bytes differ)");
    }
    oRect = (FnRect)InlineHook(g_mod.base + 0x168F230, "48 83 EC 58 0F B6 84 24 80 00 00 00 88 44 24 40", 16, (void*)D_Rect, "draw_rectangle");
    // draw_sprite_ext fast path: 0x80 after draw_sprite's (as in CC's runner); args read from the stack
    // as (self, spr, sub, x, y, xs, ys, rot, col, alpha) - checked by disassembly 2026-12-08
    oSprExt = (FnSprExt)InlineHook(g_mod.base + 0x168D1B0, "48 89 5C 24 08 57 48 83 EC 70 0F 29 74 24 60", 15, (void*)D_SprExt, "draw_sprite_ext");
    oSpr = (FnSpr)InlineHook(g_mod.base + 0x168D130, "40 53 48 83 EC 40 0F 29 74 24 30 0F 57 C0", 14, (void*)D_Spr, "draw_sprite");
    oSprPart = (FnSprPart)InlineHook(g_mod.base + 0x168D2A0, "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 70", 15, (void*)D_SprPart, "draw_sprite_part");
    {
        // mouse_x getter: push rbx; sub rsp,20h; xor ecx,ecx; mov [r8+0Ch],0; mov rbx,r8; call raw; cvt; ret
        static const char sig[] = "40 53 48 83 EC 20 33 C9 41 C7 40 0C 00 00 00 00 49 8B D8 E8 ?? ?? ?? ?? 66 0F 6E C0 B0 01 F3 0F E6 C0 F2 0F 11 03 48 83 C4 20 5B C3";
        uint8_t* g = FindVarGetter("mouse_x");
        if (!g) g = g_mod.base + 0x16E7360;
        if (g[0] == 0x40 && g[19] == 0xE8) {
            fMouseXRaw = (FnMouseRaw)(g + 24 + *(int32_t*)(g + 20));
            if (!PatchJump(g, sig, 32, (void*)D_MouseX, "mouse_x getter")) fMouseXRaw = nullptr;
        } else LogLine("NOT hooked: mouse_x getter (bytes differ)");
    }
    HookVarRef();
    ScanLevels();
    {
        uint8_t* g = FindVarGetter("room_width");
        if (g) g_roomWGetter = (TVarGetter)g; else LogLine("NOT found: room_width getter");
    }
    g_vGuiW = VarId("guiW");
    if (!oDraw64 || g_vGuiW < 0 || !oSetTarget || !oPopTarget) LogLine("NOT moved: GUI (Draw GUI hook / guiW missing)");
    FindAppSurface();
    ProbeVars("ready");
    GuiReady();
}
