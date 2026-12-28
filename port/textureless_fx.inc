#pragma once

// 1.0.2.1 GBuffer0 Albedo Override Hook for Chaos VI ("Textureless")
// Hooks MainRender -> GBufEnd (0x1415B4D8D -> 0x14359BC80) gated by g_texturelessGate.
// Follows Clear_50a5e80's exact clear + state-tracking sequence (0x11D clear -> 0x10E RT tracking).

#include <pengvin_mod.h>

#include <cstdint>
#include <cstring>

namespace texturelessfx {

constexpr uint32_t kBuildStamp = 1794606036u;
constexpr uint32_t kImageSize = 0x0B06D000u;

constexpr uint64_t kSiteGBufEndCall = 0x015B4D8Dull;
constexpr uint64_t kTargetGBufEnd = 0x0359BC80ull;
constexpr uint64_t kRvaGBuf0RtPtr = 0x09188B40ull;
constexpr uint64_t kRvaMaxResIdx = 0x0A943AB8ull;
constexpr uint64_t kRvaGetCmdList = 0x00188430ull;
constexpr uint64_t kRvaTransitionRes = 0x04DBCE00ull;
constexpr uint64_t kRvaFlushState = 0x04E34010ull;
constexpr uint64_t kRvaTrackStateA = 0x04DA9B00ull;
constexpr uint64_t kRvaTrackStateB = 0x04DBE2F0ull;

alignas(8) inline uint64_t g_texturelessGate = 0;
inline bool g_hookStaged = false;
inline uintptr_t g_titleBase = 0;

inline bool validPtr(uintptr_t p) {
    return p >= 0x10000ull && p < 0x00007FFFFFFFFFFFull;
}

inline void logLine(const pengvin_host_api_t* host, uint8_t level, const char* msg) {
    if (!host || !host->log || !msg) return;
    host->log(host->ctx, level, pengvin_utf8_t{reinterpret_cast<const uint8_t*>(msg), std::strlen(msg)});
}

// Runs immediately before GBufEnd (0x14359BC80) resolves & transitions GBuffer0..3 to SRV for deferred lighting.
inline void beforeGBufEnd(uintptr_t, pengvin_regs_t* regs) {
    const uintptr_t base = g_titleBase;
    if (!regs || !validPtr(base)) return;

    const uintptr_t r13 = static_cast<uintptr_t>(regs->r13);
    if (!validPtr(r13)) return;
    const uintptr_t ctx = *reinterpret_cast<const uintptr_t*>(r13);
    if (!validPtr(ctx)) return;
    if (*reinterpret_cast<const uint8_t*>(ctx + 0x1220Cu) != 1u) return;

    const uintptr_t rt = *reinterpret_cast<const uintptr_t*>(base + kRvaGBuf0RtPtr);
    if (!validPtr(rt)) return;
    const uintptr_t res = *reinterpret_cast<const uintptr_t*>(rt + 0x08u);
    if (!validPtr(res)) return;
    const uintptr_t rtvHandle = *reinterpret_cast<const uintptr_t*>(rt + 0x20u);
    if (rtvHandle == 0) return;

    struct SubresRange {
        uint32_t low;
        uint16_t high;
        uint16_t pad;
    } subres{};
    subres.low = *reinterpret_cast<const uint32_t*>(rt + 0x18u);
    subres.high = *reinterpret_cast<const uint16_t*>(rt + 0x1Cu);

    const uint16_t maxResIdx = *reinterpret_cast<const uint16_t*>(base + kRvaMaxResIdx);
    const uint16_t resIdx = *reinterpret_cast<const uint16_t*>(res + 0x12u);
    const bool tracked = static_cast<uint16_t>(resIdx - 1u) < maxResIdx;
    if (tracked) {
        *reinterpret_cast<uint8_t*>(ctx + 0x121A4u) = 1;
        using TransitionResFn = void(__attribute__((ms_abi))*)(
            uintptr_t cmdCtx, uint64_t param2, uintptr_t resource, void* range, uint16_t state);
        reinterpret_cast<TransitionResFn>(base + kRvaTransitionRes)(ctx, 0u, res, &subres, 0x11Du);
    }

    uintptr_t cmdlist = *reinterpret_cast<const uintptr_t*>(ctx + 0x127C8u);
    if (!validPtr(cmdlist)) {
        using GetCmdListFn = void(__attribute__((ms_abi))*)(uintptr_t drawCtx);
        reinterpret_cast<GetCmdListFn>(base + kRvaGetCmdList)(ctx + 0x12780u);
        cmdlist = *reinterpret_cast<const uintptr_t*>(ctx + 0x127C8u);
        if (!validPtr(cmdlist)) return;
    }

    using FlushStateFn = void(__attribute__((ms_abi))*)(uintptr_t drawCtx);
    reinterpret_cast<FlushStateFn>(base + kRvaFlushState)(ctx + 0x12780u);

    const uintptr_t vtbl = *reinterpret_cast<const uintptr_t*>(cmdlist);
    if (!validPtr(vtbl)) return;
    using ClearRtvFn = void(__attribute__((ms_abi))*)(
        uintptr_t cmdList, uintptr_t handle, const float* colorRgba, uint32_t numRects, const void* rects);
    auto clearRtv = *reinterpret_cast<const ClearRtvFn*>(vtbl + 0x1A0u);
    if (!clearRtv) return;

    alignas(16) static constexpr float kGreyAlbedo[4] = {0.35f, 0.35f, 0.35f, 0.0f};
    clearRtv(cmdlist, rtvHandle, kGreyAlbedo, 0u, nullptr);

    if (tracked) {
        const uint32_t frameIdx = *reinterpret_cast<const uint32_t*>(ctx + 0x12190u);
        const uint32_t cmdIdx = *reinterpret_cast<const uint32_t*>(ctx + 0x12194u);
        using TrackAFn = void(__attribute__((ms_abi))*)(
            uint32_t frameIdx, uint32_t cmdIdx, uintptr_t resource, void* range, uint16_t state);
        using TrackBFn = void(__attribute__((ms_abi))*)(
            uintptr_t cmdCtx, uintptr_t resource, void* range, uint16_t state);
        reinterpret_cast<TrackAFn>(base + kRvaTrackStateA)(frameIdx, cmdIdx, res, &subres, 0x10Eu);
        reinterpret_cast<TrackBFn>(base + kRvaTrackStateB)(ctx, res, &subres, 0x10Eu);
    }
}

inline void registerHooks(const pengvin_host_api_t* host) {
    g_hookStaged = false;
    g_titleBase = 0;
    __atomic_store_n(&g_texturelessGate, 0ull, __ATOMIC_RELEASE);
    if (!host || !host->hooks.stage_call || !host->title_base) return;
    if (host->title_timestamp != kBuildStamp || host->title_image_size != kImageSize) {
        logLine(host, PENGVIN_LOG_INFO, "chaos: texturelessfx: skipping hook (title build is not 1.0.2.1)");
        return;
    }
    g_titleBase = host->title_base;
    g_hookStaged = host->hooks.stage_call(
        host->hooks.ctx, g_titleBase + kSiteGBufEndCall, g_titleBase + kTargetGBufEnd,
        beforeGBufEnd, nullptr, 0, &g_texturelessGate, false);
    if (!g_hookStaged) {
        logLine(host, PENGVIN_LOG_WARN, "chaos: texturelessfx: failed staging GBufEnd hook");
    }
}

inline bool isAvailable() {
    return g_hookStaged && validPtr(g_titleBase);
}

inline bool setEnabled(bool on) {
    if (!isAvailable()) {
        __atomic_store_n(&g_texturelessGate, 0ull, __ATOMIC_RELEASE);
        return false;
    }
    __atomic_store_n(&g_texturelessGate, on ? 1ull : 0ull, __ATOMIC_RELEASE);
    return true;
}

inline void shutdown() {
    __atomic_store_n(&g_texturelessGate, 0ull, __ATOMIC_RELEASE);
}

}  // namespace texturelessfx
