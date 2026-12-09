// Well Dweller Narrow Rooms - add-on for the SUWSF "Well Dweller Ultrawide" fix.
//
// The ultrawide fix gives the game camera (object oCamera) the wide width (3440 at 3440x1440) instead of 2560.
// In rooms narrower than that (vertical time trials 3000/3333 px, one-screen campfire/dialogue rooms 2560 px):
//  1. oCamera Step decides "one-screen room" with room_width > W * (camerazoomease + 0.1). With W = 3440 the
//     trials and zoomed-in dialogue rooms are treated as one-screen rooms (camera locked).
//     Fix: that test uses the game's own 2560 again (same decision as the unmodded game).
//  2. The camera centre is clamped to [halfview, room_width - halfview]. When the view is wider than the room the
//     range is inverted and the game's clamp() returns the upper bound -> camera pushed to one room edge.
//     Fix: every clamp() call of oCamera returns the middle of an inverted range -> camera centred on the room.
// The picture stays exactly as wide as the fix makes it; projection/viewport/GUI/lighting hooks are untouched.
//
// Loaded by Ultimate ASI Loader (the fix's version.dll) as WellDwellerNarrowRooms.asi.
#include <windows.h>
#include <cstdarg>
#include <initializer_list>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <share.h>

#define NR_VERSION "1.0.0"

// ---- Well Dweller Steam build 25633433 (WellDweller.exe SHA256 dabebd91...), SUWSF.ini of the ultrawide fix ----
static const uint32_t RVA_STATE = 0x4669760;          // SUWSF state block (Patch:00State0)
static const uint32_t S_ASPECT = 0x20;                // double: window aspect while wide, 0 otherwise
static const uint32_t S_WIDTH = 0x40;                 // double: camera width the fix uses (3440 / 2560)
static const uint32_t S_BASEW = 0x48;                 // double: 2560
static const uint32_t S_BASEH = 0x50;                 // double: 1440
static const uint32_t RVA_CAVE_VIEWWIDTH = 0x38fa4d7; // fix cave: movsd xmm0,[S+0x40] -> oCamera.viewwidth (each Step)
static const uint32_t RVA_BRANCH = 0x2f1ec7d;         // oCamera Step: movsd xmm2,[W] for the one-screen-room test
static const uint32_t RVA_CODE = 0x38fa800;           // free .text slack after the fix's cave (0x38fa2c0..0x38fa6f0)
static const uint32_t RVA_CLAMP = 0x3038240;          // YYC clamp(val xmm0, min xmm1, max xmm2)
static const uint32_t RVA_RUN_ROOM = 0x42e7f40;       // CRoom* Run_Room (+0x1C width, +0x20 height)
static const uint32_t RVA_ROOM_INDEX = 0x42e7f78;     // int current room index
static const uint32_t RVA_F_ROOM_GOTO = 0x306ebf0;    // F_RoomGoto builtin
// calls of clamp() inside gml_Object_oCamera_Create_0 / gml_Object_oCamera_Step_0
static const uint32_t kClampCalls[] = {
  0x2f1b28a, 0x2f1b558, 0x2f1be97, 0x2f1c21d,                                         // Create
  0x2f1ef5e, 0x2f1f286, 0x2f1fa1a, 0x2f20f4e, 0x2f2102a, 0x2f21e80, 0x2f226ff,        // Step
  0x2f26102, 0x2f26296, 0x2f265cb, 0x2f2670a, 0x2f268b2, 0x2f26a46,
};

static const uint8_t CAVE_SITE_FIX[8] = {0xF2, 0x0F, 0x10, 0x05, 0xC1, 0xF2, 0xD6, 0x00};    // as patched by SUWSF
static const uint8_t BRANCH_FIX[8] = {0xF2, 0x0F, 0x10, 0x15, 0x1B, 0xAB, 0x74, 0x01};       // -> [S+0x40]
static const uint8_t BRANCH_VANILLA[8] = {0xF2, 0x0F, 0x10, 0x15, 0x8B, 0x5A, 0xCA, 0x00};   // -> 2560.0

struct RValue { union { double real; int64_t v64; void* ptr; }; uint32_t flags; uint32_t kind; };
typedef void (*Builtin)(RValue* result, void* self, void* other, int argc, RValue* args);

static uintptr_t g_base;
static char g_dir[MAX_PATH];
static FILE* g_log;
static bool g_cfgEnabled = true, g_debug = false, g_logOn = true;
static bool g_active = false;
static uint32_t g_flagRva = 0;              // byte read by the clamp replacement: 1 = centre inverted ranges
static int g_lastRoom = -999;

static void Log(const char* fmt, ...) {
  if (!g_log) return;
  SYSTEMTIME t; GetLocalTime(&t);
  fprintf(g_log, "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
  va_list a; va_start(a, fmt); vfprintf(g_log, fmt, a); va_end(a);
  fputc('\n', g_log); fflush(g_log);
}

template <class T> static T& At(uint32_t rva) { return *reinterpret_cast<T*>(g_base + rva); }

static bool WriteCode(uint32_t rva, const void* bytes, size_t n) {
  void* p = reinterpret_cast<void*>(g_base + rva); DWORD old;
  if (!VirtualProtect(p, n, PAGE_EXECUTE_READWRITE, &old)) return false;
  memcpy(p, bytes, n);
  VirtualProtect(p, n, old, &old);
  FlushInstructionCache(GetCurrentProcess(), p, n);
  return true;
}

static void SetActive(bool on) {
  WriteCode(RVA_BRANCH, on ? BRANCH_VANILLA : BRANCH_FIX, 8);
  uint8_t f = on ? 1 : 0; WriteCode(g_flagRva, &f, 1);
  g_active = on;
}

// ---- debug (Debug=1): room jumps on the numpad, Numpad0 toggles the add-on; only while the game is in front ----
struct Jump { int vk; int room; const char* name; };
static const Jump kJumps[] = {
  {VK_NUMPAD1, 638, "AX_04 vertical trial 3000x10000"}, {VK_NUMPAD2, 639, "AX_05 vertical trial 3000x10000"},
  {VK_NUMPAD3, 641, "AX_07 vertical trial 3333x10000"}, {VK_NUMPAD4, 21, "AB_19_CS campfire night 2560x1440"},
  {VK_NUMPAD5, 68, "AC_13_CS looter campfire 2560x1440"}, {VK_NUMPAD6, 324, "AK_CS docks campfire 2560x1440"},
  {VK_NUMPAD7, 325, "AK_CS2 docks campfire 2 2560x1440"}, {VK_NUMPAD8, 642, "AX_08 vertical trial 3500x8000"},
  {VK_NUMPAD9, 634, "AX_01 horizontal trial 20000x3000"},
};
static bool g_keyDown[256];
static bool Pressed(int vk) {
  bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
  bool edge = down && !g_keyDown[vk]; g_keyDown[vk] = down; return edge;
}
static bool GameInFront() {
  HWND w = GetForegroundWindow(); DWORD pid = 0; GetWindowThreadProcessId(w, &pid);
  return pid == GetCurrentProcessId();
}

// Debug hook: called at the start of every oCamera Step (game thread) in place of `movsd xmm0,[S+0x40]`;
// returns that value unchanged.
extern "C" double NR_StepHook(void* self) {
  double w = At<double>(RVA_STATE + S_WIDTH);
  if (GameInFront()) {
    if (Pressed(VK_NUMPAD0)) { SetActive(!g_active); Log("toggle: add-on %s", g_active ? "ON" : "OFF (plain ultrawide fix)"); }
    for (const Jump& j : kJumps) if (Pressed(j.vk)) {
      RValue res{}; res.kind = 5; RValue arg{}; arg.v64 = (int64_t)((0x1000003ULL << 32) | (uint32_t)j.room); arg.kind = 0x0F;
      Log("debug jump -> room %d (%s)", j.room, j.name);
      reinterpret_cast<Builtin>(g_base + RVA_F_ROOM_GOTO)(&res, self, self, 1, &arg);
    }
  }
  int ri = At<int>(RVA_ROOM_INDEX);
  if (ri != g_lastRoom) {
    uint8_t* room = At<uint8_t*>(RVA_RUN_ROOM);
    int rw = room ? *reinterpret_cast<int*>(room + 0x1C) : -1, rh = room ? *reinterpret_cast<int*>(room + 0x20) : -1;
    Log("room #%d %dx%d, view width %.0f%s", ri, rw, rh, w, rw > 0 && rw < w ? " -> narrower than the view" : "");
    g_lastRoom = ri;
  }
  return w;
}

static bool SlackFree(uint32_t rva, size_t n) {
  const uint8_t* p = reinterpret_cast<const uint8_t*>(g_base + rva);
  for (size_t i = 0; i < n; i++) if (p[i] != 0x00 && p[i] != 0xCC) return false;
  return true;
}

// clamp() replacement: identical to the game's clamp unless min > max (view wider than the room) -> (min+max)/2.
static bool InstallClamp() {
  const uint32_t at = RVA_CODE + 0x80;
  uint8_t c[64] = {};
  const uint8_t code[] = {
    0x80, 0x3D, 0, 0, 0, 0, 0x00,   // 0  cmp byte [rip+flag],0
    0x74, 0x06,                     // 7  je orig (15)
    0x66, 0x0F, 0x2F, 0xCA,         // 9  comisd xmm1,xmm2
    0x77, 0x0C,                     // 13 ja inv (27)
    0xF2, 0x0F, 0x5F, 0xC8,         // 15 orig: maxsd xmm1,xmm0   (same 4 instructions as the game's clamp)
    0xF2, 0x0F, 0x5D, 0xD1,         // 19 minsd xmm2,xmm1
    0x0F, 0x28, 0xC2,               // 23 movaps xmm0,xmm2
    0xC3,                           // 26 ret
    0xF2, 0x0F, 0x58, 0xCA,         // 27 inv: addsd xmm1,xmm2
    0xF2, 0x0F, 0x59, 0x0D, 0, 0, 0, 0, // 31 mulsd xmm1,[rip+half]
    0x0F, 0x28, 0xC1,               // 39 movaps xmm0,xmm1
    0xC3,                           // 42 ret
  };
  memcpy(c, code, sizeof(code));
  const double half = 0.5; memcpy(c + 48, &half, 8);
  c[56] = 0;                                                    // flag (set by SetActive)
  int32_t dFlag = 56 - 7; memcpy(c + 2, &dFlag, 4);
  int32_t dHalf = 48 - 39; memcpy(c + 35, &dHalf, 4);
  if (!SlackFree(at, sizeof(c))) { Log("ERROR: clamp code area not free"); return false; }
  for (uint32_t site : kClampCalls) {                           // all sites must still call the game's clamp
    const uint8_t* p = reinterpret_cast<const uint8_t*>(g_base + site);
    if (p[0] != 0xE8 || (int64_t)site + 5 + *reinterpret_cast<const int32_t*>(p + 1) != RVA_CLAMP) {
      Log("ERROR: unexpected bytes at clamp call rva 0x%X", site); return false;
    }
  }
  if (!WriteCode(at, c, sizeof(c))) return false;
  g_flagRva = at + 56;
  for (uint32_t site : kClampCalls) {
    uint8_t call[5] = {0xE8}; int32_t rel = (int32_t)((int64_t)at - (int64_t)(site + 5)); memcpy(call + 1, &rel, 4);
    if (!WriteCode(site, call, 5)) return false;
  }
  return true;
}

// Debug-only thunk at the fix's viewwidth read: saves volatile registers (rax = the fix's RValue* must survive)
// and calls NR_StepHook(self).
static bool InstallStepHook() {
  uint8_t c[128]; size_t n = 0;
  auto put = [&](std::initializer_list<uint8_t> b) { for (uint8_t x : b) c[n++] = x; };
  put({0x50, 0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53}); // push rax rcx rdx r8 r9 r10 r11
  put({0x48, 0x81, 0xEC, 0x80, 0x00, 0x00, 0x00});                        // sub rsp,80h  (rsp 16-aligned for the call)
  put({0xF3, 0x0F, 0x7F, 0x4C, 0x24, 0x20});                              // movdqu [rsp+20h],xmm1
  put({0xF3, 0x0F, 0x7F, 0x54, 0x24, 0x30});                              // movdqu [rsp+30h],xmm2
  put({0xF3, 0x0F, 0x7F, 0x5C, 0x24, 0x40});                              // movdqu [rsp+40h],xmm3
  put({0xF3, 0x0F, 0x7F, 0x64, 0x24, 0x50});                              // movdqu [rsp+50h],xmm4
  put({0xF3, 0x0F, 0x7F, 0x6C, 0x24, 0x60});                              // movdqu [rsp+60h],xmm5
  put({0x48, 0x8B, 0x8C, 0x24, 0x00, 0x01, 0x00, 0x00});                  // mov rcx,[rsp+100h]  = self (cave's [rsp+40h])
  size_t callAt = n; put({0xFF, 0x15, 0, 0, 0, 0});                       // call [rip+fnptr]
  put({0xF3, 0x0F, 0x6F, 0x4C, 0x24, 0x20});                              // movdqu xmm1,[rsp+20h]
  put({0xF3, 0x0F, 0x6F, 0x54, 0x24, 0x30});
  put({0xF3, 0x0F, 0x6F, 0x5C, 0x24, 0x40});
  put({0xF3, 0x0F, 0x6F, 0x64, 0x24, 0x50});
  put({0xF3, 0x0F, 0x6F, 0x6C, 0x24, 0x60});
  put({0x48, 0x81, 0xC4, 0x80, 0x00, 0x00, 0x00});                        // add rsp,80h
  put({0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0x58}); // pop r11 r10 r9 r8 rdx rcx rax
  put({0xC3});                                                             // ret
  while (n % 8) c[n++] = 0xCC;
  size_t ptrAt = n; uint64_t fn = (uint64_t)&NR_StepHook; memcpy(c + n, &fn, 8); n += 8;
  int32_t rel = (int32_t)(ptrAt - (callAt + 6)); memcpy(c + callAt + 2, &rel, 4);
  if (!SlackFree(RVA_CODE, n)) { Log("ERROR: step hook area not free"); return false; }
  if (!WriteCode(RVA_CODE, c, n)) return false;
  uint8_t site[8] = {0xE8, 0, 0, 0, 0, 0x0F, 0x1F, 0x00};                // call thunk; nop dword (3)
  int32_t r2 = (int32_t)((int64_t)RVA_CODE - (int64_t)(RVA_CAVE_VIEWWIDTH + 5)); memcpy(site + 1, &r2, 4);
  return WriteCode(RVA_CAVE_VIEWWIDTH, site, 8);
}

static DWORD WINAPI InitThread(LPVOID) {
  // wait until SUWSF has applied the ultrawide fix
  for (int i = 0; i < 1200; i++) {
    if (!memcmp((void*)(g_base + RVA_CAVE_VIEWWIDTH), CAVE_SITE_FIX, 8) && !memcmp((void*)(g_base + RVA_BRANCH), BRANCH_FIX, 8)) {
      double bw = At<double>(RVA_STATE + S_BASEW), bh = At<double>(RVA_STATE + S_BASEH);
      if (bw != 2560.0 || bh != 1440.0) { Log("ERROR: unexpected fix state (%.1f x %.1f) - doing nothing", bw, bh); return 0; }
      Log("ultrawide fix detected after %d ms", i * 50);
      if (!InstallClamp()) { Log("ERROR: install failed - doing nothing"); return 0; }
      if (g_debug && !InstallStepHook()) Log("ERROR: debug hook install failed");
      SetActive(g_cfgEnabled);
      Log("installed, add-on %s%s", g_active ? "ON" : "OFF (Enabled=0)", g_debug ? ", Debug=1 (numpad keys)" : "");
      return 0;
    }
    if (!memcmp((void*)(g_base + RVA_BRANCH), BRANCH_VANILLA, 8) && i > 600) break;
    Sleep(50);
  }
  Log("ultrawide fix not found, or a different game/fix version - doing nothing");
  return 0;
}

static void ReadIni() {
  char ini[MAX_PATH]; sprintf_s(ini, "%s\\WellDwellerNarrowRooms.ini", g_dir);
  g_cfgEnabled = GetPrivateProfileIntA("Settings", "Enabled", 1, ini) != 0;
  g_logOn = GetPrivateProfileIntA("Settings", "Log", 1, ini) != 0;
  g_debug = GetPrivateProfileIntA("Debug", "Debug", 0, ini) != 0;
}

BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID) {
  if (reason != DLL_PROCESS_ATTACH) return TRUE;
  DisableThreadLibraryCalls(mod);
  g_base = (uintptr_t)GetModuleHandleA(nullptr);
  GetModuleFileNameA(mod, g_dir, MAX_PATH); char* s = strrchr(g_dir, '\\'); if (s) *s = 0;
  ReadIni();
  if (g_logOn) { char lp[MAX_PATH]; sprintf_s(lp, "%s\\WellDwellerNarrowRooms.log", g_dir); g_log = _fsopen(lp, "w", _SH_DENYNO); }
  Log("Well Dweller Narrow Rooms " NR_VERSION " loaded");
  HANDLE t = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr); if (t) CloseHandle(t);
  return TRUE;
}
