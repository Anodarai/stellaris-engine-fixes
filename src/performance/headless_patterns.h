// Locations for [headless] (headless_runtime.inl; re/headless.md): the in-game renderer, the frame
// limiter's FPS cap and the function that sizes the task scheduler's thread pool.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

#include "../core/locate.h"
#include "tick_patterns.h"

namespace locate {

struct HeadlessLocations {
    uint8_t* renderInternal = nullptr; // CInGameIdler::RenderInternal(idler, bool paced): draws and presents (hooked)
    float* maxFps = nullptr;           // &g_vMaxFPS: CGameIdler::Idle sleeps out the rest of 1/g_vMaxFPS
};

// CInGameIdler::RenderInternal. Its first 16 bytes (mov [rsp+8],rbx and seven pushes) are moved by the
// hook. It returns at once while the load screen is shown, or when `paced` is set and IsRenderNeeded
// says no frame is due yet:
//   +50 mov rax,[rip+loadScreen]  +57 test rax,rax  +62 cmp byte [rax+shown],0  +66 jnz return
//   +72 test dl,dl  +74 jz  +76 movsd xmm1,[rip+slack]  +84 call IsRenderNeeded
constexpr char kRenderInternal[] =
    "48 89 5C 24 08 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 ?? 48 81 EC ?? ?? ?? ?? 4C 8B F1 "
    "8B 1D ?? ?? ?? ?? 89 5D ?? C7 05 ?? ?? ?? ?? 01 00 00 00 48 8B 05 ?? ?? ?? ?? 48 85 C0 74 ?? "
    "80 78 ?? 00 0F 85 ?? ?? ?? ?? 84 D2 74 ?? F2 0F 10 0D ?? ?? ?? ?? E8";

constexpr size_t kRenderInternalStolenBytes = 16;
constexpr size_t kRenderInternalIsRenderNeeded = 84; // the E8 of the IsRenderNeeded call

// CGameState::RenderFrameBetweenCommands (kRenderBetweenCommands) calls IsRenderNeeded here too.
constexpr size_t kBetweenCommandsIsRenderNeeded = 47;

// CGameIdler::Idle's frame limiter: if (g_vMaxFPS > 0 && dt < 1/g_vMaxFPS) sleep the difference.
//   +0 movss xmm6,[rip+1.0f]  +8 movss xmm1,[rip+g_vMaxFPS]  +16 comiss xmm1,xmm7  +19 jbe
//   +21 movaps xmm0,xmm6  +24 divss xmm0,xmm1
constexpr char kFrameLimiter[] = "F3 0F 10 35 ?? ?? ?? ?? F3 0F 10 0D ?? ?? ?? ?? 0F 2F CF 76 ?? 0F 28 C6 F3 0F 5E C1";

inline bool LocateHeadless(const Image& img, HeadlessLocations& out, std::string& error) {
    uint8_t* render = FindOne(img, "CInGameIdler::RenderInternal", kRenderInternal, error);
    if (!render)
        return false;
    uint8_t* between = FindOne(img, "CGameState::RenderFrameBetweenCommands", kRenderBetweenCommands, error);
    if (!between)
        return false;
    const uint8_t* needed = RelTarget(render + kRenderInternalIsRenderNeeded + 1, render + kRenderInternalIsRenderNeeded + 5);
    if (between[kBetweenCommandsIsRenderNeeded] != 0xE8 ||
        RelTarget(between + kBetweenCommandsIsRenderNeeded + 1, between + kBetweenCommandsIsRenderNeeded + 5) != needed) {
        error = "RenderInternal and RenderFrameBetweenCommands call different IsRenderNeeded functions";
        return false;
    }
    uint8_t* limiter = FindOne(img, "CGameIdler::Idle frame limiter", kFrameLimiter, error);
    if (!limiter)
        return false;
    out.renderInternal = render;
    out.maxFps = reinterpret_cast<float*>(RelTarget(limiter + 12, limiter + 16));
    return true;
}

// The task scheduler's size. InitTaskSystem(int count) starts max(4, GetNumUsableThreads()) - 1 workers
// for count -1; OnExecute_Threads (console `threads`) clamps to it too. GetNumUsableThreads is
// max(GetNativeSystemInfo().dwNumberOfProcessors / 2, physical cores), or 4: the process affinity
// doesn't enter it (re/headless.md).
//   InitTaskSystem: +22 call GetNumUsableThreads  +27 cmp ebx,-1  +32 mov ebx,4  +37 cmp eax,ebx
//   +39 cmova ebx,eax  +42 dec ebx
constexpr char kInitTaskSystem[] =
    "48 89 5C 24 08 55 56 57 48 8D 6C 24 ?? 48 81 EC ?? ?? ?? ?? 8B D9 E8 ?? ?? ?? ?? 83 FB FF 75 ?? "
    "BB 04 00 00 00 3B C3 0F 47 D8 FF CB";

// 4.6.2 dropped the floor for count -1: it starts GetNumUsableThreads() - 1 workers, and clamps an
// explicit count to [4, usable].
//   +22 call GetNumUsableThreads  +27 cmp ebx,-1  +32 lea ebx,[rax-1]  +37 cmp ebx,4  +42 mov ebx,4
//   +49 cmp ebx,eax  +51 cmovg ebx,eax
constexpr char kInitTaskSystem462[] =
    "48 89 5C 24 08 55 56 57 48 8D 6C 24 ?? 48 81 EC ?? ?? ?? ?? 8B D9 E8 ?? ?? ?? ?? 83 FB FF 75 05 "
    "8D 58 FF EB ?? 83 FB 04 7D ?? BB 04 00 00 00 EB ?? 3B D8 0F 4F D8";

// GetNumUsableThreads: CPdxSysInfo on the stack, FillInfoFromSystem, then the logical count (a call
// to GetNativeSystemInfo) halved and compared with the physical cores. Its first instruction (6 bytes:
// mov [rsp+8],rbx; push rdi) is replaced by mov eax,N; ret.
constexpr char kNumUsableThreads[] =
    "48 89 5C 24 08 57 48 81 EC ?? ?? ?? ?? 48 8D 4C 24 ?? E8 ?? ?? ?? ?? 90 48 8D 4C 24 ?? E8 ?? ?? ?? ?? "
    "8B 9C 24 ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B F8 D1 EF 3B FB 0F 42 FB";

constexpr size_t kNumUsableThreadsPatched = 6;

// `floorFour` tells which InitTaskSystem it is: true when count -1 starts max(4, usable) - 1 workers
// (4.5.2-4.6.1), false when it starts usable - 1 (4.6.2).
inline uint8_t* LocateNumUsableThreads(const Image& img, std::string& error, bool* floorFour = nullptr) {
    uint8_t* init = FindOneOf(img, "InitTaskSystem", kInitTaskSystem, kInitTaskSystem462, error);
    if (!init)
        return nullptr;
    if (floorFour)
        *floorFour = MatchAt(init, Parse(kInitTaskSystem));
    uint8_t* usable = RelTarget(init + 23, init + 27);
    if (!MatchAt(usable, Parse(kNumUsableThreads))) {
        error = "InitTaskSystem's GetNumUsableThreads: unexpected code";
        return nullptr;
    }
    return usable;
}

} // namespace locate
