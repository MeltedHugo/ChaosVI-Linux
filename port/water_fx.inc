#pragma once

// 1.0.2.1 Full-World Water Coverage & Culling Overrides for Chaos VI (Climate Change)
// Uses PengVIn pre-boot call-site hooks (`hooks.stage_call`) gated by an atomic flag (`g_waterGate`)
// so there is zero overhead when Climate Change is inactive, and snapshots/restores WaterMgr cleanly.

#include <pengvin_mod.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

namespace waterfx {

constexpr uint32_t kBuildStamp = 1794606036u;
constexpr uint32_t kImageSize = 0x0B06D000u;

constexpr uint64_t kRvaWaterMgrPtr = 0x092DB3B0ull;
constexpr size_t kWaterQuadStride = 0x2Cull;
constexpr size_t kGridCellCount = 0xFF0u;  // 4080 cells
constexpr size_t kGridBytes = kGridCellCount * 12u;  // 0xBF40

constexpr float kPad = 64.0f;
constexpr float kVisRadius = 768.0f;  // clamp(64 + 512, 768, 16384)
constexpr float kHugeNeg = -1.0e20f;
constexpr float kHugePos = 1.0e20f;

struct __attribute__((packed)) GridCell {
    float minVal;
    float maxVal;
    int16_t count;
    uint16_t idx;
};
static_assert(sizeof(GridCell) == 12, "GridCell must be 12 bytes");

struct QuadCullFrame {
    uintptr_t rcx;
    uintptr_t rdx;
    uintptr_t r8;
};

template <typename T, size_t Cap = 16>
struct TlsStack {
    T items[Cap]{};
    size_t sp = 0;
    void push(const T& v) {
        if (sp < Cap) items[sp++] = v;
    }
    T pop() {
        if (sp > 0) return items[--sp];
        return T{};
    }
};

struct PadBoxes {
    static constexpr size_t Slots = 8;
    float minBox[Slots][4]{};
    float maxBox[Slots][4]{};
    uint32_t next = 0;
};

enum class Mode : int { Normal = 0, FullWorld = 1, NoWater = 2 };

alignas(8) inline uint64_t g_waterGate = 0;
alignas(8) inline uint64_t g_noWaterGate = 0;
inline bool g_hooksStaged = false;
inline bool g_noWaterHooksStaged = false;

inline std::mutex g_mtx;
inline bool g_hasSnap = false;
inline Mode g_mode = Mode::Normal;
inline uint64_t g_snapMgr = 0;
inline uint64_t g_snapQuads = 0;
inline uint16_t g_snapQuadCount = 0;
inline int g_oceanIdx = -1;
inline float g_oceanZ = 0.0f;
inline int16_t g_origOceanBounds[4]{};
inline std::vector<uint8_t> g_origQuads;
inline std::vector<uint8_t> g_origGrid;

inline bool validPtr(uintptr_t p) {
    return p >= 0x10000ull && p < 0x00007FFFFFFFFFFFull;
}

inline float boxDistSq2D(float cx, float cy, const float* bmin, const float* bmax) {
    float dx = 0.0f;
    if (bmin[0] > cx) dx = bmin[0] - cx;
    else if (cx > bmax[0]) dx = cx - bmax[0];
    float dy = 0.0f;
    if (bmin[1] > cy) dy = bmin[1] - cy;
    else if (cy > bmax[1]) dy = cy - bmax[1];
    return dx * dx + dy * dy;
}

// --- WaterQuadCullHook (0x02921600 -> 0x054a2a60) ---
inline thread_local TlsStack<QuadCullFrame> tls_quadCull;
inline thread_local PadBoxes tls_quadBoxes;

inline void beforeQuadCull(uintptr_t, pengvin_regs_t* regs) {
    if (!regs) return;
    const uintptr_t rdx = static_cast<uintptr_t>(regs->rdx);
    const uintptr_t r8 = static_cast<uintptr_t>(regs->r8);
    tls_quadCull.push({static_cast<uintptr_t>(regs->rcx), rdx, r8});
    if (validPtr(rdx) && validPtr(r8)) {
        const uint32_t s = tls_quadBoxes.next++ & (PadBoxes::Slots - 1);
        const float* inMin = reinterpret_cast<const float*>(rdx);
        const float* inMax = reinterpret_cast<const float*>(r8);
        float* outMin = tls_quadBoxes.minBox[s];
        float* outMax = tls_quadBoxes.maxBox[s];
        outMin[0] = inMin[0] - kPad;
        outMin[1] = inMin[1] - kPad;
        outMin[2] = inMin[2] - kPad;
        outMin[3] = inMin[3];
        outMax[0] = inMax[0] + kPad;
        outMax[1] = inMax[1] + kPad;
        outMax[2] = inMax[2] + kPad;
        outMax[3] = inMax[3];
        regs->rdx = reinterpret_cast<uint64_t>(outMin);
        regs->r8 = reinterpret_cast<uint64_t>(outMax);
    }
}

inline void afterQuadCull(uintptr_t, pengvin_regs_t* regs) {
    const QuadCullFrame f = tls_quadCull.pop();
    if (!regs || !validPtr(f.rcx) || !validPtr(f.rdx) || !validPtr(f.r8)) return;
    if (static_cast<uint32_t>(regs->rax) >= 3u) return;
    const float* ctx = reinterpret_cast<const float*>(f.rcx);
    const float* bmin = reinterpret_cast<const float*>(f.rdx);
    const float* bmax = reinterpret_cast<const float*>(f.r8);
    if (boxDistSq2D(ctx[2], ctx[3], bmin, bmax) <= kVisRadius * kVisRadius) {
        regs->rax = 8u;
    }
}

// --- WaterCullCtxInit (0x04e5f7d4 / 0x02920f0f / 0x00c4ad7f -> 0x00046740) ---
inline thread_local TlsStack<uintptr_t> tls_cullCtx;

inline void beforeCullCtx(uintptr_t, pengvin_regs_t* regs) {
    if (regs) tls_cullCtx.push(static_cast<uintptr_t>(regs->rcx));
}

inline void afterCullCtx(uintptr_t, pengvin_regs_t* regs) {
    const uintptr_t ctx = tls_cullCtx.pop();
    if (!regs || !validPtr(ctx)) return;
    uint8_t* base = reinterpret_cast<uint8_t*>(ctx);
    auto widenMin = [&](size_t off) {
        float* p = reinterpret_cast<float*>(base + off);
        const float v = *p;
        if (!std::isfinite(v) || v < kHugeNeg || v < kPad) *p = kPad;
    };
    auto widenMax = [&](size_t off) {
        float* p = reinterpret_cast<float*>(base + off);
        const float v = *p;
        if (!std::isfinite(v) || v > kHugePos || v > -kPad) *p = -kPad;
    };
    widenMin(0x230);
    widenMin(0x234);
    widenMax(0x23C);
    widenMin(0x240);
    widenMax(0x244);
    widenMin(0x248);
    widenMin(0x26C);
}

// --- WaterTileVis (0x04e60273 / 0x04e604ad -> 0x000461f0), skippable ---
inline thread_local PadBoxes tls_visBoxes;

inline void beforeTileVis(uintptr_t, pengvin_regs_t* regs) {
    if (!regs) return;
    regs->rax = 0;  // 0 = call original helper
    const uintptr_t rcx = static_cast<uintptr_t>(regs->rcx);
    const uintptr_t rdx = static_cast<uintptr_t>(regs->rdx);
    const uintptr_t r8 = static_cast<uintptr_t>(regs->r8);
    if (!validPtr(rcx) || !validPtr(rdx) || !validPtr(r8)) return;
    const float* tile = reinterpret_cast<const float*>(rcx);
    const float* bmin = reinterpret_cast<const float*>(rdx);
    const float* bmax = reinterpret_cast<const float*>(r8);
    if (boxDistSq2D(tile[2], tile[3], bmin, bmax) <= kVisRadius * kVisRadius) {
        regs->rax = 2u;  // skippable: skip original helper and return 2 (visible)
        return;
    }
    const uint32_t s = tls_visBoxes.next++ & (PadBoxes::Slots - 1);
    float* outMin = tls_visBoxes.minBox[s];
    float* outMax = tls_visBoxes.maxBox[s];
    outMin[0] = bmin[0] - kPad;
    outMin[1] = bmin[1] - kPad;
    outMin[2] = bmin[2] - kPad;
    outMin[3] = bmin[3];
    outMax[0] = bmax[0] + kPad;
    outMax[1] = bmax[1] + kPad;
    outMax[2] = bmax[2] + kPad;
    outMax[3] = bmax[3];
    regs->rdx = reinterpret_cast<uint64_t>(outMin);
    regs->r8 = reinterpret_cast<uint64_t>(outMax);
}

// --- WaterGpuBoundsHook (0x0089d8fd -> 0x0089db00) ---
inline thread_local TlsStack<uintptr_t> tls_gpuBounds;

inline void beforeGpuBounds(uintptr_t, pengvin_regs_t* regs) {
    if (regs) tls_gpuBounds.push(static_cast<uintptr_t>(regs->rcx));
}

inline void afterGpuBounds(uintptr_t, pengvin_regs_t* regs) {
    const uintptr_t p = tls_gpuBounds.pop();
    if (!regs || !validPtr(p)) return;
    float* b = reinterpret_cast<float*>(p);
    if (std::isfinite(b[0]) && std::isfinite(b[1]) && b[1] >= b[0]) {
        b[0] -= kPad;
        b[1] += kPad;
    }
}

// --- OceanTex2BoundsHook & OceanTex3BoundsHook (0x00ee5431 / 0x00ee5457) ---
inline thread_local TlsStack<uintptr_t> tls_texBounds;

inline void beforeTexBounds(uintptr_t, pengvin_regs_t* regs) {
    if (regs) tls_texBounds.push(static_cast<uintptr_t>(regs->rcx));
}

inline void afterTexBounds(uintptr_t, pengvin_regs_t* regs) {
    const uintptr_t p = tls_texBounds.pop();
    if (!regs || !validPtr(p)) return;
    uint32_t* out = reinterpret_cast<uint32_t*>(p);
    out[0] = 0xCE64E1C0u;  // -960,000,000.0f
    out[1] = 0xCC3EBC20u;  // -50,000,000.0f
    out[2] = 0x4E6E6B28u;  // 1,000,000,000.0f
    out[3] = 0x4E6E6B28u;  // 1,000,000,000.0f
}

inline bool memRead(const pengvin_host_api_t* host, uint64_t addr, void* out, size_t len) {
    return host && host->memory.read && addr >= 0x10000ull &&
           host->memory.read(static_cast<uintptr_t>(addr), static_cast<uint8_t*>(out), len);
}

inline bool memWrite(const pengvin_host_api_t* host, uint64_t addr, const void* in, size_t len) {
    return host && host->memory.write && addr >= 0x10000ull &&
           host->memory.write(static_cast<uintptr_t>(addr), static_cast<const uint8_t*>(in), len);
}

inline void logLine(const pengvin_host_api_t* host, uint8_t level, const char* msg) {
    if (!host || !host->log || !msg) return;
    host->log(host->ctx, level, pengvin_utf8_t{reinterpret_cast<const uint8_t*>(msg), std::strlen(msg)});
}

// --- Drought / NoWater inland river, lake, pool, and reflection hooks ---
inline void afterReturnZero(uintptr_t, pengvin_regs_t* regs) {
    if (regs) regs->rax = 0;
}

inline void afterReturnTwo(uintptr_t, pengvin_regs_t* regs) {
    if (regs) regs->rax = 2;
}

inline void beforeSkipEmitSlot(uintptr_t, pengvin_regs_t* regs) {
    if (!regs) return;
    const uintptr_t argPtr = static_cast<uintptr_t>(regs->rsp) + 0x30u;
    if (validPtr(argPtr)) {
        const uintptr_t slotPtr = *reinterpret_cast<const uintptr_t*>(argPtr);
        if (validPtr(slotPtr)) *reinterpret_cast<int32_t*>(slotPtr) = -1;
    }
    regs->rax = 1;
}

inline void registerHooks(const pengvin_host_api_t* host) {
    if (!host || !host->hooks.stage_call || !host->title_base) return;
    if (host->title_timestamp != kBuildStamp || host->title_image_size != kImageSize) {
        logLine(host, PENGVIN_LOG_INFO, "chaos: waterfx: skipping hooks (title build is not 1.0.2.1)");
        return;
    }
    struct HookSpec {
        const char* name;
        uint64_t siteRva;
        uint64_t targetRva;
        pengvin_hook_callback_fn before;
        pengvin_hook_callback_fn after;
        bool skippable;
    };
    const uintptr_t base = host->title_base;
    auto stageList = [&](const HookSpec* list, size_t count, const uint64_t* gate, const char* tag) -> int {
        int ok = 0;
        for (size_t i = 0; i < count; ++i) {
            const HookSpec& s = list[i];
            if (host->hooks.stage_call(host->hooks.ctx, base + s.siteRva, base + s.targetRva, s.before, s.after, 0, gate,
                                       s.skippable)) {
                ++ok;
            } else {
                char msg[160];
                std::snprintf(msg, sizeof(msg), "chaos: waterfx: failed staging %s %s at 0x%llX", tag, s.name,
                              static_cast<unsigned long long>(s.siteRva));
                logLine(host, PENGVIN_LOG_WARN, msg);
            }
        }
        return ok;
    };

    const HookSpec specs[] = {
        {"WaterQuadCull", 0x02921600ull, 0x054A2A60ull, beforeQuadCull, afterQuadCull, false},
        {"WaterCullCtxInit[Tiles]", 0x04E5F7D4ull, 0x00046740ull, beforeCullCtx, afterCullCtx, false},
        {"WaterCullCtxInit[Draw]", 0x02920F0Full, 0x00046740ull, beforeCullCtx, afterCullCtx, false},
        {"WaterCullCtxInit[Underwater]", 0x00C4AD7Full, 0x00046740ull, beforeCullCtx, afterCullCtx, false},
        {"WaterTileVis[512mTile]", 0x04E60273ull, 0x000461F0ull, beforeTileVis, nullptr, true},
        {"WaterTileVis[Quad]", 0x04E604ADull, 0x000461F0ull, beforeTileVis, nullptr, true},
        {"WaterGpuBounds", 0x0089D8FDull, 0x0089DB00ull, beforeGpuBounds, afterGpuBounds, false},
        {"OceanTex2Bounds", 0x00EE5431ull, 0x00EE5630ull, beforeTexBounds, afterTexBounds, false},
        {"OceanTex3Bounds", 0x00EE5457ull, 0x00EE56E0ull, beforeTexBounds, afterTexBounds, false},
    };
    constexpr size_t fullTotal = sizeof(specs) / sizeof(specs[0]);
    const int fullOk = stageList(specs, fullTotal, &g_waterGate, "FullWorld");
    g_hooksStaged = (fullOk == static_cast<int>(fullTotal));

    const HookSpec noWaterSpecs[] = {
        {"WaterUpdateVis", 0x00F6B036ull, 0x002E9480ull, nullptr, afterReturnZero, false},
        {"WaterRenderVis", 0x026225ECull, 0x002E9480ull, nullptr, afterReturnZero, false},
        {"EmitSlot[Near]", 0x000EAD26ull, 0x04F69C60ull, beforeSkipEmitSlot, nullptr, true},
        {"EmitSlot[LOD]", 0x001CD1FDull, 0x04F69C60ull, beforeSkipEmitSlot, nullptr, true},
        {"EmitSlot[Terr]", 0x04F6928Aull, 0x04F69C60ull, beforeSkipEmitSlot, nullptr, true},
        {"EmitSlot[Tile]", 0x04F69809ull, 0x04F69C60ull, beforeSkipEmitSlot, nullptr, true},
        {"EmitSlot[List2]", 0x05086D35ull, 0x04F69C60ull, beforeSkipEmitSlot, nullptr, true},
        {"WaterReflList1", 0x0291CB9Full, 0x0291CEE0ull, nullptr, afterReturnZero, false},
        {"WaterReflList2", 0x0291FEBAull, 0x0291CEE0ull, nullptr, afterReturnZero, false},
        {"CheckWaterDrw1", 0x007F0AECull, 0x007F0F00ull, nullptr, afterReturnTwo, false},
        {"CheckWaterDrw2", 0x007F0C08ull, 0x007F0F00ull, nullptr, afterReturnTwo, false},
        {"WaterTileMapQuery", 0x0520F1E5ull, 0x00355070ull, nullptr, afterReturnZero, false},
        {"WaterRiverProbe1", 0x000B4A30ull, 0x003553C0ull, nullptr, afterReturnZero, false},
        {"WaterRiverProbe2", 0x000B4D6Aull, 0x003553C0ull, nullptr, afterReturnZero, false},
        {"WaterRiverProbe3", 0x000B51FEull, 0x003553C0ull, nullptr, afterReturnZero, false},
        {"WaterRiverProbe4", 0x00682A34ull, 0x003553C0ull, nullptr, afterReturnZero, false},
        {"WaterRiverProbe5", 0x010A4B13ull, 0x003553C0ull, nullptr, afterReturnZero, false},
        {"WaterRiverProbe6", 0x0520F22Dull, 0x003553C0ull, nullptr, afterReturnZero, false},
        {"WaterRiverProbe7", 0x05584883ull, 0x003553C0ull, nullptr, afterReturnZero, false},
        {"WaterVolumeProbe", 0x000B4FE5ull, 0x050B4940ull, nullptr, afterReturnZero, false},
    };
    constexpr size_t noWaterTotal = sizeof(noWaterSpecs) / sizeof(noWaterSpecs[0]);
    const int noWaterOk = stageList(noWaterSpecs, noWaterTotal, &g_noWaterGate, "NoWater");
    g_noWaterHooksStaged = (noWaterOk == static_cast<int>(noWaterTotal));
    if (!g_hooksStaged || !g_noWaterHooksStaged) {
        char msg[128];
        std::snprintf(msg, sizeof(msg), "chaos: waterfx: partial hook staging (%d/%zu FullWorld, %d/%zu NoWater)",
                      fullOk, fullTotal, noWaterOk, noWaterTotal);
        logLine(host, PENGVIN_LOG_WARN, msg);
    }
}

inline bool ensureSnapshotLocked(const pengvin_host_api_t* host) {
    if (!host || !host->title_base || host->title_timestamp != kBuildStamp || host->title_image_size != kImageSize) {
        return false;
    }
    uint64_t mgr = 0;
    if (!memRead(host, static_cast<uint64_t>(host->title_base) + kRvaWaterMgrPtr, &mgr, sizeof(mgr)) || mgr < 0x10000ull) {
        return false;
    }
    uint64_t quads = 0;
    uint16_t count = 0;
    if (!memRead(host, mgr + 0x00ull, &quads, sizeof(quads)) || quads < 0x10000ull) return false;
    if (!memRead(host, mgr + 0x08ull, &count, sizeof(count)) || count == 0 || count >= 0x4000u) return false;

    if (g_hasSnap && g_snapMgr == mgr && g_snapQuads == quads && g_snapQuadCount == count && g_oceanIdx >= 0) {
        return true;
    }

    std::vector<uint8_t> grid(kGridBytes);
    if (!memRead(host, mgr + 0x138ull, grid.data(), grid.size())) return false;
    int active = 0;
    for (size_t i = 0; i < kGridCellCount; ++i) {
        int16_t cellCnt = 0;
        std::memcpy(&cellCnt, grid.data() + i * 12u + 8u, sizeof(cellCnt));
        if (cellCnt > 0) ++active;
    }
    if (active == 0) return false;

    std::vector<uint8_t> quadBuf(size_t(count) * kWaterQuadStride);
    if (!memRead(host, quads, quadBuf.data(), quadBuf.size())) return false;

    int bestIdx = -1;
    int64_t bestScore = -1;
    int16_t bestBounds[4]{};
    float bestZ = 0.0f;
    for (uint16_t i = 0; i < count; ++i) {
        const uint8_t* q = quadBuf.data() + size_t(i) * kWaterQuadStride;
        float z = 0.0f;
        std::memcpy(&z, q + 0x18, sizeof(z));
        if (!std::isfinite(z) || std::fabs(z) > 1.0f) continue;
        int16_t minX = 0, minY = 0, maxX = 0, maxY = 0;
        std::memcpy(&minX, q + 0x00, 2);
        std::memcpy(&minY, q + 0x02, 2);
        std::memcpy(&maxX, q + 0x04, 2);
        std::memcpy(&maxY, q + 0x06, 2);
        if (maxX <= minX || maxY <= minY) continue;
        int32_t alpha = 0;
        std::memcpy(&alpha, q + 0x08, 4);
        const uint8_t flags = q[0x1C];
        int64_t score = int64_t(maxX - minX) * int64_t(maxY - minY);
        if (flags == 0) score += 1000000000LL;
        if (std::fabs(z) < 0.05f) score += 500000000LL;
        if (alpha == -1) score += 250000000LL;
        if (score > bestScore) {
            bestScore = score;
            bestIdx = int(i);
            bestBounds[0] = minX;
            bestBounds[1] = minY;
            bestBounds[2] = maxX;
            bestBounds[3] = maxY;
            bestZ = z;
        }
    }
    if (bestIdx < 0) return false;

    g_snapMgr = mgr;
    g_snapQuads = quads;
    g_snapQuadCount = count;
    g_oceanIdx = bestIdx;
    g_oceanZ = bestZ;
    std::memcpy(g_origOceanBounds, bestBounds, sizeof(bestBounds));
    g_origQuads = std::move(quadBuf);
    g_origGrid = std::move(grid);
    g_hasSnap = true;
    return true;
}

inline void restoreNormalLocked(const pengvin_host_api_t* host) {
    __atomic_store_n(&g_waterGate, 0ull, __ATOMIC_RELEASE);
    __atomic_store_n(&g_noWaterGate, 0ull, __ATOMIC_RELEASE);
    if (g_mode != Mode::Normal && g_hasSnap && host && host->title_base) {
        uint64_t curMgr = 0, curQuads = 0;
        uint16_t curCount = 0;
        if (memRead(host, static_cast<uint64_t>(host->title_base) + kRvaWaterMgrPtr, &curMgr, 8) &&
            curMgr == g_snapMgr && memRead(host, curMgr + 0x00ull, &curQuads, 8) && curQuads == g_snapQuads &&
            memRead(host, curMgr + 0x08ull, &curCount, 2) && curCount == g_snapQuadCount &&
            g_origGrid.size() == kGridBytes) {
            if (g_mode == Mode::FullWorld) {
                (void)memWrite(host, g_snapQuads + uint64_t(g_oceanIdx) * kWaterQuadStride, g_origOceanBounds,
                               sizeof(g_origOceanBounds));
            } else if (g_mode == Mode::NoWater && g_origQuads.size() == size_t(g_snapQuadCount) * kWaterQuadStride) {
                (void)memWrite(host, g_snapQuads, g_origQuads.data(), g_origQuads.size());
            }
            (void)memWrite(host, g_snapMgr + 0x138ull, g_origGrid.data(), g_origGrid.size());
        }
    }
    g_mode = Mode::Normal;
}

inline bool setMode(const pengvin_host_api_t* host, Mode target, float* outBaseZ) {
    std::lock_guard<std::mutex> lk(g_mtx);
    if (target == Mode::Normal) {
        restoreNormalLocked(host);
        if (outBaseZ) *outBaseZ = g_hasSnap ? g_oceanZ : 0.0f;
        return true;
    }

    if (target == Mode::FullWorld && !g_hooksStaged) {
        if (outBaseZ) *outBaseZ = 0.0f;
        return false;
    }
    if (!ensureSnapshotLocked(host)) {
        if (outBaseZ) *outBaseZ = 0.0f;
        return false;
    }
    if (g_mode != Mode::Normal && g_mode != target) {
        restoreNormalLocked(host);
    }

    if (target == Mode::FullWorld) {
        const int16_t fullBounds[4] = {-20480, -20480, 20480, 20480};
        if (!memWrite(host, g_snapQuads + uint64_t(g_oceanIdx) * kWaterQuadStride, fullBounds, sizeof(fullBounds))) {
            return false;
        }
        std::vector<GridCell> fullGrid(kGridCellCount);
        for (size_t i = 0; i < kGridCellCount; ++i) {
            fullGrid[i] = GridCell{-1000.0f, 1000.0f, 1, static_cast<uint16_t>(g_oceanIdx)};
        }
        if (!memWrite(host, g_snapMgr + 0x138ull, fullGrid.data(), kGridBytes)) {
            (void)memWrite(host, g_snapQuads + uint64_t(g_oceanIdx) * kWaterQuadStride, g_origOceanBounds,
                           sizeof(g_origOceanBounds));
            return false;
        }
        __atomic_store_n(&g_waterGate, 1ull, __ATOMIC_RELEASE);
        g_mode = Mode::FullWorld;
    } else if (target == Mode::NoWater) {
        __atomic_store_n(&g_waterGate, 0ull, __ATOMIC_RELEASE);
        if (g_origGrid.size() != kGridBytes || g_origQuads.size() != size_t(g_snapQuadCount) * kWaterQuadStride) {
            return false;
        }
        std::vector<uint8_t> dryQuads = g_origQuads;
        const float dryZ = -500.0f;
        for (uint16_t i = 0; i < g_snapQuadCount; ++i) {
            uint8_t* q = dryQuads.data() + size_t(i) * kWaterQuadStride;
            std::memset(q + 0x00, 0, 8);  // collapse minX, minY, maxX, maxY
            std::memcpy(q + 0x18, &dryZ, sizeof(dryZ));
        }
        std::vector<GridCell> emptyGrid(kGridCellCount);
        std::memcpy(emptyGrid.data(), g_origGrid.data(), kGridBytes);
        for (size_t i = 0; i < kGridCellCount; ++i) {
            emptyGrid[i].count = 0;
        }
        if (!memWrite(host, g_snapQuads, dryQuads.data(), dryQuads.size())) return false;
        if (!memWrite(host, g_snapMgr + 0x138ull, emptyGrid.data(), kGridBytes)) {
            (void)memWrite(host, g_snapQuads, g_origQuads.data(), g_origQuads.size());
            return false;
        }
        __atomic_store_n(&g_noWaterGate, 1ull, __ATOMIC_RELEASE);
        g_mode = Mode::NoWater;
    }
    if (outBaseZ) *outBaseZ = g_oceanZ;
    return true;
}

inline void shutdown(const pengvin_host_api_t* host) {
    (void)setMode(host, Mode::Normal, nullptr);
}

}  // namespace waterfx
