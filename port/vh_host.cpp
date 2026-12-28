// ViceHook native PengVIn Linux Mod ABI v1 host layer.
// Connects ViceMenu and the vendored Lua 5.4.7 host directly to pengvin_mod.h
// (natives, overlay, input, memory, fibers, log/toast) with zero Win32 dependencies.

#include <pengvin_mod.h>
#include <main.h>
#include "vk_compat.h"
#include "vulkan_fx.inc"
#include "water_fx.inc"
#include "textureless_fx.inc"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <errno.h>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

extern "C" {
void chaos_init_once();
void chaos_tick(double dt);
void chaos_on_key(uint8_t vk, bool down, uint16_t repeats, uint8_t modifiers);
void chaos_shutdown();
void chaos_bridge_stop_game_relays();
void vh_host_tick();
}

namespace {

constexpr uint32_t kHookVersion = 0x001C01u;  // 0.28.1
constexpr uint32_t kBuild1021 = 1794606036u;
constexpr uint64_t kPinRva = 0x381A110ull;
constexpr uint64_t kUnpinRva = 0x205D410ull;
constexpr uint64_t kObjectTask = 0x5A67CA801EB43EC7ull;
constexpr uint64_t kVehicleTask = 0xB160382E3F59FF92ull;
constexpr uint64_t kPedTask = 0x50C400F33D4A0D55ull;
constexpr uint64_t kGiveTask = 0x8DD851918FCDCCA4ull;
constexpr uint64_t kCreateObject = 0xB5D931480F975EE7ull;
constexpr uint64_t kCreateVehicle = 0xE964952958DEF7B3ull;
constexpr uint64_t kCreatePed = 0x84FAC91ED5FE7B56ull;
constexpr uint64_t kSetEntityVisible = 0x37B27ED0E86B4B03ull;
constexpr uint64_t kGiveItem = 0xF6B90B9A3B4F8493ull;
constexpr int kMaxFrames = 300;

// ---- Global host state ----------------------------------------------------

std::atomic<const pengvin_host_api_t*> g_host{nullptr};
std::string g_data_dir;
std::string g_mod_dir;

std::atomic<bool> g_initialized{false};
std::atomic<bool> g_shutting_down{false};
std::atomic<int> g_fpsLimit{0};
std::atomic<bool> g_fpsHold{false};
std::atomic<bool> g_in_fiber{false};
std::atomic<uint64_t> g_active_fiber{0};

std::atomic<float> g_overlay_w{1920.0f};
std::atomic<float> g_overlay_h{1080.0f};
std::atomic<float> g_base_text_h{18.0f};

const auto g_start_time = std::chrono::steady_clock::now();

bool hasAbiV12(const pengvin_host_api_t* h) {
    return h && h->size >= offsetof(pengvin_host_api_t, natives_ext) + sizeof(h->natives_ext);
}

std::string utf8ToStr(pengvin_utf8_t u) {
    if (!u.data || u.len == 0) return {};
    return std::string(reinterpret_cast<const char*>(u.data), u.len);
}

pengvin_utf8_t strToUtf8(const char* s) {
    if (!s) return pengvin_utf8_t{nullptr, 0};
    return pengvin_utf8_t{reinterpret_cast<const uint8_t*>(s), std::strlen(s)};
}

pengvin_utf8_t strToUtf8(const std::string& s) {
    return pengvin_utf8_t{reinterpret_cast<const uint8_t*>(s.data()), s.size()};
}

void vhLog(const char* fmt, ...) {
    char buf[512];
    va_list a;
    va_start(a, fmt);
    vsnprintf(buf, sizeof(buf), fmt, a);
    va_end(a);
    logLine(buf);
}

int copyStr(const char* src, char* out, int cap) {
    if (!src) src = "";
    int len = static_cast<int>(std::strlen(src));
    if (out && cap > 0) {
        int n = std::min(len, cap - 1);
        std::memcpy(out, src, static_cast<size_t>(n));
        out[n] = '\0';
    }
    return len;
}

// ---- Native call scratchpad (script thread only) --------------------------

uint64_t g_native_hash = 0;
uint64_t g_native_args[32] = {};
size_t g_native_argc = 0;
uint64_t g_native_results[16] = {};

// ---- Thread-safe input queue & consumption state --------------------------

struct KeyEvent {
    uint8_t vk;
    bool down;
    uint16_t repeats;
    uint8_t modifiers;
};

std::mutex g_input_mutex;
std::vector<KeyEvent> g_key_queue;

std::atomic<bool> g_menu_open{false};
std::atomic<bool> g_text_input{false};
std::atomic<uint8_t> g_open_vks[2] = {PENGVIN_VK_F4, 0};
std::array<std::atomic<bool>, 256> g_nav_vks{};
std::array<std::atomic<bool>, 256> g_consumed_down{};
std::array<std::atomic<bool>, 256> g_key_down{};

std::mutex g_pad_mutex;
pengvin_pad_t g_pads[4]{};
bool g_pad_connected[4]{};
uint32_t g_prev_pad_buttons = 0;
std::atomic<int> g_last_pad_kind{0};

std::atomic<uint32_t> g_mouse_buttons{0};
std::atomic<int32_t> g_mouse_wheel{0};
std::atomic<bool> g_mouse_blocked{false};

void initDefaultNavKeys() {
    for (auto& a : g_nav_vks) a.store(false, std::memory_order_relaxed);
    constexpr uint8_t defaults[] = {
        PENGVIN_VK_F4, PENGVIN_VK_ESCAPE,
        PENGVIN_VK_UP, PENGVIN_VK_DOWN, PENGVIN_VK_LEFT, PENGVIN_VK_RIGHT,
        PENGVIN_VK_RETURN, PENGVIN_VK_BACK, PENGVIN_VK_HOME, PENGVIN_VK_END,
        PENGVIN_VK_NUMPAD8, PENGVIN_VK_NUMPAD2, PENGVIN_VK_NUMPAD4, PENGVIN_VK_NUMPAD6,
        PENGVIN_VK_NUMPAD5, PENGVIN_VK_NUMPAD0, PENGVIN_VK_MULTIPLY, PENGVIN_VK_DIVIDE,
    };
    for (uint8_t vk : defaults) g_nav_vks[vk].store(true, std::memory_order_relaxed);
    g_open_vks[0].store(PENGVIN_VK_F4, std::memory_order_relaxed);
    g_open_vks[1].store(0, std::memory_order_relaxed);
}

void enqueueKey(uint8_t vk, bool down, uint16_t repeats, uint8_t modifiers) {
    std::lock_guard<std::mutex> lk(g_input_mutex);
    if (g_key_queue.size() < 256) {
        g_key_queue.push_back(KeyEvent{vk, down, repeats, modifiers});
    }
}

// ---- Double-buffered 2D overlay draw list ---------------------------------

struct DrawCmd {
    enum Kind : uint8_t { Rect, Outline, Line, Poly, Text, Image, ImageAdd, ImagePart, Gradient, ClipBegin, ClipEnd } kind = Rect;
    float x = 0, y = 0, w = 0, h = 0;
    float sx = 0, sy = 0, sw = 0, sh = 0;
    float size = 0;
    float thickness = 1.0f;
    uint32_t rgba = 0;
    uint32_t rgba2 = 0;
    int align = 0;
    int font = 0;
    int tex_id = -1;
    std::string text;
    std::vector<float> poly;
};

std::mutex g_build_mutex;
std::vector<DrawCmd> g_build_cmds;
std::mutex g_draw_mutex;
std::vector<DrawCmd> g_render_cmds;

struct DrawLayer {
    bool used = false;
    std::vector<DrawCmd> cmds;
};
constexpr size_t kMaxLayers = 1024;
constexpr size_t kMaxLayerCmds = 65536;
std::mutex g_layer_mutex;
std::vector<DrawLayer> g_layers;
thread_local int g_recording_layer = 0;
thread_local std::vector<DrawCmd> g_recording_cmds;

void emitDrawCmd(DrawCmd cmd) {
    if (g_recording_layer > 0) {
        if (g_recording_cmds.size() < kMaxLayerCmds) {
            g_recording_cmds.push_back(std::move(cmd));
        }
        return;
    }
    std::lock_guard<std::mutex> lk(g_build_mutex);
    g_build_cmds.push_back(std::move(cmd));
}

constexpr size_t kMaxTextStyles = 256;
std::mutex g_style_mutex;
std::vector<VhTextStyle> g_styles;

struct TexEntry {
    bool is_pixels = false;
    bool released = false;
    std::string path;
    int width = 0, height = 0;
    uint32_t canvas_id = 0;
    uint64_t upload_gen = 0;
    uint64_t uploaded_gen = 0;
    std::vector<uint8_t> rgba;
};

std::mutex g_tex_mutex;
std::vector<TexEntry> g_textures;

bool finiteCoord(float v) { return std::isfinite(v) && std::fabs(v) <= 1e6f; }

void unpackRgba(uint32_t rgba, float& r, float& g, float& b, float& a) {
    r = static_cast<float>((rgba >> 24) & 0xFFu) / 255.0f;
    g = static_cast<float>((rgba >> 16) & 0xFFu) / 255.0f;
    b = static_cast<float>((rgba >> 8) & 0xFFu) / 255.0f;
    a = static_cast<float>(rgba & 0xFFu) / 255.0f;
}

std::string resolveAssetPath(const char* raw) {
    if (!raw || !*raw) return {};
    std::string rel(raw);
    for (char& c : rel) {
        if (c == '\\') c = '/';
    }
    fs::path p(rel);
    if (p.is_absolute()) return p.string();
    std::error_code ec;
    if (!g_data_dir.empty()) {
        fs::path cand = fs::path(g_data_dir) / p;
        if (fs::is_regular_file(cand, ec)) return cand.string();
    }
    if (!g_mod_dir.empty()) {
        fs::path cand = fs::path(g_mod_dir) / p;
        if (fs::is_regular_file(cand, ec)) return cand.string();
    }
    return {};
}

// ---- PengVIn guarded memory & Win64 engine call helpers -------------------

bool readable(uint64_t p, size_t n) {
    const auto* h = g_host.load(std::memory_order_acquire);
    if (!h || !h->memory.is_readable || p < 0x10000ull || p + n < p) return false;
    return h->memory.is_readable(static_cast<uintptr_t>(p), n);
}

bool rd(uint64_t p, void* out, size_t n) {
    const auto* h = g_host.load(std::memory_order_acquire);
    if (!h || !h->memory.read || p < 0x10000ull || p + n < p) return false;
    return h->memory.read(static_cast<uintptr_t>(p), static_cast<uint8_t*>(out), n);
}

bool wr(uint64_t p, const void* data, size_t n) {
    const auto* h = g_host.load(std::memory_order_acquire);
    if (!h || !h->memory.write || p < 0x10000ull || p + n < p) return false;
    return h->memory.write(static_cast<uintptr_t>(p), static_cast<const uint8_t*>(data), n);
}

uint64_t rd64(uint64_t p) { uint64_t v = 0; return rd(p, &v, 8) ? v : 0; }
uint32_t rd32(uint64_t p) { uint32_t v = 0; return rd(p, &v, 4) ? v : 0; }

bool callWin64(uint64_t fn, const uint64_t* args, size_t argc, uint64_t* out_rax = nullptr) {
    const auto* h = g_host.load(std::memory_order_acquire);
    if (!h || !h->memory.call_win64 || fn < 0x10000ull) return false;
    uint64_t rax = 0;
    uint32_t sig = 0;
    if (!h->memory.call_win64(static_cast<uintptr_t>(fn), args, argc, &rax, &sig)) return false;
    if (out_rax) *out_rax = rax;
    return true;
}

bool inTitleImage(uint64_t addr) {
    const auto* h = g_host.load(std::memory_order_acquire);
    if (!h || !h->title_base || !h->title_image_size) return false;
    uint64_t base = static_cast<uint64_t>(h->title_base);
    return addr >= base && addr < base + static_cast<uint64_t>(h->title_image_size);
}

uint64_t activeScriptProgram() {
    const auto* h = g_host.load(std::memory_order_acquire);
    if (!h || !h->memory.title_tls_block) return 0;
    uint64_t blk = static_cast<uint64_t>(h->memory.title_tls_block());
    if (!blk) return 0;
    uint64_t ctx = rd64(blk + 0x1478ull);
    if (!ctx) return 0;
    uint64_t vt = rd64(ctx);
    if (!inTitleImage(vt)) return 0;
    uint64_t f4 = rd64(vt + 0x20ull);
    if (!inTitleImage(f4)) return 0;
    uint64_t prog = 0;
    uint64_t args[1] = {ctx};
    if (!callWin64(f4, args, 1, &prog) || !prog) return 0;
    uint32_t count = rd32(prog + 0x144ull);
    uint64_t tab = rd64(prog + 0x148ull);
    if (!count || !readable(tab, 24)) return 0;
    return prog;
}

uint32_t tokenFor(uint64_t typeHash) {
    uint64_t prog = activeScriptProgram();
    if (!prog) return 0;
    static uint64_t cProg = 0, cHash = 0;
    static uint32_t cTok = 0;
    if (prog == cProg && typeHash == cHash) return cTok;
    uint64_t tab = rd64(prog + 0x148ull);
    uint32_t count = rd32(prog + 0x144ull);
    for (uint32_t i = 0; i < count && i < 64; ++i) {
        uint64_t e = tab + i * 24ull;
        if (!readable(e, 24)) break;
        uint64_t mod = rd64(e);
        uint64_t recs = mod ? rd64(mod + 0x30ull) : 0;
        uint32_t base = rd32(e + 0x10ull), end = rd32(e + 0x14ull);
        if (!recs || end <= base || end - base > 200000) continue;
        for (uint32_t first = base; first < end; first += 1024) {
            uint32_t n = std::min<uint32_t>(1024, end - first);
            uint64_t blk = recs + uint64_t(first - base) * 136ull;
            if (!readable(blk, size_t(n) * 136ull)) break;
            for (uint32_t t = 0; t < n; ++t) {
                uint64_t hval = rd64(blk + uint64_t(t) * 136ull + 0x10ull);
                if (hval == typeHash) {
                    cProg = prog;
                    cHash = typeHash;
                    cTok = first + t;
                    return cTok;
                }
            }
        }
    }
    return 0;
}

uint64_t resolveStrong(uint32_t handle) {
    const auto* h = g_host.load(std::memory_order_acquire);
    if (!h || !h->memory.title_tls_block) return 0;
    uint64_t blk = static_cast<uint64_t>(h->memory.title_tls_block());
    uint64_t heap = blk ? rd64(blk + 0x1470ull) : 0;
    if (!heap) return 0;
    uint64_t slots = rd64(heap + 0x1610ull);
    uint32_t stride = rd32(heap + 0x161Cull);
    if (!slots || stride < 8 || stride > 0x1000) return 0;
    return rd64(slots + uint64_t((handle >> 4) & 0xFFFFFFu) * stride) & 0x00FFFFFFFFFFFFFFull;
}

bool engineCall(uint64_t base, uint64_t rva, void* a, void* b) {
    uint64_t args[2] = {reinterpret_cast<uint64_t>(a), reinterpret_cast<uint64_t>(b)};
    return callWin64(base + rva, args, 2);
}

bool onScriptThread() {
    const auto* h = g_host.load(std::memory_order_acquire);
    return h && h->natives.on_script_thread && h->natives.on_script_thread();
}

uint64_t spawnBase(const char* what) {
    if (!onScriptThread()) {
        vhLog("%s: refused: must run on script thread", what);
        return 0;
    }
    if (getGameVersion() != kBuild1021) {
        vhLog("%s: spawning only knows build 1.0.2.1 (this is %u)", what, getGameVersion());
        return 0;
    }
    uint64_t base = reinterpret_cast<uint64_t>(getGameBase());
    if (!base) vhLog("%s: title image not mapped", what);
    return base;
}

bool yieldFiberFrame(double ms) {
    if (g_recording_layer > 0) layerEnd();
    const auto* h = g_host.load(std::memory_order_acquire);
    if (!g_in_fiber.load(std::memory_order_acquire) || !h || !hasAbiV12(h) || !h->fibers.wait) return false;
    return h->fibers.wait(h->fibers.ctx, ms);
}

BOOL finishTask(uint64_t base, uint64_t task, Entity* out, const char* what) {
    if (out) *out = Entity{};
    uint64_t holder[4] = {};
    if (!readable(task, 0x40) || !engineCall(base, kPinRva, holder, reinterpret_cast<void*>(task)) ||
        !static_cast<uint32_t>(holder[0])) {
        vhLog("%s: create native gave no task it could hold", what);
        return FALSE;
    }
    uint64_t q[8] = {};
    for (int frame = 0; frame < kMaxFrames; ++frame) {
        uint64_t at = resolveStrong(static_cast<uint32_t>(holder[0]));
        if (at && rd(at, q, sizeof(q)) && ((q[2] >> 16) & 0xFF) == 5) {
            engineCall(base, kUnpinRva, holder, nullptr);
            if (q[4]) {
                vhLog("%s: title refused request", what);
                return FALSE;
            }
            if (!out) return TRUE;
            std::memcpy(out, &q[5], sizeof(Entity));
            return out->valid() ? TRUE : FALSE;
        }
        if (!yieldFiberFrame(0.0)) {
            engineCall(base, kUnpinRva, holder, nullptr);
            vhLog("%s: async task needs a script fiber to wait across frames", what);
            return FALSE;
        }
    }
    engineCall(base, kUnpinRva, holder, nullptr);
    vhLog("%s: not done after %d frames", what, kMaxFrames);
    return FALSE;
}

// ---- One-shot fiber runner ------------------------------------------------

struct FiberTask {
    void (*fn)(void*);
    void* user;
};

void fiberEntry(uintptr_t raw) {
    auto* task = reinterpret_cast<FiberTask*>(raw);
    if (!task) return;
    g_in_fiber.store(true, std::memory_order_release);
    if (!g_shutting_down.load(std::memory_order_acquire) && task->fn) {
        try {
            task->fn(task->user);
        } catch (...) {
        }
    }
    g_in_fiber.store(false, std::memory_order_release);
    g_active_fiber.store(0, std::memory_order_release);
    delete task;
}

// ---- Map markers (blips) --------------------------------------------------

constexpr uint64_t kBlipAddForCoords = 0x09692FFDAAB262ACull;
constexpr uint64_t kSetBlipCoords = 0x1DC2B631B0098B0Aull;
constexpr uint64_t kRemoveBlip = 0xB8555AB50D3C3625ull;
constexpr uint64_t kDoesEntityExist = 0xD1F0E9882BD42914ull;
constexpr uint64_t kGetEntityCoords = 0x6C660BB25792A0F9ull;
constexpr uint64_t kBlipLabel = 0xDDBB343E2839E45Eull;

struct Marker {
    int id;
    Entity on;
    uint32_t modifier;
};
std::vector<Marker> g_markers;

auto markerFind(int id) {
    return std::find_if(g_markers.begin(), g_markers.end(), [id](const Marker& m) { return m.id == id; });
}

bool markerTo(int id, Vector3 pos) {
    uint64_t cells[3] = {static_cast<uint32_t>(id), 0, 0};
    std::memcpy(&cells[1], &pos, 16);
    nativeInit(kSetBlipCoords);
    for (uint64_t c : cells) nativePush64(c);
    return (nativeCall()[0] & 0xFF) != 0;
}

bool entityAt(Entity e, Vector3* out) {
    nativeInit(kDoesEntityExist);
    nativePush64(e.a);
    nativePush64(e.b);
    if (!(nativeCall()[0] & 0xFF)) return false;
    nativeInit(kGetEntityCoords);
    nativePush64(e.a);
    nativePush64(e.b);
    nativePush64(0);
    std::memcpy(out, nativeCall(), 16);
    return true;
}

bool markerGone(int id) {
    uint64_t cell = static_cast<uint32_t>(id);
    nativeInit(kRemoveBlip);
    nativePush64(reinterpret_cast<uint64_t>(&cell));
    nativeCall();
    return static_cast<uint32_t>(cell) == 0;
}

int markerAdd(const char* what, Vector3 pos, uint32_t style, Entity on) {
    if (!style) style = VH_MARKER_WAYPOINT;
    uint64_t cells[3] = {style, 0, 0};
    std::memcpy(&cells[1], &pos, 16);
    nativeInit(kBlipAddForCoords);
    for (uint64_t c : cells) nativePush64(c);
    const int id = static_cast<int>(nativeCall()[0]);
    if (id) g_markers.push_back({id, on, 0});
    else vhLog("%s: title made no marker for style 0x%08X", what, style);
    return id;
}

void mapMarkersDrop() {
    for (const Marker& m : g_markers) markerGone(m.id);
    g_markers.clear();
}

// ---- Vehicle parts (build 1.0.2.1 decoded from add-a-part handler) --------

struct VehPartsCode {
    uint64_t lock, lockFn, unlockFn;
    uint64_t lookup;
    uint32_t objId;
    uint64_t comp;
    uint64_t catalogue, recordBase;
    uint64_t apply;
    uint64_t remove;
    uint32_t count, list, pendingAdd, pendingRemove;
};

uint64_t rel32(uint64_t insn, int len) {
    int32_t disp = 0;
    if (!rd(insn + static_cast<uint64_t>(len - 4), &disp, 4)) return 0;
    return insn + static_cast<uint64_t>(len) + static_cast<int64_t>(disp);
}

uint64_t findBytes(uint64_t from, size_t n, const char* bytes, size_t len) {
    if (n > 0x200 || len > n) return 0;
    uint8_t buf[0x200];
    if (!rd(from, buf, n)) return 0;
    for (size_t i = 0; i + len <= n; ++i) {
        if (std::memcmp(buf + i, bytes, len) == 0) return from + i;
    }
    return 0;
}
#define FIND_B(from, n, lit) findBytes((from), (n), (lit), sizeof(lit) - 1)

bool decodeVehParts(uint64_t h, VehPartsCode* d) {
    uint8_t b0 = 0;
    if (!h || !rd(h, &b0, 1) || b0 == 0xE9 || b0 == 0xFF) return false;
    uint64_t p = FIND_B(h, 0x30, "\x48\x8D\x3D");
    uint8_t chk[16] = {};
    if (!p || !rd(p, chk, 16) || chk[7] != 0x48 || chk[10] != 0xE8) return false;
    d->lock = rel32(p, 7);
    d->lockFn = rel32(p + 10, 5);

    p = FIND_B(h, 0x50, "\xC5\xF8\x29\x01\xE8");
    uint64_t tail = FIND_B(h, 0x60, "\x5F\x5E\xE9");
    if (!p || !tail) return false;
    uint64_t add = rel32(p + 4, 5);
    d->unlockFn = rel32(tail + 2, 5);

    p = FIND_B(add, 0x30, "\x89\xD6\xE8");
    if (!p) return false;
    d->lookup = rel32(p + 2, 5);

    p = FIND_B(add, 0x40, "\x8B\x88");
    if (!p || !rd(p, chk, 12) || chk[6] != 0xE8) return false;
    std::memcpy(&d->objId, chk + 2, 4);
    d->comp = rel32(p + 6, 5);

    p = FIND_B(add, 0x50, "\x89\xF2\x48\x83\xC4");
    if (!p || !rd(p, chk, 12) || chk[6] != 0x5E || chk[7] != 0xE9) return false;
    uint64_t partAdd = rel32(p + 7, 5);

    if (!rd(partAdd, chk, 8) || std::memcmp(chk + 2, "\x48\x8B\x05", 3) != 0) return false;
    d->catalogue = rel32(partAdd + 2, 7);

    p = FIND_B(partAdd, 0x50, "\x4C\x8B\x15");
    if (!p) return false;
    d->recordBase = rel32(p, 7);
    if (!FIND_B(partAdd, 0x40, "\x44\x8B\x40\x14") || !FIND_B(partAdd, 0x40, "\x4C\x8B\x48\x18") ||
        !FIND_B(partAdd, 0x60, "\x39\x56\x20") || !FIND_B(partAdd, 0xD0, "\x80\x78\x19\x01"))
        return false;

    p = FIND_B(partAdd, 0xD0, "\x41\xB1\x01\x5F\x5E\xE9");
    if (!p) return false;
    d->apply = rel32(p + 5, 5);

    p = FIND_B(d->apply, 0x40, "\x8B\x89");
    uint64_t q = FIND_B(d->apply, 0x40, "\x48\x8B\x96");
    uint64_t r = FIND_B(d->apply, 0x50, "\x48\x8B\x86");
    uint64_t s = r ? FIND_B(r + 7, 0x50, "\x48\x8B\x86") : 0;
    if (!p || !q || !r || !s) return false;
    d->count = rd32(p + 2);
    d->list = rd32(q + 3);
    d->pendingRemove = rd32(r + 3);
    d->pendingAdd = rd32(s + 3);
    if (d->list != d->count + 4 || d->pendingRemove != d->pendingAdd + 8) return false;

    uint64_t base = reinterpret_cast<uint64_t>(getGameBase());
    d->remove = base + 0x3D1E200ull;
    uint8_t rsig[4] = {};
    if (!rd(d->remove, rsig, 4) || std::memcmp(rsig, "\x41\x57\x41\x56", 4) != 0) d->remove = 0;
    return true;
}

VehPartsCode g_vp{};
int g_vpState = 0;

bool vpReady() {
    if (!g_vpState) {
        if (getGameVersion() == kBuild1021 && getGameBase()) {
            uint64_t h = reinterpret_cast<uint64_t>(getGameBase()) + 0x4A7E390ull;
            g_vpState = readable(h, 0x80) && decodeVehParts(h, &g_vp) ? 1 : -1;
        } else {
            g_vpState = -1;
        }
    }
    return g_vpState > 0;
}

constexpr uint32_t kMaxList = 4096;
uint32_t vpIdOf(uint64_t record) { return rd32(record + 0x20ull); }

uint64_t vpCompOf(const Entity& v) {
    uint64_t obj = 0;
    uint64_t arg0[1] = {reinterpret_cast<uint64_t>(&v)};
    if (!callWin64(g_vp.lookup, arg0, 1, &obj) || !obj) return 0;
    uint32_t oid = rd32(obj + g_vp.objId);
    uint64_t comp = 0;
    uint64_t arg1[1] = {oid};
    if (!callWin64(g_vp.comp, arg1, 1, &comp)) return 0;
    return comp;
}

uint64_t vpRecordOf(uint32_t id) {
    uint64_t cat = rd64(g_vp.catalogue);
    uint64_t base = rd64(g_vp.recordBase);
    if (!cat || !base || !id) return 0;
    uint32_t n = rd32(cat + 0x14ull);
    uint64_t offs = rd64(cat + 0x18ull);
    if (!offs || n > 1000000u) return 0;
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t off = rd32(offs + uint64_t(i) * 4ull);
        uint64_t rec = off ? base + off : 0;
        if (rec && vpIdOf(rec) == id) return rec;
    }
    return 0;
}

struct VpMarked {
    uint64_t rec[kMaxList];
    uint8_t was[kMaxList];
    uint32_t n = 0;
};
VpMarked g_vpMarked;

void vpMark(VpMarked& m, uint64_t rec) {
    if (!rec || m.n >= kMaxList) return;
    uint8_t cur = 0;
    if (!rd(rec + 0x19ull, &cur, 1) || cur == 1) return;
    uint8_t one = 1;
    if (!wr(rec + 0x19ull, &one, 1)) return;
    m.rec[m.n] = rec;
    m.was[m.n] = cur;
    m.n++;
}

void vpUnmark(VpMarked& m) {
    while (m.n) {
        m.n--;
        wr(m.rec[m.n] + 0x19ull, &m.was[m.n], 1);
    }
}

int vpReadParts(const Entity& v, uint32_t* out, int cap) {
    uint64_t lockArg[1] = {g_vp.lock};
    if (!callWin64(g_vp.lockFn, lockArg, 1)) return -1;
    int r = -1;
    uint64_t comp = vpCompOf(v);
    if (comp) {
        uint32_t n = rd32(comp + g_vp.count);
        if (n <= kMaxList) {
            uint64_t list = rd64(comp + g_vp.list);
            int got = 0;
            auto put = [&](uint32_t id) {
                for (int i = 0; i < got && i < cap; ++i)
                    if (out[i] == id) return;
                if (got < cap) out[got] = id;
                got++;
            };
            auto readWaiting = [&](uint32_t at, std::vector<uint64_t>& recs) {
                uint64_t o = rd64(comp + at);
                if (!o) return;
                uint32_t c = rd32(o + 0xCull);
                if (c > kMaxList) return;
                recs.resize(c);
                for (uint32_t i = 0; i < c; ++i) recs[i] = rd64(o + 0x10ull + uint64_t(i) * 8ull);
            };
            std::vector<uint64_t> rm, add;
            readWaiting(g_vp.pendingRemove, rm);
            auto leaving = [&](uint32_t id) {
                for (uint64_t rec : rm)
                    if (rec && vpIdOf(rec) == id) return true;
                return false;
            };
            for (uint32_t i = 0; i < n; ++i) {
                uint64_t rec = list ? rd64(list + uint64_t(i) * 8ull) : 0;
                if (rec && !leaving(vpIdOf(rec))) put(vpIdOf(rec));
            }
            readWaiting(g_vp.pendingAdd, add);
            for (uint64_t rec : add)
                if (rec) put(vpIdOf(rec));
            r = got;
        }
    }
    callWin64(g_vp.unlockFn, lockArg, 1);
    return r;
}

bool vpAddPart(const Entity& v, uint32_t id) {
    uint64_t lockArg[1] = {g_vp.lock};
    if (!callWin64(g_vp.lockFn, lockArg, 1)) return false;
    bool ok = false;
    uint64_t comp = vpCompOf(v);
    uint64_t rec = vpRecordOf(id);
    if (comp && rec) {
        uint8_t b19 = 0;
        rd(rec + 0x19ull, &b19, 1);
        uint64_t expand = (b19 == 1) ? 1 : 0;
        uint32_t n = rd32(comp + g_vp.count);
        uint64_t list = rd64(comp + g_vp.list);
        for (uint32_t i = 0; i < n && n <= kMaxList; ++i) {
            uint64_t r = list ? rd64(list + uint64_t(i) * 8ull) : 0;
            vpMark(g_vpMarked, r);
        }
        uint64_t args[4] = {comp, rec, 0, expand};
        ok = callWin64(g_vp.apply, args, 4);
    }
    vpUnmark(g_vpMarked);
    callWin64(g_vp.unlockFn, lockArg, 1);
    return ok;
}

bool vpRemovePart(const Entity& v, uint32_t id) {
    if (!g_vp.remove) return false;
    uint64_t lockArg[1] = {g_vp.lock};
    if (!callWin64(g_vp.lockFn, lockArg, 1)) return false;
    bool ok = false;
    uint64_t comp = vpCompOf(v);
    uint64_t rec = vpRecordOf(id);
    if (comp && rec) {
        vpMark(g_vpMarked, rec);
        uint64_t args[3] = {comp, id, 0};
        ok = callWin64(g_vp.remove, args, 3);
    }
    vpUnmark(g_vpMarked);
    callWin64(g_vp.unlockFn, lockArg, 1);
    return ok;
}

// ---- Engine pattern cache (resolved lazily via PengVIn memory.find_pattern) -

enum EngPat {
    EP_OUTFIT_REQUEST,
    EP_PAY_CREDIT,
    EP_NO_TRANSACTION,
    EP_LOCAL_INVENTORY,
    EP_PAY_OUT,
    EP_PED_POOL,
    EP_VEHICLE_POOL,
    EP_OBJECT_POOL,
    EP_ENTITY_HANDLE,
    EP_BLIP_POOL,
    EP_AUTOSAVE_JOB,
    EP_COUNT
};

struct EngPatSpec {
    const char* name;
    const char* sig;
    int disp;  // -1 = function match, >= 0 = RIP-relative disp32 at match + disp
};

constexpr EngPatSpec kEngPats[EP_COUNT] = {
    {"outfit_request", "41 56 56 57 53 48 81 EC 98 00 00 00 89 CE 48 8D 0D ? ? ? ? 4D 89 CE 4C 89 C7 89 D3 E8 ? ? ? ? 89 F1 E8 ? ? ? ? 48 85 C0 74 ? 80 78 7B 01", -1},
    {"pay_credit", "4D 85 C9 0F 8F ? ? ? ? 8B 05 ? ? ? ? 89 02 C3", -1},
    {"no_transaction", "4D 85 C9 0F 8F ? ? ? ? 8B 05 ? ? ? ? 89 02 C3", 11},
    {"local_inventory", "48 8B 05 ? ? ? ? 48 85 C0 74 0B 8B 88 9C 00 00 00 E9 ? ? ? ? 31 C0 C3 CC CC CC CC CC CC 41 57 41 56 56 57 53 48 83 EC 20 0F B6 42 30", -1},
    {"pay_out", "41 56 56 57 55 53 48 83 EC 50 4D 85 C9 0F 84 ? ? ? ? 8B AC 24 A0 00 00 00 44 89 C6 48 89 CF 81 FD", -1},
    {"ped_pool", "48 83 EC 28 E8 ? ? ? ? 48 8B 0D ? ? ? ? 2B 41 10 89 C1 C1 F9 1F", 12},
    {"vehicle_pool", "48 8B 0D ? ? ? ? 4C 89 C7 89 D0 25 FF FF 01 00 4C 8B 41 28 45 8B", 3},
    {"object_pool", "48 8B 05 ? ? ? ? 48 8B 4C 24 20 81 E1 FF FF 01 00 48 8B 50 28 8B", 3},
    {"entity_handle", "41 56 56 57 53 48 83 EC 38 C5 F8 57 C0 48 89 D6 48 89 CF C5 F8 29 44 24 20 41 83 F8 02 74 20 41 83 F8 01 75 1E", -1},
    {"blip_pool", "4C 8B 35 ? ? ? ? 49 8B 56 28 89 D9 49 8B 3E 81 E1 FF FF FF 00 8B", 3},
    {"autosave_job", "80 3D ? ? ? ? 00 74 03 31 C0 C3 48 8B 0D ? ? ? ? B0 01 83 79 08 01 74 EE C3", 15},
};

std::mutex g_pat_mutex;
bool g_pat_tried[EP_COUNT]{};
uint64_t g_pat_addr[EP_COUNT]{};

uint64_t resolvePat(EngPat p) {
    std::lock_guard<std::mutex> lk(g_pat_mutex);
    if (g_pat_tried[p]) return g_pat_addr[p];
    g_pat_tried[p] = true;
    const auto* h = g_host.load(std::memory_order_acquire);
    if (!h || !h->title_base || !h->title_image_size || !h->memory.find_pattern) return 0;
    uintptr_t m = h->memory.find_pattern(h->title_base, h->title_image_size, strToUtf8(kEngPats[p].sig));
    if (!m) return 0;
    uint64_t at = static_cast<uint64_t>(m);
    if (kEngPats[p].disp >= 0) {
        int32_t d = 0;
        if (!rd(at + static_cast<uint64_t>(kEngPats[p].disp), &d, 4)) return 0;
        at = at + static_cast<uint64_t>(kEngPats[p].disp) + 4ull + static_cast<int64_t>(d);
        if (!inTitleImage(at)) return 0;
    }
    g_pat_addr[p] = at;
    return at;
}

// ---- Event bus (v0.12.0) --------------------------------------------------

struct EvSub {
    int id;
    void* module;
    std::string name;
    VhEventHandler fn;
    void* ctx;
};
struct EvQueued {
    std::string name, json;
};

std::mutex g_ev_mutex;
std::vector<EvSub> g_ev_subs;
std::deque<EvQueued> g_ev_queue;
int g_ev_next_id = 1;

struct EvGameState {
    bool have = false;
    Entity ped{};
    bool dead = false;
    bool in_vehicle = false;
    int wanted = 0;
    int saving = -1;
} g_ev_seen;

bool validEventName(const char* s) {
    if (!s || !*s) return false;
    size_t n = 0;
    for (const char* p = s; *p; ++p, ++n) {
        const char c = *p;
        if (n >= 128) return false;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '_' || c == ':' || c == '.' || c == '-'))
            return false;
    }
    return true;
}

void eventsTick() {
    std::vector<EvSub> subs;
    {
        std::lock_guard<std::mutex> lk(g_ev_mutex);
        subs = g_ev_subs;
    }
    if (subs.empty()) {
        g_ev_seen = EvGameState{};
        std::lock_guard<std::mutex> lk(g_ev_mutex);
        g_ev_queue.clear();
        return;
    }

    // Poll built-in game events on the script thread using natives.
    if (onScriptThread()) {
        constexpr uint64_t kPlayerPedId = 0x6471F11FF69D8A77ull;
        constexpr uint64_t kIsPedDeadOrDying = 0x56A58CD312B5B7BAull;
        constexpr uint64_t kGetVehiclePedIsUsing = 0x3D6A4E6DF62E7991ull;
        constexpr uint64_t kGetPlayerWantedLevel = 0xD2C4D4B0498270D6ull;
        nativeInit(kPlayerPedId);
        const uint64_t* r = nativeCall();
        Ped ped{r[0], r[1]};
        if (ped.valid()) {
            nativeInit(kIsPedDeadOrDying);
            nativePush64(ped.a);
            nativePush64(ped.b);
            nativePush64(1);
            const bool dead = (nativeCall()[0] & 0xFF) != 0;

            nativeInit(kGetVehiclePedIsUsing);
            nativePush64(ped.a);
            nativePush64(ped.b);
            nativePush64(0);
            const uint64_t* vr = nativeCall();
            const bool inVeh = (vr[0] != 0 || vr[1] != 0);

            nativeInit(kGetPlayerWantedLevel);
            nativePush64(ped.a);
            nativePush64(ped.b);
            const int wanted = static_cast<int32_t>(nativeCall()[0]);

            const int saving = autosaveRunning();
            if (g_ev_seen.have) {
                if (ped != g_ev_seen.ped || (g_ev_seen.dead && !dead)) eventEmit("player_spawned", "{}");
                if (dead && !g_ev_seen.dead) eventEmit("player_died", "{}");
                if (inVeh != g_ev_seen.in_vehicle) eventEmit(inVeh ? "entered_vehicle" : "left_vehicle", "{}");
                if (wanted != g_ev_seen.wanted) {
                    char buf[64];
                    snprintf(buf, sizeof(buf), "{\"level\":%d,\"was\":%d}", wanted, g_ev_seen.wanted);
                    eventEmit("wanted_changed", buf);
                }
                if (saving >= 0 && g_ev_seen.saving >= 0 && saving != g_ev_seen.saving) {
                    eventEmit(saving ? "save_started" : "save_done", "{}");
                }
            }
            g_ev_seen.have = true;
            g_ev_seen.ped = ped;
            g_ev_seen.dead = dead;
            g_ev_seen.in_vehicle = inVeh;
            g_ev_seen.wanted = wanted;
            if (saving >= 0) g_ev_seen.saving = saving;
        }
    }

    std::deque<EvQueued> events;
    {
        std::lock_guard<std::mutex> lk(g_ev_mutex);
        events.swap(g_ev_queue);
    }
    for (const EvQueued& ev : events) {
        for (const EvSub& s : subs) {
            if (s.name != "*" && s.name != ev.name) continue;
            bool still = false;
            {
                std::lock_guard<std::mutex> lk(g_ev_mutex);
                for (const auto& x : g_ev_subs) still |= (x.id == s.id);
            }
            if (!still) continue;
            s.fn(ev.name.c_str(), ev.json.c_str(), s.ctx);
        }
    }
}

// ---- Plugin menu pages registry (v0.12.0) ---------------------------------

struct RegItem {
    VhMenuItem item{};
    std::string label;
    std::string options;
};
struct RegPage {
    int id = 0;
    void* module = nullptr;
    std::string title;
    std::vector<RegItem> items;
};

std::mutex g_menu_reg_mutex;
std::vector<RegPage> g_reg_pages;
int g_reg_next_page = 1;
int g_reg_open_asked = 0;
uint32_t g_reg_version = 1;

RegPage* regPageOf(int id) {
    for (auto& p : g_reg_pages)
        if (p.id == id) return &p;
    return nullptr;
}

int clampMenuVal(const VhMenuItem& it, int v) {
    if (it.kind == VH_ITEM_TOGGLE) return v ? 1 : 0;
    if (it.kind == VH_ITEM_CHOICE) {
        const std::string o = it.options ? it.options : "";
        return std::clamp(v, 0, static_cast<int>(std::count(o.begin(), o.end(), '\n')));
    }
    if (it.kind == VH_ITEM_SLIDER) return std::clamp(v, it.min, it.max);
    return 0;
}

// ---- Audio clip slots (v0.14.0, backed by PengVIn audio.clip_*) -----------

struct AudioSlot {
    int id = 0;
    uint32_t host_slot = 0;
    bool active = false;
    bool spatial = false;
    Vector3 pos{};
    float range = 0.0f;
    float base_vol = 1.0f;
    float cur_vol = 1.0f;
};

constexpr size_t kAudioSlots = 16;
std::mutex g_audio_mutex;
std::array<AudioSlot, kAudioSlots> g_audio_slots{};
int g_audio_next_id = 1;
thread_local std::string g_audio_error;

void audioTick() {
    const auto* h = g_host.load(std::memory_order_acquire);
    if (!h || !h->audio.clip_is_playing) return;
    bool any_spatial = false;
    {
        std::lock_guard<std::mutex> lk(g_audio_mutex);
        for (auto& s : g_audio_slots) {
            if (!s.active) continue;
            if (!h->audio.clip_is_playing(h->audio.ctx, s.host_slot)) {
                s.active = false;
            } else if (s.spatial) {
                any_spatial = true;
            }
        }
    }
    if (!any_spatial || !onScriptThread() || !h->audio.clip_set_volume) return;
    constexpr uint64_t kGetGameplayCamCoord = 0x1E6AE22726E2FA45ull;
    nativeInit(kGetGameplayCamCoord);
    Vector3 cam{};
    std::memcpy(&cam, nativeCall(), 16);
    std::lock_guard<std::mutex> lk(g_audio_mutex);
    for (auto& s : g_audio_slots) {
        if (!s.active || !s.spatial || s.range <= 0.0f) continue;
        float dx = s.pos.x - cam.x, dy = s.pos.y - cam.y, dz = s.pos.z - cam.z;
        float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        float gain = s.base_vol * std::clamp(1.0f - dist / s.range, 0.0f, 1.0f);
        s.cur_vol = gain;
        h->audio.clip_set_volume(h->audio.ctx, s.host_slot, gain);
    }
}

void audioStopAll() {
    const auto* h = g_host.load(std::memory_order_acquire);
    std::lock_guard<std::mutex> lk(g_audio_mutex);
    for (auto& s : g_audio_slots) {
        if (s.active && h && h->audio.clip_stop) {
            h->audio.clip_stop(h->audio.ctx, s.host_slot);
        }
        s.active = false;
    }
}

// ---- Hook table (v0.12.0, backed by PengVIn hooks.install_detour) ---------

struct HookRec {
    int id = 0;
    uintptr_t target = 0;
};
std::mutex g_hook_mutex;
std::vector<HookRec> g_hooks_installed;
int g_hook_next_id = 1;

// ---- Key claims & input owner stack (v0.20.0) -----------------------------

struct KeyClaim {
    int id;
    void* module;
    std::string owner, label;
    std::vector<int> keys;
};
std::mutex g_claim_mutex;
std::vector<KeyClaim> g_claims;
int g_claim_next_id = 1;

struct KnownKey {
    const char* who;
    int keys[3];
    const char* what;
};
constexpr KnownKey kKnownKeys[] = {
    {"larp", {VK_F5}, "force on-foot mode"},           {"larp", {VK_F6}, "mouse capture"},
    {"larp", {VK_F8}, "car camera auto-center"},       {"larp", {VK_F10}, "its menu"},
    {"larp", {VK_OEM_4}, "look sensitivity down"},     {"larp", {VK_OEM_6}, "look sensitivity up"},
    {"VODKA", {VK_F5}, "force on-foot mode"},          {"VODKA", {VK_F6}, "mouse capture"},
    {"VODKA", {VK_F8}, "car camera auto-center"},      {"VODKA", {VK_F10}, "its settings menu"},
    {"darner", {VK_F1}, "its menu"},                   {"darner", {VK_F10}, "its menu"},
    {"darner", {VK_F5}, "force on-foot mode"},         {"darner", {VK_F6}, "mouse capture"},
    {"darner", {VK_F9}, "mouse capture"},              {"darner", {VK_F8}, "car camera auto-center"},
    {"FoxHound", {VK_F3}, "its panel"},                {"FoxHound", {VK_F8}, "a mark in its log"},
    {"VIctory", {VK_F1}, "its keys (F1 to F3)"},       {"VIctory", {VK_F2}, "its keys (F1 to F3)"},
    {"VIctory", {VK_F3}, "its keys (F1 to F3)"},       {"VIctory", {VK_F7}, "its keys (F7 to F9)"},
    {"VIctory", {VK_F8}, "its keys (F7 to F9)"},       {"VIctory", {VK_F9}, "its keys (F7 to F9)"},
    {"Leonida Patrol", {VK_MENU, 'P'}, "duty"},        {"Leonida Patrol", {VK_MENU, 'Y'}, "accept"},
    {"Leonida Patrol", {VK_MENU, 'R'}, "stop"},        {"Leonida Patrol", {VK_MENU, 'X'}, "finish"},
    {"Leonida Patrol", {VK_MENU, 'T'}, "transport"},   {"Leonida Patrol", {VK_MENU, 'H'}, "HUD"},
    {"Leonida Patrol", {VK_MENU, 'B'}, "backup"},      {"Leonida Patrol", {VK_MENU, 'G'}, "command"},
    {"Leonida Patrol", {'Q'}, "lights"},               {"Leonida Patrol", {VK_SHIFT, 'Q'}, "light pattern"},
    {"lightbar", {'O'}, "lights off"},                 {"ai-npcs", {VK_XBUTTON1}, "hold to talk"},
};

std::vector<int> sortedKeys(const int* keys, int n) {
    std::vector<int> v;
    for (int i = 0; i < n && i < 3; ++i)
        if (keys[i]) v.push_back(keys[i]);
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    return v;
}

std::string vkLabel(int vk) {
    if (vk >= 'A' && vk <= 'Z') return std::string(1, static_cast<char>(vk));
    if (vk >= '0' && vk <= '9') return std::string(1, static_cast<char>(vk));
    if (vk >= VK_F1 && vk <= VK_F24) return "F" + std::to_string(vk - VK_F1 + 1);
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return "Num " + std::to_string(vk - VK_NUMPAD0);
    switch (vk) {
    case VK_MENU: return "Alt";
    case VK_SHIFT: return "Shift";
    case VK_CONTROL: return "Ctrl";
    case VK_XBUTTON1: return "Mouse 4";
    case VK_XBUTTON2: return "Mouse 5";
    case VK_BACK: return "Backspace";
    case VK_TAB: return "Tab";
    case VK_RETURN: return "Enter";
    case VK_PAUSE: return "Pause";
    case VK_ESCAPE: return "Esc";
    case VK_SPACE: return "Space";
    case VK_PRIOR: return "Page Up";
    case VK_NEXT: return "Page Down";
    case VK_END: return "End";
    case VK_HOME: return "Home";
    case VK_LEFT: return "Left";
    case VK_UP: return "Up";
    case VK_RIGHT: return "Right";
    case VK_DOWN: return "Down";
    case VK_INSERT: return "Insert";
    case VK_DELETE: return "Delete";
    case VK_MULTIPLY: return "Num *";
    case VK_ADD: return "Num +";
    case VK_SUBTRACT: return "Num -";
    case VK_DECIMAL: return "Num .";
    case VK_DIVIDE: return "Num /";
    case VK_OEM_1: return ";";
    case VK_OEM_PLUS: return "=";
    case VK_OEM_COMMA: return ",";
    case VK_OEM_MINUS: return "-";
    case VK_OEM_PERIOD: return ".";
    case VK_OEM_2: return "/";
    case VK_OEM_3: return "`";
    case VK_OEM_4: return "[";
    case VK_OEM_5: return "\\";
    case VK_OEM_6: return "]";
    case VK_OEM_7: return "'";
    case VK_GAMEPAD_A: return "Pad A";
    case VK_GAMEPAD_B: return "Pad B";
    case VK_GAMEPAD_X: return "Pad X";
    case VK_GAMEPAD_Y: return "Pad Y";
    case VK_GAMEPAD_RIGHT_SHOULDER: return "Pad RB";
    case VK_GAMEPAD_LEFT_SHOULDER: return "Pad LB";
    case VK_GAMEPAD_LEFT_TRIGGER: return "Pad LT";
    case VK_GAMEPAD_RIGHT_TRIGGER: return "Pad RT";
    case VK_GAMEPAD_DPAD_UP: return "Pad Up";
    case VK_GAMEPAD_DPAD_DOWN: return "Pad Down";
    case VK_GAMEPAD_DPAD_LEFT: return "Pad Left";
    case VK_GAMEPAD_DPAD_RIGHT: return "Pad Right";
    case VK_GAMEPAD_MENU: return "Pad Menu";
    case VK_GAMEPAD_VIEW: return "Pad View";
    default: {
        char b[16];
        snprintf(b, sizeof(b), "Key %d", vk);
        return b;
    }
    }
}

std::string comboText(const std::vector<int>& keys) {
    std::vector<int> k = keys;
    auto isMod = [](int vk) { return vk == VK_CONTROL || vk == VK_SHIFT || vk == VK_MENU; };
    std::stable_partition(k.begin(), k.end(), isMod);
    std::string s;
    for (int vk : k) {
        if (!s.empty()) s += "+";
        s += vkLabel(vk);
    }
    return s;
}

std::vector<std::string> claimConflictsOf(const std::vector<int>& keys, int id) {
    std::vector<std::string> out;
    for (const KeyClaim& c : g_claims) {
        if (c.id != id && c.keys == keys) out.push_back(c.owner + ": " + c.label);
    }
    for (int w = 0; w < VH_KEY_COUNT; ++w) {
        const int vk = getHookKey(w);
        if (vk && keys == std::vector<int>{vk}) {
            out.push_back(std::string("ViceHook: ") + (w == VH_KEY_CONSOLE ? "the console" : "reload plugins"));
        }
    }
    return out;
}

struct InputOwner {
    int id;
    void* module;
    std::string name;
    uint32_t block;
};
constexpr size_t kOwnersMax = 64;
std::mutex g_owner_mutex;
std::vector<InputOwner> g_owners;
int g_owner_next_id = 1;

uint32_t inputOwnersBlock() {
    std::lock_guard<std::mutex> lk(g_owner_mutex);
    return g_owners.empty() ? 0u : g_owners.back().block;
}

// ---- Shared entity ownership (v0.20.0) ------------------------------------

struct EntityTag {
    Entity entity;
    std::string owner;
};
constexpr size_t kEntityTagsMax = 4096;
constexpr size_t kEntityOwnerMax = 64;
std::mutex g_entity_owner_mutex;
std::vector<EntityTag> g_entity_tags;
uint64_t g_entity_tags_pruned_at = 0;

bool entityExistsNative(Entity e) {
    if (!e.valid()) return false;
    nativeInit(kDoesEntityExist);
    nativePush64(e.a);
    nativePush64(e.b);
    return (nativeCall()[0] & 0xFF) != 0;
}

void pruneEntityTagsLocked() {
    g_entity_tags.erase(
        std::remove_if(g_entity_tags.begin(), g_entity_tags.end(),
                       [](const EntityTag& t) { return !entityExistsNative(t.entity); }),
        g_entity_tags.end());
    g_entity_tags_pruned_at = vhNowMs();
}

void entityOwnersTick() {
    if (!onScriptThread()) return;
    const uint64_t now = vhNowMs();
    if (now - g_entity_tags_pruned_at < 1000) return;
    std::lock_guard<std::mutex> lk(g_entity_owner_mutex);
    if (g_entity_tags.empty()) {
        g_entity_tags_pruned_at = now;
        return;
    }
    pruneEntityTagsLocked();
}

void wheelItemsTick();
void wheelItemsDrop();

// ---- Unload handlers ------------------------------------------------------

std::vector<void (*)()> g_unloadHandlers;

// ---- PengVIn embedded metadata section ------------------------------------

#ifndef CHAOS_VI_NAME
#define CHAOS_VI_NAME "Chaos VI"
#endif

#ifndef CHAOS_VI_VERSION
#define CHAOS_VI_VERSION "0.22.0"
#endif

constexpr char kJson[] =
    "{\"name\":\"" CHAOS_VI_NAME "\",\"author\":\"Ghostdudes / Ember\",\"version\":\"" CHAOS_VI_VERSION "\","
    "\"description\":\"Chaos VI mod with 278 Lua effects, Twitch/Owncast voting, and OBS browser overlay. Ctrl+L toggles Chaos, Ctrl+. opens menu, Ctrl+, opens effect list.\"}";
struct Metadata {
    char bytes[sizeof kJson - 1];
};
constexpr Metadata metadata() {
    Metadata m{};
    for (size_t i = 0; i + 1 < sizeof kJson; ++i) m.bytes[i] = kJson[i];
    return m;
}
__attribute__((used, retain, section(".pengvin.mod"))) const Metadata kMetadata = metadata();

}  // namespace

// ===========================================================================
// PengVIn ABI v1 entrypoints (called by vicehook/src/lib.rs)
// ===========================================================================

extern "C" bool vh_pengvin_init(const pengvin_host_api_t* host) {
    try {
        if (!host || host->abi_version != PENGVIN_MOD_ABI_VERSION || host->size < offsetof(pengvin_host_api_t, mod_dir))
            return false;
        g_shutting_down.store(false, std::memory_order_release);
        g_initialized.store(false, std::memory_order_release);
        g_host.store(host, std::memory_order_release);

        g_data_dir = utf8ToStr(host->data_dir);
        if (host->size >= offsetof(pengvin_host_api_t, mod_dir) + sizeof(host->mod_dir)) {
            g_mod_dir = utf8ToStr(host->mod_dir);
        }
        if (!g_data_dir.empty()) {
            std::error_code ec;
            fs::create_directories(g_data_dir, ec);
        }

        initDefaultNavKeys();
        vkfx::registerHook(host);
        waterfx::registerHooks(host);
        texturelessfx::registerHooks(host);
        return true;
    } catch (...) {
        return false;
    }
}

extern "C" void vh_pengvin_tick(uint32_t /*frame*/, double dt, bool /*player_ready*/) {
    try {
        if (g_shutting_down.load(std::memory_order_acquire)) return;
        const auto* h = g_host.load(std::memory_order_acquire);
        if (!h) return;

        if (h->memory_ext.output_size) {
            uint32_t ow = 0, oh = 0;
            h->memory_ext.output_size(h->memory_ext.ctx, &ow, &oh);
            if (ow > 0 && oh > 0) {
                g_overlay_w.store(static_cast<float>(ow), std::memory_order_relaxed);
                g_overlay_h.store(static_cast<float>(oh), std::memory_order_relaxed);
            }
        }

        g_mouse_blocked.store(false, std::memory_order_relaxed);
        {
            std::lock_guard<std::mutex> lk(g_build_mutex);
            g_build_cmds.clear();
        }

        if (!g_initialized.exchange(true, std::memory_order_acq_rel)) {
            chaos_init_once();
        }

        std::vector<KeyEvent> events;
        {
            std::lock_guard<std::mutex> lk(g_input_mutex);
            events.swap(g_key_queue);
        }
        for (const KeyEvent& ev : events) {
            chaos_on_key(ev.vk, ev.down, ev.repeats, ev.modifiers);
        }

        vh_host_tick();
        chaos_tick(dt);

        {
            std::lock_guard<std::mutex> blk(g_build_mutex);
            std::lock_guard<std::mutex> dlk(g_draw_mutex);
            g_render_cmds.swap(g_build_cmds);
        }

        // Frame limiter used by Console Experience (chaos.fpsLimit); yields CPU without blocking shutdown or transitions.
        static std::chrono::steady_clock::time_point s_fpsNext{};
        const int fpsCap = g_fpsLimit.load(std::memory_order_acquire);
        if (fpsCap > 0 && !g_fpsHold.load(std::memory_order_acquire) &&
            !g_shutting_down.load(std::memory_order_acquire)) {
            const auto interval = std::chrono::microseconds(1000000 / fpsCap);
            const auto now = std::chrono::steady_clock::now();
            if (s_fpsNext.time_since_epoch().count() == 0 || now > s_fpsNext + interval * 2) {
                s_fpsNext = now + interval;
            } else {
                s_fpsNext += interval;
            }
            if (s_fpsNext > now) {
                std::this_thread::sleep_until(s_fpsNext);
            } else {
                s_fpsNext = now;
            }
        } else {
            s_fpsNext = std::chrono::steady_clock::time_point{};
        }
    } catch (...) {
    }
}

extern "C" void vh_pengvin_overlay(const pengvin_overlay_t* surface) {
    try {
        if (!surface || surface->width <= 0.0f || surface->height <= 0.0f) return;
    const float W = surface->width;
    const float H = surface->height;
    g_overlay_w.store(W, std::memory_order_relaxed);
    g_overlay_h.store(H, std::memory_order_relaxed);

    float baseH = g_base_text_h.load(std::memory_order_relaxed);
    if (surface->measure) {
        float mw = 0.0f, mh = 0.0f;
        surface->measure(surface->ctx, PENGVIN_UTF8_LIT("Mg"), 1.0f, &mw, &mh);
        if (mh >= 6.0f && mh <= 64.0f) {
            baseH = mh;
            g_base_text_h.store(baseH, std::memory_order_relaxed);
        }
    }

    // Reclaim released textures / upload updated pixel canvases on the overlay thread.
    {
        std::lock_guard<std::mutex> lk(g_tex_mutex);
        for (auto& t : g_textures) {
            if (t.released) {
                if (t.canvas_id && surface->canvas_destroy) {
                    surface->canvas_destroy(surface->ctx, t.canvas_id);
                    t.canvas_id = 0;
                }
                if (!t.is_pixels && !t.path.empty() && surface->image_release) {
                    surface->image_release(surface->ctx, strToUtf8(t.path));
                }
                t.released = false;
                t.uploaded_gen = 0;
            }
            if (t.is_pixels && t.upload_gen != t.uploaded_gen && t.width > 0 && t.height > 0 && !t.rgba.empty()) {
                if (t.canvas_id && surface->canvas_destroy) {
                    surface->canvas_destroy(surface->ctx, t.canvas_id);
                    t.canvas_id = 0;
                }
                if (surface->canvas_create && surface->canvas_update) {
                    uint32_t cid = surface->canvas_create(surface->ctx, static_cast<uint32_t>(t.width), static_cast<uint32_t>(t.height));
                    if (cid) {
                        surface->canvas_update(surface->ctx, cid, t.rgba.data(), t.rgba.size(), static_cast<uint32_t>(t.width * 4));
                        t.canvas_id = cid;
                        t.uploaded_gen = t.upload_gen;
                    }
                }
            }
        }
    }

    std::vector<DrawCmd> cmds;
    {
        std::lock_guard<std::mutex> lk(g_draw_mutex);
        cmds = g_render_cmds;
    }
    if (cmds.empty()) return;

    int clipDepth = 0;
    const bool hasRectGradient =
        surface->size >= offsetof(pengvin_overlay_t, rect_gradient) + sizeof(surface->rect_gradient) &&
        surface->rect_gradient != nullptr;

    for (const DrawCmd& cmd : cmds) {
        float r, g, b, a;
        unpackRgba(cmd.rgba, r, g, b, a);
        switch (cmd.kind) {
        case DrawCmd::Rect:
            if (surface->rect && a > 0.0f) {
                surface->rect(surface->ctx, cmd.x * W, cmd.y * H, cmd.w * W, cmd.h * H, r, g, b, a, 0.0f);
            }
            break;
        case DrawCmd::Outline:
            if (surface->outline && a > 0.0f) {
                surface->outline(surface->ctx, cmd.x * W, cmd.y * H, cmd.w * W, cmd.h * H, r, g, b, a, 0.0f, cmd.thickness);
            }
            break;
        case DrawCmd::Gradient: {
            float r2, g2, b2, a2;
            unpackRgba(cmd.rgba2, r2, g2, b2, a2);
            if (a <= 0.0f && a2 <= 0.0f) break;
            const float gx = cmd.x * W, gy = cmd.y * H, gw = cmd.w * W, gh = cmd.h * H;
            if (cmd.thickness > 0.0f) {
                if (surface->outline) {
                    const float radiusPx = std::max(0.0f, cmd.size * H);
                    const float linePx = std::max(1.0f, cmd.thickness * H);
                    surface->outline(surface->ctx, gx, gy, gw, gh,
                                     0.5f * (r + r2), 0.5f * (g + g2), 0.5f * (b + b2), 0.5f * (a + a2),
                                     radiusPx, linePx);
                }
            } else if (hasRectGradient) {
                const float c1[4] = {r, g, b, a};
                const float c2[4] = {r2, g2, b2, a2};
                float corners[4][4];
                if (cmd.font != 0) {
                    // Horizontal: left=from, right=to ([tl, tr, br, bl])
                    std::memcpy(corners[0], c1, sizeof(c1));
                    std::memcpy(corners[1], c2, sizeof(c2));
                    std::memcpy(corners[2], c2, sizeof(c2));
                    std::memcpy(corners[3], c1, sizeof(c1));
                } else {
                    // Vertical: top=from, bottom=to ([tl, tr, br, bl])
                    std::memcpy(corners[0], c1, sizeof(c1));
                    std::memcpy(corners[1], c1, sizeof(c1));
                    std::memcpy(corners[2], c2, sizeof(c2));
                    std::memcpy(corners[3], c2, sizeof(c2));
                }
                surface->rect_gradient(surface->ctx, gx, gy, gw, gh, corners);
            } else if (surface->rect) {
                const float radiusPx = std::max(0.0f, cmd.size * H);
                surface->rect(surface->ctx, gx, gy, gw, gh,
                              0.5f * (r + r2), 0.5f * (g + g2), 0.5f * (b + b2), 0.5f * (a + a2), radiusPx);
            }
            break;
        }
        case DrawCmd::ClipBegin:
            if (surface->push_clip) {
                surface->push_clip(surface->ctx, cmd.x * W, cmd.y * H, cmd.w * W, cmd.h * H);
                ++clipDepth;
            }
            break;
        case DrawCmd::ClipEnd:
            if (clipDepth > 0 && surface->pop_clip) {
                surface->pop_clip(surface->ctx);
                --clipDepth;
            }
            break;
        case DrawCmd::Line:
            if (surface->line && a > 0.0f) {
                float px = std::max(1.0f, cmd.thickness * H);
                surface->line(surface->ctx, cmd.x * W, cmd.y * H, cmd.w * W, cmd.h * H, r, g, b, a, px);
            }
            break;
        case DrawCmd::Poly:
            if (surface->triangle && a > 0.0f && cmd.poly.size() >= 6) {
                const size_t n = cmd.poly.size() / 2;
                float x0 = cmd.poly[0] * W, y0 = cmd.poly[1] * H;
                for (size_t i = 1; i + 1 < n; ++i) {
                    surface->triangle(surface->ctx, x0, y0,
                                      cmd.poly[i * 2] * W, cmd.poly[i * 2 + 1] * H,
                                      cmd.poly[(i + 1) * 2] * W, cmd.poly[(i + 1) * 2 + 1] * H,
                                      r, g, b, a);
                }
            }
            break;
        case DrawCmd::Text:
            if (surface->text && a > 0.0f && !cmd.text.empty()) {
                float pxH = std::max(8.0f, cmd.size * H);
                float scale = std::clamp(pxH / baseH, 0.45f, 4.0f);
                surface->text(surface->ctx, cmd.x * W, cmd.y * H, strToUtf8(cmd.text), scale, r, g, b, a, cmd.align);
            }
            break;
        case DrawCmd::Image:
        case DrawCmd::ImageAdd:
        case DrawCmd::ImagePart:
            if (cmd.tex_id >= 0) {
                bool is_pixels = false;
                uint32_t cid = 0;
                int tw = 0, th = 0;
                std::string path;
                {
                    std::lock_guard<std::mutex> lk(g_tex_mutex);
                    if (static_cast<size_t>(cmd.tex_id) < g_textures.size()) {
                        const auto& t = g_textures[static_cast<size_t>(cmd.tex_id)];
                        is_pixels = t.is_pixels;
                        cid = t.canvas_id;
                        tw = t.width;
                        th = t.height;
                        path = t.path;
                    }
                }
                if (cmd.kind == DrawCmd::ImagePart) {
                    if (tw > 0 && th > 0 && cmd.sw > 0.0f && cmd.sh > 0.0f && surface->push_clip && surface->pop_clip) {
                        float iw = cmd.w * W;
                        float ih = (cmd.h > 0.0f) ? (cmd.h * H) : (iw * (cmd.sh / cmd.sw));
                        float scaleX = iw / cmd.sw;
                        float scaleY = ih / cmd.sh;
                        float dx = cmd.x * W - cmd.sx * scaleX;
                        float dy = cmd.y * H - cmd.sy * scaleY;
                        surface->push_clip(surface->ctx, cmd.x * W, cmd.y * H, iw, ih);
                        if (is_pixels && cid && surface->canvas_draw) {
                            surface->canvas_draw(surface->ctx, cid, dx, dy, static_cast<float>(tw) * scaleX,
                                                 static_cast<float>(th) * scaleY, 1.0f, 1.0f, 1.0f, cmd.size);
                        } else if (!is_pixels && !path.empty() && surface->image) {
                            surface->image(surface->ctx, strToUtf8(path), dx, dy, static_cast<float>(tw) * scaleX,
                                           static_cast<float>(th) * scaleY, 1.0f, 1.0f, 1.0f, cmd.size);
                        }
                        surface->pop_clip(surface->ctx);
                    }
                    break;
                }
                float iw = cmd.w * W;
                float ih = (cmd.h > 0.0f) ? (cmd.h * H) : (tw > 0 && th > 0 ? iw * (static_cast<float>(th) / static_cast<float>(tw)) : iw * (9.0f / 16.0f));
                if (is_pixels && cid) {
                    if (cmd.kind == DrawCmd::ImageAdd && surface->canvas_draw_add) {
                        surface->canvas_draw_add(surface->ctx, cid, cmd.x * W, cmd.y * H, iw, ih, r, g, b, a);
                    } else if (surface->canvas_draw) {
                        surface->canvas_draw(surface->ctx, cid, cmd.x * W, cmd.y * H, iw, ih, 1.0f, 1.0f, 1.0f, cmd.size);
                    }
                } else if (!is_pixels && !path.empty()) {
                    if (cmd.kind == DrawCmd::ImageAdd && surface->image_add) {
                        surface->image_add(surface->ctx, strToUtf8(path), cmd.x * W, cmd.y * H, iw, ih, r, g, b, a);
                    } else if (surface->image) {
                        surface->image(surface->ctx, strToUtf8(path), cmd.x * W, cmd.y * H, iw, ih, 1.0f, 1.0f, 1.0f, cmd.size);
                    }
                }
            }
            break;
        }
    }
    while (clipDepth > 0 && surface->pop_clip) {
        surface->pop_clip(surface->ctx);
        --clipDepth;
    }
    } catch (...) {
    }
}

extern "C" bool vh_pengvin_on_mouse(uint8_t buttons, int32_t /*dx*/, int32_t /*dy*/, int32_t wheel) {
    try {
        if (g_shutting_down.load(std::memory_order_acquire)) return false;
        g_mouse_buttons.store(static_cast<uint32_t>(buttons), std::memory_order_relaxed);
        if (wheel != 0) {
            g_mouse_wheel.fetch_add(wheel * 120, std::memory_order_relaxed);
        }
        return g_mouse_blocked.load(std::memory_order_relaxed);
    } catch (...) {
        return false;
    }
}

extern "C" bool vh_pengvin_on_key(uint8_t vk, bool down, uint16_t repeats, uint8_t modifiers) {
    try {
        if (g_shutting_down.load(std::memory_order_acquire)) return false;

        g_key_down[vk].store(down, std::memory_order_relaxed);
        enqueueKey(vk, down, repeats, modifiers);

        if (!down) {
            return g_consumed_down[vk].exchange(false, std::memory_order_acq_rel);
        }

        bool consume = false;
        if (g_menu_open.load(std::memory_order_acquire)) {
            if (g_text_input.load(std::memory_order_acquire) || vk == PENGVIN_VK_ESCAPE ||
                g_nav_vks[vk].load(std::memory_order_relaxed)) {
                consume = true;
            }
        }

        if (consume) {
            g_consumed_down[vk].store(true, std::memory_order_release);
        }
        return consume;
    } catch (...) {
        return false;
    }
}

extern "C" uint32_t vh_pengvin_on_gamepad(uint32_t slot, bool connected, pengvin_pad_t* pad) {
    try {
        if (g_shutting_down.load(std::memory_order_acquire) || !pad) return 0;

        uint32_t merged = 0;
        uint32_t prev = 0;
        {
            std::lock_guard<std::mutex> lk(g_pad_mutex);
            if (slot < 4) {
                g_pad_connected[slot] = connected;
                g_pads[slot] = connected ? *pad : pengvin_pad_t{};
            }
            for (uint32_t i = 0; i < 4; ++i) {
                if (g_pad_connected[i]) merged |= g_pads[i].buttons;
            }
            prev = g_prev_pad_buttons;
            g_prev_pad_buttons = merged;
        }

        // Emit RB before D-pad Right so simultaneous presses always register RB held first.
        static constexpr struct { uint32_t bit; uint8_t vk; } kPadMap[] = {
            {PENGVIN_PAD_RIGHT_SHOULDER, PENGVIN_VK_GAMEPAD_RIGHT_SHOULDER},
            {PENGVIN_PAD_LEFT_SHOULDER, PENGVIN_VK_GAMEPAD_LEFT_SHOULDER},
            {PENGVIN_PAD_DPAD_UP, PENGVIN_VK_GAMEPAD_DPAD_UP},
            {PENGVIN_PAD_DPAD_DOWN, PENGVIN_VK_GAMEPAD_DPAD_DOWN},
            {PENGVIN_PAD_DPAD_LEFT, PENGVIN_VK_GAMEPAD_DPAD_LEFT},
            {PENGVIN_PAD_DPAD_RIGHT, PENGVIN_VK_GAMEPAD_DPAD_RIGHT},
            {PENGVIN_PAD_A, PENGVIN_VK_GAMEPAD_A},
            {PENGVIN_PAD_B, PENGVIN_VK_GAMEPAD_B},
            {PENGVIN_PAD_X, PENGVIN_VK_GAMEPAD_X},
            {PENGVIN_PAD_Y, PENGVIN_VK_GAMEPAD_Y},
            {PENGVIN_PAD_MENU, PENGVIN_VK_GAMEPAD_MENU},
            {PENGVIN_PAD_VIEW, PENGVIN_VK_GAMEPAD_VIEW},
        };

        const uint32_t diff = merged ^ prev;
        if (diff) {
            const auto* h = g_host.load(std::memory_order_acquire);
            if (h && h->input.pad_vendor) {
                pengvin_pad_vendor_t v = h->input.pad_vendor(slot);
                if (v == PENGVIN_PAD_VENDOR_PLAYSTATION) g_last_pad_kind.store(VH_PAD_PLAYSTATION, std::memory_order_relaxed);
                else if (v == PENGVIN_PAD_VENDOR_XBOX) g_last_pad_kind.store(VH_PAD_XBOX, std::memory_order_relaxed);
                else g_last_pad_kind.store(VH_PAD_OTHER, std::memory_order_relaxed);
            }
            for (const auto& entry : kPadMap) {
                if (diff & entry.bit) {
                    enqueueKey(entry.vk, (merged & entry.bit) != 0, 0, 0);
                }
            }
        }

        uint32_t consume = 0;
        if (g_menu_open.load(std::memory_order_acquire)) {
            consume |= (PENGVIN_PAD_NAV_MASK | PENGVIN_PAD_Y);
        }
        if (consume) {
            pad->buttons &= ~consume;
        }
        return consume;
    } catch (...) {
        return 0;
    }
}

extern "C" void vh_pengvin_shutdown() {
    try {
        g_shutting_down.store(true, std::memory_order_release);
        const auto* h = g_host.load(std::memory_order_acquire);
        const uint64_t fh = g_active_fiber.exchange(0, std::memory_order_acq_rel);
        if (fh && h && hasAbiV12(h) && h->fibers.cancel) {
            h->fibers.cancel(h->fibers.ctx, fh);
        }
        for (auto fn : g_unloadHandlers) {
            if (fn) fn();
        }
        g_unloadHandlers.clear();
        audioStopAll();
        mapMarkersDrop();
        wheelItemsDrop();
        {
            std::lock_guard<std::mutex> lk(g_hook_mutex);
            if (h && h->hooks.remove_detour) {
                for (const auto& hk : g_hooks_installed) {
                    h->hooks.remove_detour(h->hooks.ctx, hk.target);
                }
            }
            g_hooks_installed.clear();
        }
        vkfx::shutdownHook(h);
        waterfx::shutdown(h);
        texturelessfx::shutdown();
        g_fpsLimit.store(0, std::memory_order_release);
        if (g_initialized.exchange(false, std::memory_order_acq_rel)) {
            chaos_shutdown();
        } else {
            chaos_bridge_stop_game_relays();
        }
        {
            std::lock_guard<std::mutex> lk(g_ev_mutex);
            g_ev_subs.clear();
            g_ev_queue.clear();
        }
        {
            std::lock_guard<std::mutex> lk(g_menu_reg_mutex);
            g_reg_pages.clear();
        }
        {
            std::lock_guard<std::mutex> lk(g_draw_mutex);
            g_render_cmds.clear();
        }
        {
            std::lock_guard<std::mutex> lk(g_layer_mutex);
            g_layers.clear();
        }
        {
            std::lock_guard<std::mutex> lk(g_style_mutex);
            g_styles.clear();
        }
        {
            std::lock_guard<std::mutex> lk(g_claim_mutex);
            g_claims.clear();
        }
        {
            std::lock_guard<std::mutex> lk(g_owner_mutex);
            g_owners.clear();
        }
        {
            std::lock_guard<std::mutex> lk(g_entity_owner_mutex);
            g_entity_tags.clear();
        }
        g_host.store(nullptr, std::memory_order_release);
    } catch (...) {
        g_host.store(nullptr, std::memory_order_release);
    }
}

extern "C" void vh_host_tick() {
    try {
        Vector3 pos{};
        for (Marker& m : g_markers) {
            if (!m.on.valid()) continue;
            if (entityAt(m.on, &pos)) markerTo(m.id, pos);
            else m.on = Entity{};
        }
        eventsTick();
        audioTick();
        entityOwnersTick();
        wheelItemsTick();
        if (uint32_t ownerBlock = inputOwnersBlock()) {
            blockGameInput(ownerBlock);
        }
    } catch (...) {
    }
}

extern "C" int vh_host_listen_loopback(uint16_t port, uint32_t backlog, uint16_t* out_port) {
    try {
        if (g_shutting_down.load(std::memory_order_acquire)) return -ECANCELED;
        const auto* h = g_host.load(std::memory_order_acquire);
        if (!h || h->size < offsetof(pengvin_host_api_t, net) + sizeof(h->net) || !h->net.listen_host_loopback) {
            return -ENOSYS;
        }
        return h->net.listen_host_loopback(h->ctx, port, backlog, out_port);
    } catch (...) {
        return -EIO;
    }
}

extern "C" int vh_host_http_get(const char* url, const char* headers, uint32_t timeout_ms, uint64_t body_cap,
                                uint32_t* out_status, char** out_body, size_t* out_len) {
    try {
        if (out_status) *out_status = 0;
        if (out_body) *out_body = nullptr;
        if (out_len) *out_len = 0;
        if (!url || !url[0]) return -EINVAL;
        if (g_shutting_down.load(std::memory_order_acquire)) return -ECANCELED;
        const auto* h = g_host.load(std::memory_order_acquire);
        if (!h || h->size < offsetof(pengvin_host_api_t, http) + sizeof(h->http) || !h->http.get) {
            return -ENOSYS;
        }

        struct WaitCtx {
            std::mutex mx;
            std::condition_variable cv;
            bool done = false;
            int32_t error = 0;
            uint32_t status = 0;
            uint32_t flags = 0;
            std::string body;
        } ctx;

        auto doneCb = [](uintptr_t user, int64_t /*handle*/, const pengvin_http_answer_t* ans) {
            try {
                auto* w = reinterpret_cast<WaitCtx*>(user);
                std::lock_guard<std::mutex> lk(w->mx);
                if (ans) {
                    w->error = ans->error;
                    w->status = ans->status;
                    w->flags = ans->flags;
                    if (ans->body && ans->len > 0) {
                        w->body.assign(reinterpret_cast<const char*>(ans->body), size_t(ans->len));
                    }
                } else {
                    w->error = -EIO;
                }
                w->done = true;
                w->cv.notify_all();
            } catch (...) {
            }
        };

        const uint32_t clampedTimeout = std::max<uint32_t>(1u, std::min<uint32_t>(timeout_ms, PENGVIN_HTTP_MOST_TIMEOUT_MS));
        const uint64_t clampedCap = std::max<uint64_t>(1u, std::min<uint64_t>(body_cap, PENGVIN_HTTP_MOST_BODY));

        pengvin_http_get_t req{};
        req.size = sizeof(req);
        req.timeout_ms = clampedTimeout;
        req.connect_timeout_ms = std::min<uint32_t>(clampedTimeout, 10000u);
        req.url = pengvin_utf8_t{reinterpret_cast<const uint8_t*>(url), strlen(url)};
        if (headers && headers[0]) {
            req.headers = pengvin_utf8_t{reinterpret_cast<const uint8_t*>(headers), strlen(headers)};
        }
        req.body_cap = clampedCap;
        req.done = doneCb;
        req.user = reinterpret_cast<uintptr_t>(&ctx);

        const int64_t handle = h->http.get(h->ctx, &req);
        if (handle <= 0) return int(handle);

        std::unique_lock<std::mutex> lk(ctx.mx);
        while (!ctx.done && !g_shutting_down.load(std::memory_order_acquire)) {
            ctx.cv.wait_for(lk, std::chrono::milliseconds(100));
        }
        const bool finished = ctx.done;
        lk.unlock();

        if (!finished) {
            if (h->http.cancel) h->http.cancel(h->ctx, handle);
            return -ECANCELED;
        }
        if (ctx.error != 0) return int(ctx.error);
        if (ctx.flags & PENGVIN_HTTP_TRUNCATED) return -EOVERFLOW;
        if (out_status) *out_status = ctx.status;
        if (out_body && out_len) {
            char* buf = static_cast<char*>(malloc(ctx.body.size() + 1));
            if (!buf) return -ENOMEM;
            if (!ctx.body.empty()) memcpy(buf, ctx.body.data(), ctx.body.size());
            buf[ctx.body.size()] = '\0';
            *out_body = buf;
            *out_len = ctx.body.size();
        }
        return 0;
    } catch (...) {
        return -EIO;
    }
}

// ===========================================================================
// ViceHook SDK + Native PengVIn bridge implementations
// ===========================================================================

VH_API void scriptRegister(void*, void (*)()) {}
VH_API void scriptUnregister(void*) {}
VH_API void scriptRegisterAdditionalThread(void*, void (*)()) {}

VH_API void scriptWait(uint32_t ms) {
    yieldFiberFrame(static_cast<double>(ms));
}

VH_API void nativeInit(uint64_t id) {
    g_native_hash = id;
    g_native_argc = 0;
}

VH_API void nativePush64(uint64_t cell) {
    if (g_native_argc < 32) {
        g_native_args[g_native_argc++] = cell;
    }
}

VH_API uint64_t* nativeCall() {
    std::memset(g_native_results, 0, sizeof(g_native_results));
    const auto* h = g_host.load(std::memory_order_acquire);
    if (h && h->natives.invoke && g_native_hash) {
        h->natives.invoke(g_native_hash, g_native_args, g_native_argc, g_native_results, 16);
    }
    return g_native_results;
}

VH_API BOOL nativeExists(uint64_t id) {
    const auto* h = g_host.load(std::memory_order_acquire);
    return (h && h->natives.exists && h->natives.exists(id)) ? TRUE : FALSE;
}

VH_API void keyboardHandlerRegister(KeyboardHandler) {}
VH_API void keyboardHandlerUnregister(KeyboardHandler) {}

VH_API void blockGameInput(uint32_t what) {
    if (!what) return;
    uint32_t mask = 0;
    if (what & VH_BLOCK_KEYBOARD) mask |= PENGVIN_BLOCK_KEYBOARD;
    if (what & VH_BLOCK_PAD_NAV) mask |= PENGVIN_BLOCK_PAD_NAV;
    if (what & (VH_BLOCK_MOUSE | VH_BLOCK_MOUSE_POINTER)) {
        mask |= PENGVIN_BLOCK_MOUSE;
        g_mouse_blocked.store(true, std::memory_order_relaxed);
    }
    const auto* h = g_host.load(std::memory_order_acquire);
    if (h && h->input.block_title && mask) {
        h->input.block_title(h->input.ctx, mask);
    }
}

VH_API void blockGameKey(int vk) {
    const auto* h = g_host.load(std::memory_order_acquire);
    if (vk > 0 && vk < 256 && h && hasAbiV12(h) && h->input_ext.block_key) {
        h->input_ext.block_key(h->input_ext.ctx, static_cast<uint8_t>(vk));
    }
}

VH_API int keyToText(uint32_t vk, char* out, int cap) {
    char tmp[2] = {};
    if (vk >= 'A' && vk <= 'Z') tmp[0] = static_cast<char>(vk);
    else if (vk >= '0' && vk <= '9') tmp[0] = static_cast<char>(vk);
    else if (vk == PENGVIN_VK_SPACE) tmp[0] = ' ';
    else if (vk == PENGVIN_VK_OEM_MINUS) tmp[0] = '-';
    else if (vk == PENGVIN_VK_OEM_PERIOD) tmp[0] = '.';
    else return 0;
    return copyStr(tmp, out, cap);
}

VH_API BOOL getPadState(VhPad* out) {
    if (!out) return FALSE;
    *out = VhPad{};
    pengvin_pad_t merged{};
    bool any = false;
    {
        std::lock_guard<std::mutex> lk(g_pad_mutex);
        for (uint32_t i = 0; i < 4; ++i) {
            if (!g_pad_connected[i]) continue;
            any = true;
            merged.buttons |= g_pads[i].buttons;
            merged.left_trigger = std::max(merged.left_trigger, g_pads[i].left_trigger);
            merged.right_trigger = std::max(merged.right_trigger, g_pads[i].right_trigger);
            if (std::fabs(g_pads[i].left_x) > std::fabs(merged.left_x)) merged.left_x = g_pads[i].left_x;
            if (std::fabs(g_pads[i].left_y) > std::fabs(merged.left_y)) merged.left_y = g_pads[i].left_y;
            if (std::fabs(g_pads[i].right_x) > std::fabs(merged.right_x)) merged.right_x = g_pads[i].right_x;
            if (std::fabs(g_pads[i].right_y) > std::fabs(merged.right_y)) merged.right_y = g_pads[i].right_y;
        }
    }
    if (!any) {
        const auto* h = g_host.load(std::memory_order_acquire);
        if (h && h->input.pad_state && h->input.pad_state(0, &merged)) any = true;
    }
    if (!any) return FALSE;

    uint16_t btns = 0;
    if (merged.buttons & PENGVIN_PAD_DPAD_UP) btns |= 0x0001u;
    if (merged.buttons & PENGVIN_PAD_DPAD_DOWN) btns |= 0x0002u;
    if (merged.buttons & PENGVIN_PAD_DPAD_LEFT) btns |= 0x0004u;
    if (merged.buttons & PENGVIN_PAD_DPAD_RIGHT) btns |= 0x0008u;
    if (merged.buttons & PENGVIN_PAD_MENU) btns |= 0x0010u;
    if (merged.buttons & PENGVIN_PAD_VIEW) btns |= 0x0020u;
    if (merged.buttons & PENGVIN_PAD_LEFT_THUMB) btns |= 0x0040u;
    if (merged.buttons & PENGVIN_PAD_RIGHT_THUMB) btns |= 0x0080u;
    if (merged.buttons & PENGVIN_PAD_LEFT_SHOULDER) btns |= 0x0100u;
    if (merged.buttons & PENGVIN_PAD_RIGHT_SHOULDER) btns |= 0x0200u;
    if (merged.buttons & PENGVIN_PAD_A) btns |= 0x1000u;
    if (merged.buttons & PENGVIN_PAD_B) btns |= 0x2000u;
    if (merged.buttons & PENGVIN_PAD_X) btns |= 0x4000u;
    if (merged.buttons & PENGVIN_PAD_Y) btns |= 0x8000u;

    out->buttons = btns;
    out->leftTrigger = static_cast<uint8_t>(std::clamp(merged.left_trigger * 255.0f, 0.0f, 255.0f));
    out->rightTrigger = static_cast<uint8_t>(std::clamp(merged.right_trigger * 255.0f, 0.0f, 255.0f));
    out->thumbLX = static_cast<int16_t>(std::clamp(merged.left_x * 32767.0f, -32768.0f, 32767.0f));
    out->thumbLY = static_cast<int16_t>(std::clamp(merged.left_y * 32767.0f, -32768.0f, 32767.0f));
    out->thumbRX = static_cast<int16_t>(std::clamp(merged.right_x * 32767.0f, -32768.0f, 32767.0f));
    out->thumbRY = static_cast<int16_t>(std::clamp(merged.right_y * 32767.0f, -32768.0f, 32767.0f));
    return TRUE;
}

VH_API int getPadKind() {
    int k = g_last_pad_kind.load(std::memory_order_relaxed);
    if (k != 0) return k;
    const auto* h = g_host.load(std::memory_order_acquire);
    if (h && h->input.pad_vendor) {
        pengvin_pad_vendor_t v = h->input.pad_vendor(0);
        if (v == PENGVIN_PAD_VENDOR_PLAYSTATION) return VH_PAD_PLAYSTATION;
        if (v == PENGVIN_PAD_VENDOR_XBOX) return VH_PAD_XBOX;
        if (v != PENGVIN_PAD_VENDOR_GENERIC) return VH_PAD_OTHER;
    }
    return 0;
}

VH_API BOOL getMouseState(VhMouse* out) {
    if (!out || out->size < sizeof(VhMouse)) return FALSE;
    const uint32_t sz = out->size;
    *out = VhMouse{};
    out->size = sz;
    const auto* h = g_host.load(std::memory_order_acquire);
    if (!h || (h->input.window_focused && !h->input.window_focused())) return FALSE;
    float px = 0.0f, py = 0.0f;
    bool havePos = h->input.pointer_pos && h->input.pointer_pos(&px, &py);
    const float W = g_overlay_w.load(std::memory_order_relaxed);
    const float H = g_overlay_h.load(std::memory_order_relaxed);
    if (havePos && W > 0.0f && H > 0.0f) {
        out->x = px / W;
        out->y = py / H;
        out->inside = (out->x >= 0.0f && out->x <= 1.0f && out->y >= 0.0f && out->y <= 1.0f) ? TRUE : FALSE;
    } else {
        out->x = 0.0f;
        out->y = 0.0f;
        out->inside = FALSE;
    }
    out->buttons = g_mouse_buttons.load(std::memory_order_relaxed);
    out->wheel = g_mouse_wheel.load(std::memory_order_relaxed);
    return havePos ? TRUE : FALSE;
}

VH_API void drawRect(float x, float y, float w, float h, uint32_t rgba) {
    if ((rgba & 0xFFu) == 0 || !finiteCoord(x) || !finiteCoord(y) || !finiteCoord(w) || !finiteCoord(h)) return;
    DrawCmd cmd;
    cmd.kind = DrawCmd::Rect;
    cmd.x = x;
    cmd.y = y;
    cmd.w = w;
    cmd.h = h;
    cmd.rgba = rgba;
    emitDrawCmd(std::move(cmd));
}

VH_API void drawOutline(float x, float y, float w, float h, uint32_t rgba, float thickness) {
    if ((rgba & 0xFFu) == 0 || !finiteCoord(x) || !finiteCoord(y) || !finiteCoord(w) || !finiteCoord(h) || !finiteCoord(thickness)) return;
    DrawCmd cmd;
    cmd.kind = DrawCmd::Outline;
    cmd.x = x;
    cmd.y = y;
    cmd.w = w;
    cmd.h = h;
    cmd.rgba = rgba;
    cmd.thickness = thickness;
    emitDrawCmd(std::move(cmd));
}

VH_API void drawLine(float x1, float y1, float x2, float y2, float width, uint32_t rgba) {
    if ((rgba & 0xFFu) == 0 || !finiteCoord(x1) || !finiteCoord(y1) || !finiteCoord(x2) || !finiteCoord(y2) || !finiteCoord(width)) return;
    DrawCmd cmd;
    cmd.kind = DrawCmd::Line;
    cmd.x = x1;
    cmd.y = y1;
    cmd.w = x2;
    cmd.h = y2;
    cmd.thickness = std::max(0.0f, width);
    cmd.rgba = rgba;
    emitDrawCmd(std::move(cmd));
}

VH_API void drawPoly(const float* xy, int n, uint32_t rgba) {
    if (!xy || n < 3 || n > 64 || (rgba & 0xFFu) == 0) return;
    for (int i = 0; i < n * 2; ++i) {
        if (!finiteCoord(xy[i])) return;
    }
    DrawCmd cmd;
    cmd.kind = DrawCmd::Poly;
    cmd.rgba = rgba;
    cmd.poly.assign(xy, xy + n * 2);
    emitDrawCmd(std::move(cmd));
}

VH_API void drawTextFont(const char* utf8, float x, float y, float size, uint32_t rgba, int align, int font) {
    if (!utf8 || !*utf8 || (rgba & 0xFFu) == 0 || !finiteCoord(x) || !finiteCoord(y) || !finiteCoord(size) || size <= 0.0f) return;
    DrawCmd cmd;
    cmd.kind = DrawCmd::Text;
    cmd.x = x;
    cmd.y = y;
    cmd.size = size;
    cmd.rgba = rgba;
    cmd.align = align;
    cmd.font = font;
    cmd.text = utf8;
    emitDrawCmd(std::move(cmd));
}

VH_API void drawText(const char* utf8, float x, float y, float size, uint32_t rgba, int align) {
    drawTextFont(utf8, x, y, size, rgba, align, 0);
}

VH_API float getTextWidth(const char* utf8, float size) {
    if (!utf8 || !*utf8 || !finiteCoord(size) || size <= 0.f) return 0.f;
    float units = 0.f;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(utf8);
    while (*p) {
        if (*p < 0x80) {
            units += 0.52f;
            p += 1;
        } else if ((*p & 0xE0) == 0xC0) {
            units += 0.56f;
            p += (p[1] ? 2 : 1);
        } else if ((*p & 0xF0) == 0xE0) {
            units += 1.0f;
            p += (p[1] && p[2] ? 3 : 1);
        } else {
            units += 1.0f;
            p += (p[1] && p[2] && p[3] ? 4 : 1);
        }
    }
    float w = g_overlay_w.load(std::memory_order_relaxed);
    float h = g_overlay_h.load(std::memory_order_relaxed);
    float aspect = (w > 0.f && h > 0.f) ? (h / w) : (9.f / 16.f);
    return units * size * aspect;
}

VH_API float getTextWidthFont(const char* utf8, float size, int /*font*/) {
    return getTextWidth(utf8, size);
}

VH_API int createFont(const char* utf8PathOrFamily, int /*weight*/, BOOL /*italic*/) {
    if (!utf8PathOrFamily || !*utf8PathOrFamily) return -1;
    return 0;  // PengVIn overlay renders using its native font family.
}

VH_API int createTexture(const char* utf8Path) {
    if (!utf8Path || !*utf8Path) return -1;
    // game-preview:* and game-picture:* are unavailable without the D2D/TTPF store.
    if (std::strncmp(utf8Path, "game-preview:", 13) == 0 || std::strncmp(utf8Path, "game-picture:", 13) == 0) return -1;
    std::string resolved = resolveAssetPath(utf8Path);
    if (resolved.empty()) return -1;
    std::lock_guard<std::mutex> lk(g_tex_mutex);
    for (size_t i = 0; i < g_textures.size(); ++i) {
        if (!g_textures[i].is_pixels && g_textures[i].path == resolved) return static_cast<int>(i);
    }
    TexEntry e{};
    e.is_pixels = false;
    e.path = std::move(resolved);
    g_textures.push_back(std::move(e));
    return static_cast<int>(g_textures.size() - 1);
}

VH_API int createTextureFromPixels(const uint32_t* bgra, int width, int height) {
    if (!bgra || width <= 0 || height <= 0 || width > 8192 || height > 8192) return -1;
    const size_t px = static_cast<size_t>(width) * static_cast<size_t>(height);
    TexEntry e{};
    e.is_pixels = true;
    e.width = width;
    e.height = height;
    e.upload_gen = 1;
    e.rgba.resize(px * 4);
    for (size_t i = 0; i < px; ++i) {
        uint32_t c = bgra[i];
        e.rgba[i * 4 + 0] = static_cast<uint8_t>((c >> 16) & 0xFFu);
        e.rgba[i * 4 + 1] = static_cast<uint8_t>((c >> 8) & 0xFFu);
        e.rgba[i * 4 + 2] = static_cast<uint8_t>(c & 0xFFu);
        e.rgba[i * 4 + 3] = static_cast<uint8_t>((c >> 24) & 0xFFu);
    }
    std::lock_guard<std::mutex> lk(g_tex_mutex);
    g_textures.push_back(std::move(e));
    return static_cast<int>(g_textures.size() - 1);
}

VH_API BOOL setTexturePixels(int texture, const uint32_t* bgra, int width, int height) {
    if (texture < 0 || !bgra || width <= 0 || height <= 0 || width > 8192 || height > 8192) return FALSE;
    std::lock_guard<std::mutex> lk(g_tex_mutex);
    if (static_cast<size_t>(texture) >= g_textures.size() || !g_textures[static_cast<size_t>(texture)].is_pixels) return FALSE;
    auto& e = g_textures[static_cast<size_t>(texture)];
    const size_t px = static_cast<size_t>(width) * static_cast<size_t>(height);
    e.width = width;
    e.height = height;
    e.rgba.resize(px * 4);
    for (size_t i = 0; i < px; ++i) {
        uint32_t c = bgra[i];
        e.rgba[i * 4 + 0] = static_cast<uint8_t>((c >> 16) & 0xFFu);
        e.rgba[i * 4 + 1] = static_cast<uint8_t>((c >> 8) & 0xFFu);
        e.rgba[i * 4 + 2] = static_cast<uint8_t>(c & 0xFFu);
        e.rgba[i * 4 + 3] = static_cast<uint8_t>((c >> 24) & 0xFFu);
    }
    e.upload_gen++;
    return TRUE;
}

VH_API void drawImage(int texture, float x, float y, float w, float h, float opacity) {
    if (texture < 0 || !finiteCoord(x) || !finiteCoord(y) || !finiteCoord(w) || !finiteCoord(h) || !finiteCoord(opacity) || opacity <= 0.0f) return;
    DrawCmd cmd;
    cmd.kind = DrawCmd::Image;
    cmd.tex_id = texture;
    cmd.x = x;
    cmd.y = y;
    cmd.w = w;
    cmd.h = h;
    cmd.size = std::clamp(opacity, 0.0f, 1.0f);
    cmd.rgba = 0xFFFFFFFFu;
    emitDrawCmd(std::move(cmd));
}

VH_API void drawImageAdd(int texture, float x, float y, float w, float h, uint32_t tint) {
    if (texture < 0 || !finiteCoord(x) || !finiteCoord(y) || !finiteCoord(w) || !finiteCoord(h) || w <= 0.0f || h <= 0.0f) return;
    DrawCmd cmd;
    cmd.kind = DrawCmd::ImageAdd;
    cmd.tex_id = texture;
    cmd.x = x;
    cmd.y = y;
    cmd.w = w;
    cmd.h = h;
    uint32_t s = tint & 0xFFu;
    uint32_t a = std::min<uint32_t>(255u, s * 2u);
    cmd.rgba = (tint & 0xFFFFFF00u) | a;
    emitDrawCmd(std::move(cmd));
}

VH_API void drawImageFrame(int texture, int frame, float x, float y, float w, float h, float opacity) {
    if (frame < 0) return;
    drawImage(texture, x, y, w, h, opacity);
}

VH_API void drawImagePart(int texture, float sx, float sy, float sw, float sh, float x, float y, float w, float h, float opacity) {
    if (texture < 0 || !finiteCoord(sx) || !finiteCoord(sy) || !finiteCoord(sw) || !finiteCoord(sh) ||
        !finiteCoord(x) || !finiteCoord(y) || !finiteCoord(w) || !finiteCoord(h) || !finiteCoord(opacity) ||
        sw <= 0.0f || sh <= 0.0f || w <= 0.0f || opacity <= 0.0f)
        return;
    DrawCmd cmd;
    cmd.kind = DrawCmd::ImagePart;
    cmd.tex_id = texture;
    cmd.x = x;
    cmd.y = y;
    cmd.w = w;
    cmd.h = h;
    cmd.sx = sx;
    cmd.sy = sy;
    cmd.sw = sw;
    cmd.sh = sh;
    cmd.size = std::clamp(opacity, 0.0f, 1.0f);
    cmd.rgba = 0xFFFFFFFFu;
    emitDrawCmd(std::move(cmd));
}

VH_API void drawImagePartSdf(int texture, float sx, float sy, float sw, float sh, float x, float y, float w, float h, uint32_t rgba, float /*spread*/) {
    if (!(w > 0.0f) || !(h > 0.0f) || (rgba & 0xFFu) == 0) return;
    drawImagePart(texture, sx, sy, sw, sh, x, y, w, h, static_cast<float>(rgba & 0xFFu) / 255.0f);
}

VH_API int gameAtlas(int*, int*, int*, float*) { return -1; }
VH_API int gameAtlasError(char* out, int cap) { return copyStr("gameAtlas unavailable on PengVIn native", out, cap); }
VH_API BOOL gameAtlasFont(int, char* name, int cap, float*, float*) { return copyStr("", name, cap), FALSE; }
VH_API BOOL gameAtlasGlyph(const char*, uint32_t, VhAtlasPlace*) { return FALSE; }
VH_API BOOL gameAtlasIcon(const char*, VhAtlasPlace*) { return FALSE; }
VH_API BOOL gameAtlasIconName(int, char* name, int cap) { return copyStr("", name, cap), FALSE; }
VH_API int gameAtlasAt(const char*, float, int*, int*, int*) { return -1; }
VH_API int gameAtlasAtError(const char*, float, char* out, int cap) { return copyStr("gameAtlasAt unavailable on PengVIn native", out, cap); }
VH_API BOOL gameAtlasAtGlyph(const char*, float, const char*, uint32_t, VhAtlasPlace*) { return FALSE; }
VH_API BOOL gameAtlasAtIcon(float, const char*, VhAtlasPlace*) { return FALSE; }
VH_API int gameAtlasSdf(const char*, int*, int*, int*, float*, float*) { return -1; }
VH_API int gameAtlasSdfError(const char*, char* out, int cap) { return copyStr("gameAtlasSdf unavailable on PengVIn native", out, cap); }
VH_API BOOL gameAtlasSdfGlyph(const char*, const char*, uint32_t, VhAtlasPlace*) { return FALSE; }

VH_API int textStyleCreate(const VhTextStyle* style) {
    if (!style || style->size < 8u) return -1;
    VhTextStyle st{};
    std::memcpy(&st, style, std::min<size_t>(style->size, sizeof(VhTextStyle)));
    st.size = sizeof(VhTextStyle);
    std::lock_guard<std::mutex> lk(g_style_mutex);
    for (size_t i = 0; i < g_styles.size(); ++i) {
        if (std::memcmp(&g_styles[i], &st, sizeof(VhTextStyle)) == 0) return static_cast<int>(i);
    }
    if (g_styles.size() >= kMaxTextStyles) return -1;
    g_styles.push_back(st);
    return static_cast<int>(g_styles.size() - 1);
}

VH_API void drawTextStyled(const char* utf8, float x, float y, float w, float h, int style) {
    if (!utf8 || !*utf8 || style < 0 || !finiteCoord(x) || !finiteCoord(y)) return;
    VhTextStyle st{};
    {
        std::lock_guard<std::mutex> lk(g_style_mutex);
        if (static_cast<size_t>(style) >= g_styles.size()) return;
        st = g_styles[static_cast<size_t>(style)];
    }
    float sz = st.textSize > 0.0f ? st.textSize : 0.02f;
    float lineStep = sz * (st.lineSpacing > 0.0f ? st.lineSpacing : 1.15f);
    float ax = x;
    if (w > 0.0f) {
        if (st.align == 1) ax = x + w * 0.5f;
        else if (st.align == 2) ax = x + w;
    }
    std::vector<std::string> lines;
    const char* p = utf8;
    while (*p) {
        const char* nl = std::strchr(p, '\n');
        std::string seg = nl ? std::string(p, static_cast<size_t>(nl - p)) : std::string(p);
        if (w > 0.0f && (st.fit == VH_TEXT_WRAP || st.fit == VH_TEXT_SHRINK) && getTextWidth(seg.c_str(), sz) > w) {
            std::string cur;
            size_t i = 0;
            while (i < seg.size()) {
                size_t j = seg.find(' ', i);
                std::string word = (j == std::string::npos) ? seg.substr(i) : seg.substr(i, j - i);
                std::string cand = cur.empty() ? word : (cur + " " + word);
                if (!cur.empty() && getTextWidth(cand.c_str(), sz) > w) {
                    lines.push_back(cur);
                    cur = word;
                } else {
                    cur = std::move(cand);
                }
                if (j == std::string::npos) break;
                i = j + 1;
            }
            if (!cur.empty()) lines.push_back(cur);
        } else {
            lines.push_back(std::move(seg));
        }
        if (!nl) break;
        p = nl + 1;
    }
    float cy = y;
    for (const std::string& line : lines) {
        if (h > 0.0f && (cy - y) + sz > h && cy > y) break;
        if (st.shadowRgba & 0xFFu) {
            drawTextFont(line.c_str(), ax + st.shadowX, cy + st.shadowY, sz, st.shadowRgba, st.align, st.font);
        }
        drawTextFont(line.c_str(), ax, cy, sz, st.rgba, st.align, st.font);
        cy += lineStep;
    }
}

VH_API void drawGameText(const char* /*font*/, const char* /*utf8*/, float /*x*/, float /*y*/, float /*w*/, float /*h*/, int /*style*/) {}

VH_API int layerBegin(int layer) {
    if (g_recording_layer > 0) return -1;
    std::lock_guard<std::mutex> lk(g_layer_mutex);
    if (layer == 0) {
        for (size_t i = 0; i < g_layers.size(); ++i) {
            if (!g_layers[i].used) {
                g_layers[i].used = true;
                g_layers[i].cmds.clear();
                g_recording_layer = static_cast<int>(i) + 1;
                g_recording_cmds.clear();
                return g_recording_layer;
            }
        }
        if (g_layers.size() >= kMaxLayers) return -1;
        g_layers.push_back(DrawLayer{true, {}});
        g_recording_layer = static_cast<int>(g_layers.size());
        g_recording_cmds.clear();
        return g_recording_layer;
    }
    if (layer < 1 || static_cast<size_t>(layer) > g_layers.size() || !g_layers[static_cast<size_t>(layer - 1)].used) {
        return -1;
    }
    g_recording_layer = layer;
    g_recording_cmds.clear();
    return layer;
}

VH_API void layerEnd() {
    if (g_recording_layer <= 0) return;
    const int layer = g_recording_layer;
    g_recording_layer = 0;
    std::lock_guard<std::mutex> lk(g_layer_mutex);
    if (layer >= 1 && static_cast<size_t>(layer) <= g_layers.size() && g_layers[static_cast<size_t>(layer - 1)].used) {
        g_layers[static_cast<size_t>(layer - 1)].cmds.swap(g_recording_cmds);
    }
    g_recording_cmds.clear();
}

VH_API void layerDraw(int layer, float dx, float dy) {
    if (layer < 1 || !finiteCoord(dx) || !finiteCoord(dy)) return;
    std::vector<DrawCmd> cmds;
    {
        std::lock_guard<std::mutex> lk(g_layer_mutex);
        if (static_cast<size_t>(layer) > g_layers.size() || !g_layers[static_cast<size_t>(layer - 1)].used) return;
        cmds = g_layers[static_cast<size_t>(layer - 1)].cmds;
    }
    for (DrawCmd& cmd : cmds) {
        if (cmd.kind == DrawCmd::ClipEnd) {
            emitDrawCmd(std::move(cmd));
            continue;
        }
        if (cmd.kind == DrawCmd::Line) {
            cmd.x += dx;
            cmd.y += dy;
            cmd.w += dx;
            cmd.h += dy;
        } else if (cmd.kind == DrawCmd::Poly) {
            for (size_t i = 0; i + 1 < cmd.poly.size(); i += 2) {
                cmd.poly[i] += dx;
                cmd.poly[i + 1] += dy;
            }
        } else {
            cmd.x += dx;
            cmd.y += dy;
        }
        emitDrawCmd(std::move(cmd));
    }
}

VH_API void layerFree(int layer) {
    if (layer < 1) return;
    if (g_recording_layer == layer) {
        g_recording_layer = 0;
        g_recording_cmds.clear();
    }
    std::lock_guard<std::mutex> lk(g_layer_mutex);
    if (static_cast<size_t>(layer) <= g_layers.size()) {
        g_layers[static_cast<size_t>(layer - 1)].used = false;
        g_layers[static_cast<size_t>(layer - 1)].cmds.clear();
    }
}

VH_API void drawBlur(float x, float y, float w, float h, float /*strength*/, uint32_t tint) {
    if (!(w > 0.0f) || !(h > 0.0f)) return;
    if (tint & 0xFFu) drawRect(x, y, w, h, tint);
}

VH_API void drawGradient(float x, float y, float w, float h, uint32_t from, uint32_t to, int across, float radius,
                         float line) {
    if (!finiteCoord(x) || !finiteCoord(y) || !finiteCoord(w) || !finiteCoord(h) ||
        !finiteCoord(radius) || !finiteCoord(line) || !(w > 0.0f) || !(h > 0.0f) ||
        (!(from & 0xFFu) && !(to & 0xFFu)))
        return;
    DrawCmd cmd;
    cmd.kind = DrawCmd::Gradient;
    cmd.x = x;
    cmd.y = y;
    cmd.w = w;
    cmd.h = h;
    cmd.rgba = from;
    cmd.rgba2 = to;
    cmd.font = across ? 1 : 0;
    cmd.size = std::max(0.0f, radius);
    cmd.thickness = std::max(0.0f, line);
    emitDrawCmd(std::move(cmd));
}

VH_API void clipBegin(float x, float y, float w, float h) {
    if (!finiteCoord(x) || !finiteCoord(y) || !finiteCoord(w) || !finiteCoord(h)) return;
    DrawCmd cmd;
    cmd.kind = DrawCmd::ClipBegin;
    cmd.x = x;
    cmd.y = y;
    cmd.w = std::max(0.0f, w);
    cmd.h = std::max(0.0f, h);
    emitDrawCmd(std::move(cmd));
}

VH_API void clipEnd() {
    DrawCmd cmd;
    cmd.kind = DrawCmd::ClipEnd;
    emitDrawCmd(std::move(cmd));
}

VH_API int thumbGet(const char*, const char*, int) { return -1; }
VH_API int thumbGetError(char* out, int cap) { return copyStr("thumbGet unavailable on PengVIn native", out, cap); }

VH_API BOOL vehicleHandlingSet(Vehicle, uint32_t, float) { return FALSE; }
VH_API BOOL vehicleHandlingGet(Vehicle, uint32_t, float*) { return FALSE; }
VH_API void vehicleHandlingReset(Vehicle) {}

VH_API int catalogGet(const char*, char* out, int cap) { return copyStr("", out, cap), -1; }
VH_API int catalogGetError(char* out, int cap) { return copyStr("catalogGet unavailable on PengVIn native", out, cap); }
VH_API int vehicleModFits(Vehicle, uint32_t) { return -1; }
VH_API BOOL vehiclePartValue(uint32_t, uint32_t, float*) { return FALSE; }
VH_API BOOL pedBoneRotationSet(Ped, int, float, float, float) { return FALSE; }
VH_API void pedBoneRotationClear(Ped, int) {}
VH_API BOOL pedBoneTransformSet(Ped, int, float, float, float, float, float, float) { return FALSE; }
VH_API void pedBoneTransformClear(Ped, int) {}

VH_API int cameraViewMode() { return -2; }
VH_API BOOL cameraViewModeSet(int) { return FALSE; }

VH_API BOOL weaponStatGet(uint32_t, const char*, float*) { return FALSE; }
VH_API BOOL weaponStatSet(uint32_t, const char*, float) { return FALSE; }
VH_API BOOL weaponStatClear(uint32_t, const char*) { return FALSE; }

VH_API int pedAmmo(Ped, VhAmmo*, int) { return -1; }
VH_API BOOL pedAmmoSet(Ped, uint32_t, int, int) { return FALSE; }

VH_API BOOL vehiclePedal(Ped, int, float, int) { return FALSE; }
VH_API int vehicleWheels(Ped, VhWheel*, int) { return -1; }

VH_API BOOL itemInfoAdd(uint32_t, uint32_t) { return FALSE; }
VH_API BOOL itemInfoRemove(uint32_t) { return FALSE; }
VH_API BOOL itemInfoHas(uint32_t) { return FALSE; }

VH_API uint32_t radioStationAdd(const char*, const char*, const char*) { return 0; }
VH_API BOOL radioStationRemove(uint32_t) { return FALSE; }
VH_API BOOL radioStationIcon(uint32_t, uint64_t) { return FALSE; }
VH_API BOOL radioStationTune(uint32_t) { return FALSE; }
VH_API uint32_t radioStationNow() { return 0; }

VH_API int pauseRowAdd(const char*, const char*, VhPauseRowFn, void*) { return 0; }
VH_API BOOL pauseRowRemove(int) { return FALSE; }
VH_API BOOL pauseRowInfo(int, VhPauseRowInfo*) { return FALSE; }
VH_API BOOL pauseRowPass(int, BOOL) { return FALSE; }

VH_API int alertOpen(const char*, const char*, const char*) { return 0; }
VH_API BOOL alertUpdate(int, const char*, const char*, const char*) { return FALSE; }
VH_API int alertPoll(int) { return -1; }
VH_API int alertState(int) { return -1; }
VH_API BOOL alertClose(int) { return FALSE; }

VH_API int settingsSectionAdd(const char*) { return 0; }
VH_API BOOL settingsSectionRemove(int) { return FALSE; }

VH_API int textureSwapAdd(const char*, uint64_t, uint32_t, uint32_t, const void*) { return 0; }
VH_API BOOL textureSwapRemove(int) { return FALSE; }
VH_API int textureReplace(const char*, uint64_t, const char*) { return 0; }
VH_API int textureSwapReads(int) { return -1; }

VH_API int pedsDressed(Ped*, int) { return -1; }
VH_API int pedWorn(Ped, VhWornPiece*, int) { return -1; }
VH_API BOOL pedWornRemove(Ped, uint32_t) { return FALSE; }
VH_API BOOL pedWornRemoveCategories(Ped, const uint32_t*, int) { return FALSE; }
VH_API int pedWornKeys(Ped, VhWornKey*, int) { return -1; }
VH_API BOOL pedWornEquip(Ped, const uint8_t*) { return FALSE; }
VH_API int pedBody(Ped, VhBodyControl*, int) { return -1; }
VH_API BOOL pedBodySet(Ped, uint32_t, float) { return FALSE; }

VH_API BOOL getImageInfo(int texture, int* width, int* height, int* frames, int* durationMs) {
    if (texture < 0) return FALSE;
    std::lock_guard<std::mutex> lk(g_tex_mutex);
    if (static_cast<size_t>(texture) >= g_textures.size()) return FALSE;
    const auto& e = g_textures[static_cast<size_t>(texture)];
    if (!e.is_pixels || e.width <= 0 || e.height <= 0) return FALSE;
    if (width) *width = e.width;
    if (height) *height = e.height;
    if (frames) *frames = 1;
    if (durationMs) *durationMs = 0;
    return TRUE;
}

VH_API void preloadTextures(const int*, int) {}

VH_API void releaseTexture(int texture) {
    if (texture < 0) return;
    std::lock_guard<std::mutex> lk(g_tex_mutex);
    if (static_cast<size_t>(texture) < g_textures.size()) {
        g_textures[static_cast<size_t>(texture)].released = true;
    }
}

VH_API void beginMask(const uint8_t*, int, int) {}
VH_API void endMask() {}

VH_API void showNotification(const char* utf8) {
    const auto* h = g_host.load(std::memory_order_acquire);
    if (h && h->toast && utf8 && *utf8) {
        h->toast(h->ctx, strToUtf8(utf8), 4000u);
    }
}

extern "C" bool chaos_water_mode(int mode, float* out_base_z) {
    try {
        const auto m = mode == 1 ? waterfx::Mode::FullWorld
                     : mode == 2 ? waterfx::Mode::NoWater
                                 : waterfx::Mode::Normal;
        return waterfx::setMode(g_host.load(std::memory_order_acquire), m, out_base_z);
    } catch (...) {
        if (out_base_z) *out_base_z = 0.0f;
        return false;
    }
}

extern "C" bool chaos_textureless_available() {
    try {
        return texturelessfx::isAvailable();
    } catch (...) {
        return false;
    }
}

extern "C" bool chaos_textureless_mode(bool on) {
    try {
        return texturelessfx::setEnabled(on);
    } catch (...) {
        return false;
    }
}

extern "C" void chaos_fps_limit(int fps) {
    g_fpsLimit.store(fps <= 0 ? 0 : std::clamp(fps, 1, 240), std::memory_order_release);
}

extern "C" void chaos_fps_hold(bool hold) {
    g_fpsHold.store(hold, std::memory_order_release);
}

extern "C" size_t chaos_format_timestamp(char* out, size_t cap) {
    try {
        return vkfx::formatTimestamp(out, cap);
    } catch (...) {
        if (out && cap > 0) out[0] = '\0';
        return 0;
    }
}

VH_API void logLine(const char* utf8) {
    const auto* h = g_host.load(std::memory_order_acquire);
    vkfx::logMsg(h, PENGVIN_LOG_INFO, utf8);
}

namespace {
constexpr uint64_t kGetEntityScript = 0x5B4D4934A2E49B9Eull;
constexpr uint64_t kIsMissionEntity = 0xB24B442EEC7E6F09ull;
constexpr uint64_t kThisThreadId = 0x9410969FAAADA3CBull;
constexpr uint64_t kHashOfThread = 0xCA4D7C2F8DB34762ull;
constexpr int kScriptLimit[3] = {120, 98, 0};

std::vector<VhScriptSpawns> scriptTally(int onlyKind = -1) {
    std::vector<VhScriptSpawns> out;
    nativeInit(0x6471F11FF69D8A77ull);  // PLAYER_PED_ID
    const uint64_t* pr = nativeCall();
    const Entity player{pr[0], pr[1]};
    for (int kind = VH_WORLD_PEDS; kind <= VH_WORLD_OBJECTS; ++kind) {
        if (onlyKind >= 0 && kind != onlyKind) continue;
        const int n = worldGetAll(kind, nullptr, 0);
        if (n <= 0) continue;
        std::vector<Entity> ents(static_cast<size_t>(n) + 32);
        const int got = std::min<int>(worldGetAll(kind, ents.data(), static_cast<int>(ents.size())), static_cast<int>(ents.size()));
        for (int i = 0; i < got; ++i) {
            if (kind == VH_WORLD_PEDS && ents[i].a == player.a && ents[i].b == player.b) continue;
            nativeInit(kIsMissionEntity);
            nativePush64(ents[i].a);
            nativePush64(ents[i].b);
            if (!(nativeCall()[0] & 0xFF)) continue;
            nativeInit(kGetEntityScript);
            nativePush64(ents[i].a);
            nativePush64(ents[i].b);
            const uint32_t thread = static_cast<uint32_t>(nativeCall()[0]);
            if (!thread) continue;
            VhScriptSpawns* s = nullptr;
            for (auto& o : out) {
                if (o.thread == thread) s = &o;
            }
            if (!s) {
                nativeInit(kHashOfThread);
                nativePush64(thread);
                out.push_back(VhScriptSpawns{thread, static_cast<uint32_t>(nativeCall()[0]), 0, 0, 0});
                s = &out.back();
            }
            (kind == VH_WORLD_VEHICLES ? s->vehicles : kind == VH_WORLD_PEDS ? s->peds : s->objects)++;
        }
    }
    return out;
}

int scriptOwned(int kind) {
    nativeInit(kThisThreadId);
    const uint32_t me = static_cast<uint32_t>(nativeCall()[0]);
    for (const auto& s : scriptTally(kind)) {
        if (s.thread == me) return kind == VH_WORLD_VEHICLES ? s.vehicles : kind == VH_WORLD_PEDS ? s.peds : s.objects;
    }
    return 0;
}

bool atScriptLimit(int kind, const char* what) {
    if (kind < 0 || kind > 2 || !kScriptLimit[kind]) return false;
    const int owned = scriptOwned(kind);
    if (owned < kScriptLimit[kind]) return false;
    vhLog("%s: refused: this script already owns %d %s (limit %d)", what, owned,
          kind == VH_WORLD_VEHICLES ? "vehicles" : "peds", kScriptLimit[kind]);
    return true;
}

constexpr uint64_t kSlotCount = 0x60C53ABAFCC11B47ull;
constexpr uint64_t kEquippedInSlot = 0x4DA0A53541FEDA8Eull;
constexpr uint64_t kRemoveByGuid = 0x6E7EEB7AAE3C48EAull;
constexpr uint64_t kPlayerPed = 0x6471F11FF69D8A77ull;
constexpr uint64_t kWheelParent = 0xBF370DB056C8D3CBull;
constexpr uint32_t kWheelSlots[] = {0x1D2757A5u, 0x2AE8F328u, 0xB0D77466u, 0x7A78C04Du};

struct WheelItem {
    uint32_t key;
    uint64_t retryAt;
    bool failing;
    bool ours;
};
std::vector<WheelItem> g_wheel;
std::vector<uint32_t> g_wheelTakes;

Ped wheelPlayerPed() {
    nativeInit(kPlayerPed);
    const uint64_t* r = nativeCall();
    return Ped{r[0], r[1]};
}

uint64_t wheelGuid(Ped ped, uint32_t key) {
    constexpr uint64_t kInventoryOfPed = 0x5C09919CEC2DCB5Dull;
    if (!ped.valid() || !key) return 0;
    nativeInit(kInventoryOfPed);
    nativePush64(ped.a);
    nativePush64(ped.b);
    const uint64_t inv = static_cast<uint32_t>(nativeCall()[0]);
    uint64_t parent[8] = {0x80000000ull, kWheelParent};
    for (uint32_t slot : kWheelSlots) {
        nativeInit(kSlotCount);
        nativePush64(inv);
        nativePush64(reinterpret_cast<uint64_t>(parent));
        nativePush64(slot);
        const int n = static_cast<int32_t>(nativeCall()[0]);
        for (int i = 0; i < n && i < 64; ++i) {
            uint64_t out[8] = {};
            nativeInit(kEquippedInSlot);
            nativePush64(inv);
            nativePush64(reinterpret_cast<uint64_t>(parent));
            nativePush64(slot);
            nativePush64(static_cast<uint64_t>(i));
            nativePush64(reinterpret_cast<uint64_t>(out));
            nativeCall();
            if (static_cast<uint32_t>(out[2]) == key && out[1]) return out[1];
        }
    }
    return 0;
}

bool wheelTake(Ped ped, uint32_t key) {
    const uint64_t guid = wheelGuid(ped, key);
    if (!guid) return false;
    uint64_t g[8] = {0x80000000ull, guid};
    nativeInit(kRemoveByGuid);
    nativePush64(ped.a);
    nativePush64(ped.b);
    nativePush64(reinterpret_cast<uint64_t>(g));
    nativePush64(0xE4DF46D5u);
    nativeCall();
    if (!g_in_fiber.load(std::memory_order_acquire)) return true;
    for (int frame = 0; frame < 10; ++frame) {
        if (!yieldFiberFrame(0.0)) break;
        if (!wheelGuid(ped, key)) return true;
    }
    return !wheelGuid(ped, key);
}

void wheelItemsTick() {
    if (!onScriptThread() || g_wheelTakes.empty()) return;
    const Ped ped = wheelPlayerPed();
    if (!ped.valid()) return;
    const std::vector<uint32_t> takes = std::exchange(g_wheelTakes, {});
    for (uint32_t key : takes) {
        if (wheelGuid(ped, key)) wheelTake(ped, key);
    }
}

void wheelItemsDrop() {
    if (onScriptThread()) {
        const Ped ped = wheelPlayerPed();
        if (ped.valid()) {
            for (const WheelItem& w : g_wheel) {
                if (w.ours) g_wheelTakes.push_back(w.key);
            }
            for (uint32_t key : g_wheelTakes) wheelTake(ped, key);
        }
    }
    g_wheel.clear();
    g_wheelTakes.clear();
}
}  // namespace

VH_API BOOL scriptSpawnCount(int kind, int* count, int* limit) {
    if (!onScriptThread() || kind < VH_WORLD_PEDS || kind > VH_WORLD_OBJECTS) return FALSE;
    if (count) *count = scriptOwned(kind);
    if (limit) *limit = kScriptLimit[kind];
    return TRUE;
}

VH_API int scriptSpawnCounts(VhScriptSpawns* out, int cap) {
    if (!onScriptThread() || cap < 0 || (cap && !out)) return -1;
    const auto all = scriptTally();
    for (int i = 0; i < cap && i < static_cast<int>(all.size()); ++i) out[i] = all[static_cast<size_t>(i)];
    return static_cast<int>(all.size());
}

VH_API BOOL spawnObject(uint64_t modelKey, Vector3 pos, Object* out) {
    const char* what = "spawnObject";
    uint64_t base = spawnBase(what);
    if (!out || !base) return FALSE;
    uint32_t token = tokenFor(kObjectTask);
    if (!token) return vhLog("%s: no object task type in this script program", what), FALSE;
    uint64_t cells[11] = {modelKey, 0, 0, 0, 1, 0, 0, 0, 0, 0, token};
    std::memcpy(&cells[1], &pos, 16);
    nativeInit(kCreateObject);
    for (uint64_t c : cells) nativePush64(c);
    return finishTask(base, nativeCall()[0], out, what);
}

VH_API BOOL spawnPed(uint64_t modelKey, Vector3 pos, float heading, Ped* out) {
    const char* what = "spawnPed";
    uint64_t base = spawnBase(what);
    if (!out || !base || atScriptLimit(VH_WORLD_PEDS, what)) return FALSE;
    uint32_t token = tokenFor(kPedTask);
    if (!token) return vhLog("%s: no ped task type in this script program", what), FALSE;
    uint64_t cells[14] = {modelKey, 0, 0, 0, 1, 0, 1, 0, 0, static_cast<uint32_t>(-15793149), 1, 0, 0, token};
    std::memcpy(&cells[1], &pos, 16);
    std::memcpy(&cells[3], &heading, 4);
    nativeInit(kCreatePed);
    for (uint64_t c : cells) nativePush64(c);
    if (!finishTask(base, nativeCall()[0], out, what)) return FALSE;
    nativeInit(kSetEntityVisible);
    nativePush64(out->a);
    nativePush64(out->b);
    nativePush64(1);
    nativeCall();
    return TRUE;
}

VH_API BOOL spawnVehicle(uint64_t modelKey, Vector3 pos, float heading, Vehicle* out) {
    const char* what = "spawnVehicle";
    uint64_t base = spawnBase(what);
    if (!out || !base || atScriptLimit(VH_WORLD_VEHICLES, what)) return FALSE;
    uint32_t token = tokenFor(kVehicleTask);
    if (!token) return vhLog("%s: no vehicle task type in this script program", what), FALSE;
    uint64_t cells[14] = {modelKey, 0, 0, 0xFFFFFFFF00000000ull};
    std::memcpy(&cells[4], &pos, 12);
    std::memcpy(&cells[6], &heading, 4);
    cells[7] = 0x10100;
    cells[10] = 0xBF80000000000000ull;
    cells[13] = token;
    nativeInit(kCreateVehicle);
    for (uint64_t c : cells) nativePush64(c);
    return finishTask(base, nativeCall()[0], out, what);
}

namespace {
BOOL giveInternal(const char* what, Ped ped, uint32_t key, uint32_t mode, uint32_t amount, Entity* item = nullptr) {
    uint64_t base = spawnBase(what);
    if (!key || !base) return FALSE;
    uint32_t token = tokenFor(kGiveTask);
    if (!token) token = tokenFor(kVehicleTask);
    if (!token) return vhLog("%s: no give task type in this script program", what), FALSE;
    uint32_t req[12] = {};
    req[4] = key;
    req[6] = mode;
    req[7] = amount;
    req[9] = 0xE4DF46D5u;
    uint64_t cells[10] = {};
    std::memcpy(&cells[0], &ped, sizeof(Entity));
    std::memcpy(&cells[2], req, sizeof(req));
    cells[9] = token;
    nativeInit(kGiveItem);
    for (uint64_t c : cells) nativePush64(c);
    return finishTask(base, nativeCall()[0], item, what);
}
bool pedHasWeapon(Ped ped, uint32_t key) {
    constexpr uint64_t kHasWeapon = 0x770BD74372134FD0ull;
    nativeInit(kHasWeapon);
    nativePush64(ped.a);
    nativePush64(ped.b);
    nativePush64(key);
    nativePush64(0);
    nativePush64(0);
    return (nativeCall()[0] & 0xFF) != 0;
}
}  // namespace

VH_API int itemCount(Ped ped, uint32_t itemKey) {
    if (getGameVersion() != kBuild1021 || !itemKey || !ped.valid() || !onScriptThread()) return -1;
    constexpr uint64_t kInventoryOfPed = 0x5C09919CEC2DCB5Dull;
    constexpr uint64_t kItemCountById = 0x0368842118780FA2ull;
    nativeInit(kInventoryOfPed);
    nativePush64(ped.a);
    nativePush64(ped.b);
    const uint64_t inv = static_cast<uint32_t>(nativeCall()[0]);
    nativeInit(kItemCountById);
    nativePush64(inv);
    nativePush64(itemKey);
    nativePush64(1);
    return static_cast<int32_t>(nativeCall()[0]);
}

VH_API BOOL giveWeapon(Ped ped, uint32_t weaponKey) {
    const int before = itemCount(ped, weaponKey);
    if (!giveInternal("giveWeapon", ped, weaponKey, 2u, 0xFFFFFFFFu, nullptr)) return FALSE;
    const bool has = pedHasWeapon(ped, weaponKey);
    const int after = itemCount(ped, weaponKey);
    if (has || after > before) return TRUE;
    vhLog("giveWeapon: title finished give of 0x%08X but ped did not receive it (count %d -> %d)", weaponKey, before, after);
    return FALSE;
}

VH_API BOOL giveItem(Ped ped, uint32_t itemKey, int count) {
    if (count < 1 || count > 65535) return vhLog("giveItem: count must be 1..65535, not %d", count), FALSE;
    const bool had = pedHasWeapon(ped, itemKey);
    const int before = itemCount(ped, itemKey);
    Entity item{};
    if (!giveInternal("giveItem", ped, itemKey, 1u, static_cast<uint32_t>(count), &item)) return FALSE;
    const bool has = pedHasWeapon(ped, itemKey);
    const int after = itemCount(ped, itemKey);
    if ((has && !had) || after > before) return TRUE;
    vhLog("giveItem: title made 0x%08X but ped did not receive it", itemKey);
    return FALSE;
}

VH_API BOOL wheelItemAdd(uint32_t key) {
    if (!key || !spawnBase("wheelItemAdd")) return FALSE;
    const Ped ped = wheelPlayerPed();
    auto take = std::find(g_wheelTakes.begin(), g_wheelTakes.end(), key);
    const bool taking = take != g_wheelTakes.end();
    if (taking) g_wheelTakes.erase(take);
    const bool had = !taking && wheelGuid(ped, key) != 0;
    if (!had) giveInternal("wheelItemAdd", ped, key, 2u, 0xFFFFFFFFu, nullptr);
    if (!wheelGuid(ped, key)) {
        vhLog("wheelItemAdd: 0x%08X is not in the wheel after the give", key);
        return FALSE;
    }
    auto it = std::find_if(g_wheel.begin(), g_wheel.end(), [&](const WheelItem& w) { return w.key == key; });
    if (it == g_wheel.end()) g_wheel.push_back({key, 0, false, !had});
    else it->ours |= !had;
    return TRUE;
}

VH_API BOOL wheelItemRemove(uint32_t key) {
    if (!onScriptThread()) return FALSE;
    auto it = std::find_if(g_wheel.begin(), g_wheel.end(), [&](const WheelItem& w) { return w.key == key; });
    if (it == g_wheel.end()) return FALSE;
    const bool ours = it->ours;
    g_wheel.erase(it);
    if (!ours) return TRUE;
    if (!g_in_fiber.load(std::memory_order_acquire)) {
        g_wheelTakes.push_back(key);
        return FALSE;
    }
    if (!wheelTake(wheelPlayerPed(), key) && wheelGuid(wheelPlayerPed(), key)) {
        vhLog("wheelItemRemove: title kept 0x%08X", key);
        return FALSE;
    }
    return TRUE;
}

VH_API BOOL wheelItemHas(uint32_t key) {
    return (onScriptThread() && key && wheelGuid(wheelPlayerPed(), key)) ? TRUE : FALSE;
}

VH_API uint32_t itemAwardGrant(uint32_t) { return 0; }
VH_API BOOL shopItemAdd(uint32_t, uint32_t, uint32_t) { return FALSE; }
VH_API BOOL shopItemRemove(uint32_t, uint32_t, uint32_t) { return FALSE; }
VH_API int shopItems(uint32_t, uint32_t*, int) { return -1; }
VH_API int streamFiles(uint32_t, VhStreamFile*, int) { return -1; }

VH_API uint32_t outfitSave(Ped ped) {
    if (!onScriptThread()) return 0;
    constexpr uint64_t kRequestCollection = 0xF3C87E2F9F2FF6B1ull;
    constexpr uint64_t kCopyPedToCollection = 0xB50C7619AE6B8700ull;
    constexpr uint64_t kReleaseCollection = 0x8D7FC24751107432ull;
    nativeInit(kRequestCollection);
    const uint32_t c = static_cast<uint32_t>(nativeCall()[0]);
    if (!c || (c & 0xFFFFu) == 0xFFFFu) return 0;
    nativeInit(kCopyPedToCollection);
    nativePush64(ped.a);
    nativePush64(ped.b);
    nativePush64(c);
    if (!(nativeCall()[0] & 0xFF)) {
        nativeInit(kReleaseCollection);
        nativePush64(c);
        nativeCall();
        return 0;
    }
    return c;
}

VH_API void outfitRelease(uint32_t outfit) {
    if (!onScriptThread() || !outfit || (outfit & 0xFFFFu) == 0xFFFFu) return;
    constexpr uint64_t kReleaseCollection = 0x8D7FC24751107432ull;
    nativeInit(kReleaseCollection);
    nativePush64(outfit);
    nativeCall();
}

VH_API BOOL outfitApply(Ped ped, uint32_t outfit) {
    if (!onScriptThread() || !outfit || (outfit & 0xFFFFu) == 0xFFFFu) return FALSE;
    uint64_t reqFn = resolvePat(EP_OUTFIT_REQUEST);
    if (!reqFn) return FALSE;
    alignas(32) static const uint8_t none[32] = {};
    uint64_t args[4] = {outfit, 6, reinterpret_cast<uint64_t>(none), reinterpret_cast<uint64_t>(none)};
    uint64_t rax = 0;
    if (!callWin64(reqFn, args, 4, &rax)) return FALSE;
    const bool asked = (rax & 0xFF) != 0;
    constexpr uint64_t kCollectionAppearance = 0xAFA09F8BEEEE7FB7ull;
    constexpr uint64_t kRequestLoaded = 0xFCB8DFE9665755DBull;
    constexpr uint64_t kApplyItemToPed = 0x33E80177B03DA5B6ull;
    nativeInit(kCollectionAppearance);
    nativePush64(outfit);
    const uint64_t* r = nativeCall();
    const uint64_t req[2] = {r[0], r[1] & 0xFFFFFFFFull};
    for (int frame = 0;; ++frame) {
        nativeInit(kRequestLoaded);
        nativePush64(req[0]);
        nativePush64(req[1]);
        if (nativeCall()[0] & 0xFF) break;
        if (frame > (asked ? 300 : 60) || !yieldFiberFrame(0.0)) return FALSE;
    }
    nativeInit(kApplyItemToPed);
    nativePush64(ped.a);
    nativePush64(ped.b);
    nativePush64(req[0]);
    nativePush64(req[1]);
    nativePush64(0);
    return (nativeCall()[0] & 0xFF) ? TRUE : FALSE;
}

VH_API BOOL spawnPedOutfit(uint64_t modelKey, Vector3 pos, float heading, uint32_t outfit, Ped* out) {
    if (!spawnPed(modelKey, pos, heading, out)) return FALSE;
    return outfitApply(*out, outfit);
}

VH_API BOOL timecycleSet(uint32_t modifier, float strength) {
    if (!onScriptThread()) return FALSE;
    auto f32 = [](float f) { uint32_t u = 0; std::memcpy(&u, &f, 4); return static_cast<uint64_t>(u); };
    constexpr uint64_t kTransitionTimecycle = 0x0B7E27F3006D85F6ull;
    constexpr uint64_t kTimecycleStrength = 0x3AB3C0C80248B363ull;
    constexpr uint64_t kTimecycleIndex = 0x6C1D4C2C58FAC6BDull;
    nativeInit(kTransitionTimecycle);
    nativePush64(modifier);
    nativePush64(f32(0.0f));
    nativeCall();
    nativeInit(kTimecycleStrength);
    nativePush64(f32(strength));
    nativeCall();
    if (!g_in_fiber.load(std::memory_order_acquire)) return TRUE;
    for (int frame = 0; frame < 10; ++frame) {
        if (!yieldFiberFrame(0.0)) return TRUE;
        nativeInit(kTimecycleIndex);
        if (static_cast<int32_t>(nativeCall()[0]) >= 0) return TRUE;
    }
    return FALSE;
}

VH_API void timecycleClear() {
    if (!onScriptThread()) return;
    auto f32 = [](float f) { uint32_t u = 0; std::memcpy(&u, &f, 4); return static_cast<uint64_t>(u); };
    constexpr uint64_t kClearTimecycle = 0x29CB6E04F1C0B50Dull;
    constexpr uint64_t kTimecycleStrength = 0x3AB3C0C80248B363ull;
    nativeInit(kClearTimecycle);
    nativeCall();
    nativeInit(kTimecycleStrength);
    nativePush64(f32(1.0f));
    nativeCall();
}

VH_API BOOL timecycleVarGet(uint32_t, float*) { return FALSE; }
VH_API BOOL timecycleVarSet(uint32_t, float) { return FALSE; }
VH_API void timecycleVarClear(uint32_t) {}

VH_API int64_t moneyGet(int which) {
    if (!onScriptThread() || getGameVersion() != kBuild1021) return -1;
    if (which == VH_MONEY_WALLET) {
        constexpr uint64_t kPlayerPedId = 0x6471F11FF69D8A77ull;
        constexpr uint64_t kInventoryOfPed = 0x5C09919CEC2DCB5Dull;
        constexpr uint64_t kItemCountById = 0x0368842118780FA2ull;
        nativeInit(kPlayerPedId);
        const uint64_t* p = nativeCall();
        const uint64_t me[2] = {p[0], p[1]};
        nativeInit(kInventoryOfPed);
        nativePush64(me[0]);
        nativePush64(me[1]);
        const uint64_t inv = static_cast<uint32_t>(nativeCall()[0]);
        nativeInit(kItemCountById);
        nativePush64(inv);
        nativePush64(0x7C407083u);
        nativePush64(1);
        return static_cast<int32_t>(nativeCall()[0]);
    }
    static constexpr uint32_t kStat[][2] = {{0, 0}, {0xb2b08393u, 0x25350e5cu}, {0xf910bc27u, 0xb3634b85u}, {0x76ec53b8u, 0xb3634b85u}};
    if (which < VH_MONEY_STASH || which > VH_MONEY_SAVINGS) return -1;
    constexpr uint64_t kStatGetInt = 0x37FD10C1898043D5ull;
    alignas(16) uint64_t id[4] = {kStat[which][0], kStat[which][1], 0, 0};
    alignas(16) int64_t got[2] = {};
    nativeInit(kStatGetInt);
    nativePush64(reinterpret_cast<uint64_t>(id));
    nativePush64(reinterpret_cast<uint64_t>(got));
    return (nativeCall()[0] & 0xFF) ? static_cast<int32_t>(got[0]) : -1;
}

VH_API BOOL moneyAdd(int which, int64_t amount) {
    if (!onScriptThread() || getGameVersion() != kBuild1021) return FALSE;
    if (which != VH_MONEY_WALLET || amount == 0 || amount < -999999999 || amount > 999999999) return FALSE;
    uint64_t fn = resolvePat(amount > 0 ? EP_PAY_CREDIT : EP_PAY_OUT);
    uint64_t noTxAt = resolvePat(EP_NO_TRANSACTION);
    uint64_t invFn = resolvePat(EP_LOCAL_INVENTORY);
    if (!fn || !noTxAt || !invFn) return FALSE;
    uint64_t inv = 0;
    if (!callWin64(invFn, nullptr, 0, &inv) || inv < 0x10000ull) return FALSE;
    uint64_t query = rd64(inv + 0x198ull);
    if (query < 0x10000ull) return FALSE;
    uint32_t none = rd32(noTxAt);
    uint32_t tx = none;
    if (amount < 0 && moneyGet(VH_MONEY_WALLET) < -amount) return FALSE;
    static const uint8_t flags[8] = {};
    constexpr uint32_t kCurrencyCash = 0x7C407083u;
    constexpr uint32_t kPayReason = 0xBC9403C8u;
    constexpr uint32_t kUseReason = 0x518E5C1Cu;
    uint64_t args[6] = {
        amount > 0 ? query : (inv + 0x190ull),
        reinterpret_cast<uint64_t>(&tx),
        kCurrencyCash,
        static_cast<uint64_t>(amount > 0 ? amount : -amount),
        amount > 0 ? kPayReason : kUseReason,
        amount > 0 ? reinterpret_cast<uint64_t>(flags) : 0ull,
    };
    if (!callWin64(fn, args, 6)) return FALSE;
    return tx != none ? TRUE : FALSE;
}

VH_API int worldGetAll(int kind, Entity* out, int cap) {
    if (!onScriptThread() || cap < 0 || (cap && !out)) return -1;
    if (kind < VH_WORLD_PEDS || kind > VH_WORLD_OBJECTS) return -1;
    static constexpr EngPat kPool[] = {EP_PED_POOL, EP_VEHICLE_POOL, EP_OBJECT_POOL};
    static constexpr uint8_t kType[] = {3, 2, 4};
    uint64_t poolGlobal = resolvePat(kPool[kind]);
    uint64_t handleFn = resolvePat(EP_ENTITY_HANDLE);
    if (!poolGlobal || !handleFn) return -1;
    uint64_t at = rd64(poolGlobal);
    struct PoolHeader {
        uint64_t storage;
        uint32_t stride, capacity, used, reserved;
        uint64_t pages, freeHead, slots;
        uint32_t mask, pad;
    } hdr{};
    if (!at || !rd(at, &hdr, sizeof(hdr)) || hdr.storage < 0x10000ull || hdr.slots < 0x10000ull ||
        hdr.stride < 0x40 || hdr.stride > 0x4000 || !hdr.capacity || hdr.capacity > 65536 || !hdr.mask)
        return -1;
    std::vector<uint32_t> flags(hdr.capacity);
    if (!rd(hdr.slots, flags.data(), flags.size() * 4)) return -1;
    int n = 0;
    for (uint32_t i = 0; i < hdr.capacity; ++i) {
        if ((flags[i] & hdr.mask) != hdr.mask) continue;
        uint64_t e = hdr.storage + static_cast<uint64_t>(i) * hdr.stride;
        if (kind != VH_WORLD_VEHICLES) {
            uint8_t et = 0;
            if (!rd(e + 0x30ull, &et, 1) || et != kType[kind]) continue;
        }
        alignas(16) uint64_t h16[2] = {};
        uint64_t args[3] = {e, reinterpret_cast<uint64_t>(h16), 0};
        if (!callWin64(handleFn, args, 3)) continue;
        if (!h16[0] || !h16[1] || h16[0] == ~0ull || h16[1] == ~0ull ||
            static_cast<uint32_t>(h16[0]) == 0xFFFFFFFFu || (h16[0] >> 32) == 0xFFFFFFFFu ||
            static_cast<uint32_t>(h16[1]) == 0xFFFFFFFFu || (h16[1] >> 32) == 0xFFFFFFFFu)
            continue;
        if (n < cap) {
            out[n].a = h16[0];
            out[n].b = h16[1];
        }
        ++n;
    }
    return n;
}

VH_API BOOL poolCapacity(int kind, int* used, int* max) {
    if (kind < VH_WORLD_PEDS || kind > VH_WORLD_OBJECTS) return FALSE;
    static constexpr EngPat kPool[] = {EP_PED_POOL, EP_VEHICLE_POOL, EP_OBJECT_POOL};
    uint64_t poolGlobal = resolvePat(kPool[kind]);
    if (!poolGlobal) return FALSE;
    uint64_t at = rd64(poolGlobal);
    struct PoolHeader {
        uint64_t storage;
        uint32_t stride, capacity, used, reserved;
    } hdr{};
    if (!at || !rd(at, &hdr, sizeof(hdr)) || hdr.storage < 0x10000ull ||
        hdr.stride < 0x40 || hdr.stride > 0x4000 || !hdr.capacity || hdr.capacity > 65536)
        return FALSE;
    if (used) *used = static_cast<int>(hdr.used);
    if (max) *max = static_cast<int>(hdr.capacity);
    return TRUE;
}

VH_API BOOL vehiclePlateGet(Vehicle, char* out, int cap) { return copyStr("", out, cap), FALSE; }
VH_API BOOL vehiclePlateSet(Vehicle, const char*) { return FALSE; }

VH_API int updatesState() { return 0; }
VH_API void updatesAnswer(BOOL) {}
VH_API BOOL updatesCheck() { return FALSE; }
VH_API int updatesStatus(int* requests) {
    if (requests) *requests = 0;
    return 0;
}
VH_API int updatesList(VhUpdate*, int) { return 0; }

VH_API int mapMarkerAdd(Vector3 pos, uint32_t style) { return markerAdd("mapMarkerAdd", pos, style, Entity{}); }
VH_API int mapMarkerAddForEntity(Entity entity, uint32_t style) {
    Vector3 pos{};
    if (!entity.valid() || !entityAt(entity, &pos)) return 0;
    return markerAdd("mapMarkerAddForEntity", pos, style, entity);
}
VH_API BOOL mapMarkerMove(int id, Vector3 pos) {
    auto it = markerFind(id);
    if (it == g_markers.end()) return FALSE;
    it->on = Entity{};
    return markerTo(id, pos) ? TRUE : FALSE;
}
VH_API BOOL mapMarkerName(int id, uint32_t label) {
    if (!label || markerFind(id) == g_markers.end()) return FALSE;
    nativeInit(kBlipLabel);
    nativePush64(static_cast<uint32_t>(id));
    nativePush64(label);
    nativeCall();
    return TRUE;
}
VH_API BOOL mapMarkerSprite(int id, uint32_t sprite) {
    if (!onScriptThread() || !sprite || markerFind(id) == g_markers.end()) return FALSE;
    nativeInit(0xF812ADA38B08B2CDull);
    nativePush64(static_cast<uint32_t>(id));
    nativePush64(sprite);
    nativePush64(1);
    nativeCall();
    return TRUE;
}
VH_API BOOL mapMarkerColour(int id, uint32_t colour) {
    if (!onScriptThread()) return FALSE;
    auto it = markerFind(id);
    if (it == g_markers.end()) return FALSE;
    auto applyMod = [id](uint64_t native, uint32_t hash) {
        nativeInit(native);
        nativePush64(static_cast<uint32_t>(id));
        nativePush64(hash);
        return (nativeCall()[0] & 0xFF) != 0;
    };
    if (it->modifier) {
        applyMod(0xC2873E904FA62842ull, it->modifier);  // BLIP_REMOVE_MODIFIER
        it->modifier = 0;
    }
    if (!colour) return TRUE;
    if (!applyMod(0x40E921D099D2C9B5ull, colour)) {  // BLIP_ADD_MODIFIER
        vhLog("mapMarkerColour: title refused modifier 0x%08X", colour);
        return FALSE;
    }
    it->modifier = colour;
    return TRUE;
}
VH_API BOOL mapMarkerScale(int id, float scale) {
    if (!onScriptThread() || !(scale > 0.0f) || scale > 10.0f || markerFind(id) == g_markers.end()) return FALSE;
    uint32_t u = 0;
    std::memcpy(&u, &scale, 4);
    nativeInit(0x84D05DA82C78BBE9ull);
    nativePush64(static_cast<uint32_t>(id));
    nativePush64(u);
    nativeCall();
    return TRUE;
}
VH_API BOOL mapMarkerInfo(int id, VhMarkerInfo* out) {
    if (!out || !id) return FALSE;
    uint64_t poolGlobal = resolvePat(EP_BLIP_POOL);
    if (!poolGlobal) return FALSE;
    uint64_t poolAt = rd64(poolGlobal);
    struct { uint64_t entries; uint32_t stride, count; } pool{};
    if (!poolAt || !rd(poolAt, &pool, sizeof(pool)) || pool.stride != 0x150 || !pool.entries) return FALSE;
    const uint32_t slot = static_cast<uint32_t>(id) >> 8;
    if (slot >= pool.count) return FALSE;
    uint8_t b[0x150];
    if (!rd(pool.entries + static_cast<uint64_t>(slot) * 0x150ull, b, sizeof(b))) return FALSE;
    int32_t handle = 0;
    std::memcpy(&handle, b + 0x140, 4);
    if (handle != id || b[0x14A]) return FALSE;
    uint64_t spriteRec = 0;
    std::memcpy(&out->style, b + 0x88, 4);
    std::memcpy(&out->category, b + 0x110, 4);
    std::memcpy(&out->scale, b + 0xE8, 4);
    std::memcpy(&spriteRec, b + 0x128, 8);
    out->sprite = spriteRec ? rd32(spriteRec + 8ull) : 0u;
    return TRUE;
}
VH_API BOOL mapMarkerRemove(int id) {
    auto it = markerFind(id);
    if (it == g_markers.end() || !markerGone(id)) return FALSE;
    g_markers.erase(it);
    return TRUE;
}

VH_API int pictureDictionaryLoad(const char*) { return -1; }
VH_API uint32_t mapSpriteAdd(const char*, const char*) { return 0; }
VH_API BOOL mapSpriteSwap(uint32_t, const char*, const char*) { return FALSE; }
VH_API void mapSpriteRestore(uint32_t) {}
VH_API BOOL uiPictureSwap(uint64_t, const char*, const char*) { return FALSE; }
VH_API void uiPictureRestore(uint64_t) {}

// ---- HUD API (v0.14.0) ----------------------------------------------------

VH_API BOOL hudObjective(const char*, int) { return FALSE; }
VH_API BOOL hudObjectiveClear() { return FALSE; }
VH_API int hudObjectiveGet(char* out, int cap) { return copyStr("", out, cap), -1; }
VH_API int hudHint(const char*, const char*, float) { return 0; }
VH_API void hudHintClear(int id) {
    if (!onScriptThread()) return;
    nativeInit(0x028F05B3DB4CB0FAull);
    nativePush64(7);
    nativePush64(static_cast<uint32_t>(id));
    nativeCall();
}
VH_API int hudMessageStatus(int id) {
    if (!onScriptThread()) return 0;
    nativeInit(0x333B03B7D4BE2E66ull);
    nativePush64(7);
    nativePush64(static_cast<uint32_t>(id));
    return static_cast<int32_t>(nativeCall()[0]);
}
VH_API uint32_t hudSubtitle(const char*, int) { return 0; }
VH_API BOOL hudSubtitleClear(uint32_t) { return FALSE; }
VH_API int hudSubtitleCount() { return -1; }
VH_API int hudNotice(int, const char*, float) { return 0; }
VH_API void hudNoticeClear(int kind, int id) {
    if (!onScriptThread()) return;
    nativeInit(0x028F05B3DB4CB0FAull);
    nativePush64(static_cast<uint32_t>(kind));
    nativePush64(static_cast<uint32_t>(id));
    nativeCall();
}
VH_API int hudPrompt(const char*) { return 0; }
VH_API int hudPromptFor(const char*, uint32_t) { return 0; }
VH_API BOOL hudPromptPressed(int handle) {
    if (!onScriptThread() || !handle) return FALSE;
    nativeInit(0xE2C0533AD878339Eull);
    nativePush64(static_cast<uint32_t>(handle));
    return (nativeCall()[0] & 0xFF) ? TRUE : FALSE;
}
VH_API BOOL hudPromptShown(int handle) {
    if (!onScriptThread() || !handle) return FALSE;
    nativeInit(0x22EA7656CB8B9604ull);
    nativePush64(static_cast<uint32_t>(handle));
    return (nativeCall()[0] & 0xFF) ? TRUE : FALSE;
}
VH_API void hudPromptDelete(int handle) {
    if (!onScriptThread() || !handle) return;
    nativeInit(0xB2EC30A6FF121772ull);
    nativePush64(static_cast<uint32_t>(handle));
    nativeCall();
}

VH_API BOOL textLabelSet(uint32_t, const char*) { return FALSE; }
VH_API void textLabelClear(uint32_t) {}
VH_API int textLabelGet(uint32_t, char* out, int cap) { return copyStr("", out, cap), 0; }
VH_API BOOL gameImageSet(void*, uint64_t) { return FALSE; }

// ---- Events API (v0.12.0) -------------------------------------------------

VH_API int eventSubscribe(void* module, const char* name, VhEventHandler handler, void* ctx) {
    if (!handler || !(name && (std::strcmp(name, "*") == 0 || validEventName(name)))) return 0;
    std::lock_guard<std::mutex> lk(g_ev_mutex);
    if (g_ev_subs.size() >= 4096) return 0;
    const int id = g_ev_next_id++;
    g_ev_subs.push_back(EvSub{id, module, name, handler, ctx});
    return id;
}

VH_API BOOL eventUnsubscribe(int id) {
    std::lock_guard<std::mutex> lk(g_ev_mutex);
    for (auto it = g_ev_subs.begin(); it != g_ev_subs.end(); ++it) {
        if (it->id == id) {
            g_ev_subs.erase(it);
            return TRUE;
        }
    }
    return FALSE;
}

VH_API BOOL eventEmit(const char* name, const char* json) {
    if (!validEventName(name)) return FALSE;
    if (!json) json = "null";
    if (std::strlen(json) > 32 * 1024) return FALSE;
    std::lock_guard<std::mutex> lk(g_ev_mutex);
    if (g_ev_subs.empty()) return TRUE;
    if (g_ev_queue.size() >= 1024) return FALSE;
    g_ev_queue.push_back(EvQueued{name, json});
    return TRUE;
}

// ---- Plugin menu pages registry API (v0.12.0) -----------------------------

VH_API int menuPageAdd(void* module, const char* title) {
    if (!title || !*title || std::strlen(title) > 128) return 0;
    std::lock_guard<std::mutex> lk(g_menu_reg_mutex);
    if (g_reg_pages.size() >= 1024) return 0;
    RegPage p{};
    p.id = g_reg_next_page++;
    p.module = module;
    p.title = title;
    g_reg_pages.push_back(std::move(p));
    g_reg_version++;
    return g_reg_pages.back().id;
}

VH_API int menuItemAdd(int page, const VhMenuItem* item) {
    if (!item || item->size < sizeof(VhMenuItem) || !item->label || !*item->label || std::strlen(item->label) > 256) return -1;
    if (item->kind < VH_ITEM_ACTION || item->kind > VH_ITEM_INFO) return -1;
    if (item->kind == VH_ITEM_CHOICE && (!item->options || !*item->options || std::strlen(item->options) > 4096)) return -1;
    if (item->kind == VH_ITEM_SLIDER && (item->min > item->max || item->step <= 0)) return -1;
    std::lock_guard<std::mutex> lk(g_menu_reg_mutex);
    RegPage* p = regPageOf(page);
    if (!p || p->items.size() >= 2000) return -1;
    if (item->kind == VH_ITEM_LINK && !regPageOf(item->link)) return -1;
    RegItem m{};
    m.item = *item;
    m.label = item->label;
    m.options = item->options ? item->options : "";
    m.item.size = sizeof(VhMenuItem);
    m.item.value = clampMenuVal(*item, item->value);
    p->items.push_back(std::move(m));
    for (auto& i : p->items) {
        i.item.label = i.label.c_str();
        i.item.options = i.options.c_str();
    }
    g_reg_version++;
    return static_cast<int>(p->items.size()) - 1;
}

VH_API BOOL menuItemSet(int page, int item, int value) {
    std::lock_guard<std::mutex> lk(g_menu_reg_mutex);
    RegPage* p = regPageOf(page);
    if (!p || item < 0 || item >= static_cast<int>(p->items.size())) return FALSE;
    VhMenuItem& it = p->items[static_cast<size_t>(item)].item;
    const int v = clampMenuVal(it, value);
    if (it.value != v) {
        it.value = v;
        g_reg_version++;
    }
    return TRUE;
}

VH_API BOOL menuPageOpen(int page) {
    std::lock_guard<std::mutex> lk(g_menu_reg_mutex);
    if (!regPageOf(page)) return FALSE;
    g_reg_open_asked = page;
    return TRUE;
}

VH_API uint32_t menuRegistryVersion() {
    std::lock_guard<std::mutex> lk(g_menu_reg_mutex);
    return g_reg_version;
}

VH_API int menuPageList(int* ids, int cap) {
    std::lock_guard<std::mutex> lk(g_menu_reg_mutex);
    for (int i = 0; ids && i < cap && i < static_cast<int>(g_reg_pages.size()); ++i) {
        ids[i] = g_reg_pages[static_cast<size_t>(i)].id;
    }
    return static_cast<int>(g_reg_pages.size());
}

VH_API int menuPageInfo(int page, char* title, int cap) {
    std::lock_guard<std::mutex> lk(g_menu_reg_mutex);
    RegPage* p = regPageOf(page);
    if (!p) return -1;
    copyStr(p->title.c_str(), title, cap);
    return static_cast<int>(p->items.size());
}

VH_API int menuItemInfo(int page, int item, VhMenuItem* out, char* label, int labelCap, char* options, int optionsCap) {
    std::lock_guard<std::mutex> lk(g_menu_reg_mutex);
    RegPage* p = regPageOf(page);
    if (!p || item < 0 || item >= static_cast<int>(p->items.size()) || !out || out->size < sizeof(VhMenuItem)) return -1;
    const RegItem& m = p->items[static_cast<size_t>(item)];
    *out = m.item;
    out->label = nullptr;
    out->options = nullptr;
    out->callback = nullptr;
    out->ctx = nullptr;
    copyStr(m.label.c_str(), label, labelCap);
    copyStr(m.options.c_str(), options, optionsCap);
    return m.item.kind;
}

VH_API BOOL menuItemUse(int page, int item, int value) {
    VhMenuCallback cb = nullptr;
    void* ctx = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_menu_reg_mutex);
        RegPage* p = regPageOf(page);
        if (!p || item < 0 || item >= static_cast<int>(p->items.size())) return FALSE;
        VhMenuItem& it = p->items[static_cast<size_t>(item)].item;
        if (it.kind == VH_ITEM_INFO || it.kind == VH_ITEM_LINK) return FALSE;
        if (it.kind != VH_ITEM_ACTION) {
            const int v = clampMenuVal(it, value);
            if (it.value != v) {
                it.value = v;
                g_reg_version++;
            }
            value = v;
        }
        cb = it.callback;
        ctx = it.ctx;
    }
    if (cb) cb(page, item, value, ctx);
    return TRUE;
}

VH_API int menuTakeOpen() {
    std::lock_guard<std::mutex> lk(g_menu_reg_mutex);
    const int p = g_reg_open_asked;
    g_reg_open_asked = 0;
    return regPageOf(p) ? p : 0;
}

// ---- Audio API (v0.14.0, backed by PengVIn audio.clip_*) ------------------

VH_API int audioPlay(const char* utf8Path, float volume, BOOL /*loop*/) {
    g_audio_error.clear();
    const auto* h = g_host.load(std::memory_order_acquire);
    if (!h || !h->audio.clip_play_file) {
        g_audio_error = "audio unavailable";
        return 0;
    }
    if (!utf8Path || !*utf8Path) {
        g_audio_error = "empty path";
        return 0;
    }
    std::error_code ec;
    if (!fs::is_regular_file(utf8Path, ec)) {
        g_audio_error = "file not found";
        return 0;
    }
    const float vol = std::clamp(volume, 0.0f, 1.0f);
    std::lock_guard<std::mutex> lk(g_audio_mutex);
    for (size_t i = 0; i < kAudioSlots; ++i) {
        auto& s = g_audio_slots[i];
        if (s.active && h->audio.clip_is_playing && !h->audio.clip_is_playing(h->audio.ctx, static_cast<uint32_t>(i))) {
            s.active = false;
        }
        if (!s.active) {
            if (!h->audio.clip_play_file(h->audio.ctx, static_cast<uint32_t>(i), strToUtf8(utf8Path), vol)) {
                g_audio_error = "failed to play sound file";
                return 0;
            }
            s = AudioSlot{};
            s.id = g_audio_next_id++;
            s.host_slot = static_cast<uint32_t>(i);
            s.active = true;
            s.base_vol = vol;
            s.cur_vol = vol;
            return s.id;
        }
    }
    g_audio_error = "too many sounds playing";
    return 0;
}

VH_API int audioPlayAt(const char* utf8Path, Vector3 pos, float range, float volume, BOOL loop) {
    if (!(range > 0.0f)) {
        g_audio_error = "range must be positive";
        return 0;
    }
    int id = audioPlay(utf8Path, 0.0f, loop);
    if (!id) return 0;
    std::lock_guard<std::mutex> lk(g_audio_mutex);
    for (auto& s : g_audio_slots) {
        if (s.active && s.id == id) {
            s.spatial = true;
            s.pos = pos;
            s.range = range;
            s.base_vol = std::clamp(volume, 0.0f, 1.0f);
            s.cur_vol = 0.0f;
            break;
        }
    }
    return id;
}

VH_API int audioError(char* out, int cap) { return copyStr(g_audio_error.c_str(), out, cap); }

VH_API BOOL audioStop(int id) {
    const auto* h = g_host.load(std::memory_order_acquire);
    std::lock_guard<std::mutex> lk(g_audio_mutex);
    for (auto& s : g_audio_slots) {
        if (s.active && s.id == id) {
            if (h && h->audio.clip_stop) h->audio.clip_stop(h->audio.ctx, s.host_slot);
            s.active = false;
            return TRUE;
        }
    }
    return FALSE;
}

VH_API BOOL audioVolume(int id, float volume) {
    const auto* h = g_host.load(std::memory_order_acquire);
    const float vol = std::clamp(volume, 0.0f, 1.0f);
    std::lock_guard<std::mutex> lk(g_audio_mutex);
    for (auto& s : g_audio_slots) {
        if (s.active && s.id == id) {
            s.base_vol = vol;
            if (!s.spatial) {
                s.cur_vol = vol;
                if (h && h->audio.clip_set_volume) h->audio.clip_set_volume(h->audio.ctx, s.host_slot, vol);
            }
            return TRUE;
        }
    }
    return FALSE;
}

VH_API int audioPlaying(int id) {
    const auto* h = g_host.load(std::memory_order_acquire);
    std::lock_guard<std::mutex> lk(g_audio_mutex);
    for (auto& s : g_audio_slots) {
        if (s.id == id && s.active) {
            if (h && h->audio.clip_is_playing && h->audio.clip_is_playing(h->audio.ctx, s.host_slot)) return 1;
            s.active = false;
            return 0;
        }
    }
    return -1;
}

VH_API BOOL audioState(int id, uint64_t* samplesPlayed, float* volume) {
    std::lock_guard<std::mutex> lk(g_audio_mutex);
    for (const auto& s : g_audio_slots) {
        if (s.active && s.id == id) {
            if (samplesPlayed) *samplesPlayed = 0;
            if (volume) *volume = s.cur_vol;
            return TRUE;
        }
    }
    return FALSE;
}

VH_API BOOL audioMove(int id, Vector3 pos) {
    std::lock_guard<std::mutex> lk(g_audio_mutex);
    for (auto& s : g_audio_slots) {
        if (s.active && s.id == id && s.spatial) {
            s.pos = pos;
            return TRUE;
        }
    }
    return FALSE;
}

// ---- Present hook (D3D12 Windows-only; PengVIn uses native Vulkan overlay) -

VH_API int presentRegister(VhPresentFn, void*) { return 0; }
VH_API BOOL presentUnregister(int) { return FALSE; }
VH_API BOOL presentSeen() { return FALSE; }
VH_API int captureScreen(const char*, BOOL) { return 0; }
VH_API int captureScreenState(int) { return -1; }

// ---- Memory, Hooks, Patterns (v0.12.0) ------------------------------------

VH_API BOOL memRead(const void* address, void* out, size_t size) {
    if (!address || !out || size == 0 || size > (64u << 20)) return FALSE;
    return rd(reinterpret_cast<uint64_t>(address), out, size) ? TRUE : FALSE;
}

VH_API BOOL memWrite(void* address, const void* in, size_t size) {
    if (!address || !in || size == 0 || size > (64u << 20)) return FALSE;
    return wr(reinterpret_cast<uint64_t>(address), in, size) ? TRUE : FALSE;
}

VH_API int hookInstall(void*, void* target, void* detour, void** original, const void* expected, int expectedSize) {
    const auto* h = g_host.load(std::memory_order_acquire);
    if (!h || !h->hooks.install_detour || !target || !detour || expectedSize < 0 || expectedSize > 64) return 0;
    uintptr_t tramp = 0;
    if (!h->hooks.install_detour(h->hooks.ctx, reinterpret_cast<uintptr_t>(target),
                                 static_cast<const uint8_t*>(expected), static_cast<size_t>(expectedSize),
                                 reinterpret_cast<uintptr_t>(detour), &tramp))
        return 0;
    if (original) *original = reinterpret_cast<void*>(tramp);
    std::lock_guard<std::mutex> lk(g_hook_mutex);
    const int id = g_hook_next_id++;
    g_hooks_installed.push_back(HookRec{id, reinterpret_cast<uintptr_t>(target)});
    return id;
}

VH_API BOOL hookRemove(int id) {
    const auto* h = g_host.load(std::memory_order_acquire);
    if (!h || !h->hooks.remove_detour) return FALSE;
    std::lock_guard<std::mutex> lk(g_hook_mutex);
    for (auto it = g_hooks_installed.begin(); it != g_hooks_installed.end(); ++it) {
        if (it->id == id) {
            bool ok = h->hooks.remove_detour(h->hooks.ctx, it->target);
            g_hooks_installed.erase(it);
            return ok ? TRUE : FALSE;
        }
    }
    return FALSE;
}

VH_API void* patternFind(const char* pattern, int* count) {
    if (count) *count = 0;
    const auto* h = g_host.load(std::memory_order_acquire);
    if (!pattern || !*pattern || !h || !h->title_base || !h->title_image_size) return nullptr;
    if (hasAbiV12(h) && h->natives_ext.find_pattern_all) {
        uintptr_t matches[16] = {};
        size_t total = h->natives_ext.find_pattern_all(h->natives_ext.ctx, h->title_base, h->title_image_size,
                                                       strToUtf8(pattern), matches, 16);
        if (count) *count = static_cast<int>(std::min<size_t>(total, 16));
        return total > 0 ? reinterpret_cast<void*>(matches[0]) : nullptr;
    }
    if (h->memory.find_pattern) {
        uintptr_t m = h->memory.find_pattern(h->title_base, h->title_image_size, strToUtf8(pattern));
        if (count) *count = m ? 1 : 0;
        return reinterpret_cast<void*>(m);
    }
    return nullptr;
}

VH_API void* getGameImage(size_t* size) {
    const auto* h = g_host.load(std::memory_order_acquire);
    if (!h || !h->title_base) {
        if (size) *size = 0;
        return nullptr;
    }
    if (size) *size = static_cast<size_t>(h->title_image_size);
    return reinterpret_cast<void*>(h->title_base);
}

VH_API void* gameFn(const char*) { return nullptr; }
VH_API int gameFieldInfo(const char*, char* out, int cap) {
    return copyStr("unavailable: game fields not bound on PengVIn native", out, cap), 0;
}
VH_API BOOL gameFieldGet(Entity, const char*, double*) { return FALSE; }
VH_API BOOL gameFieldSet(Entity, const char*, double) { return FALSE; }

VH_API int inputClaim(void* module, const char* owner, const int* keys, int count, const char* label) {
    if (!keys || count < 1 || count > 3) return 0;
    std::vector<int> k = sortedKeys(keys, count);
    for (int vk : k)
        if (vk < 1 || vk > 254) return 0;
    if (k.empty()) return 0;
    std::lock_guard<std::mutex> lk(g_claim_mutex);
    KeyClaim c{g_claim_next_id++, module, owner && *owner ? owner : "a plugin", label && *label ? label : "(no label)", k};
    for (const std::string& with : claimConflictsOf(k, 0)) {
        vhLog("keys: %s for %s (%s) is also %s", comboText(k).c_str(), c.label.c_str(), c.owner.c_str(), with.c_str());
    }
    g_claims.push_back(std::move(c));
    return g_claims.back().id;
}

VH_API void inputRelease(int id) {
    std::lock_guard<std::mutex> lk(g_claim_mutex);
    g_claims.erase(std::remove_if(g_claims.begin(), g_claims.end(), [id](const KeyClaim& c) { return c.id == id; }), g_claims.end());
}

VH_API int inputConflicts(int id, char* out, int cap) {
    std::lock_guard<std::mutex> lk(g_claim_mutex);
    for (const KeyClaim& c : g_claims) {
        if (c.id == id) {
            const std::vector<std::string> with = claimConflictsOf(c.keys, id);
            std::string s;
            for (const std::string& w : with) s += (s.empty() ? "" : "; ") + w;
            copyStr(s.c_str(), out, cap);
            return static_cast<int>(with.size());
        }
    }
    copyStr("", out, cap);
    return -1;
}

VH_API int inputClaimsText(char* out, int cap) {
    std::lock_guard<std::mutex> lk(g_claim_mutex);
    std::string s;
    std::vector<KeyClaim> list = g_claims;
    std::stable_sort(list.begin(), list.end(), [](const KeyClaim& a, const KeyClaim& b) { return a.keys < b.keys; });
    for (const KeyClaim& c : list) {
        const std::vector<std::string> with = claimConflictsOf(c.keys, c.id);
        s += comboText(c.keys) + ": " + c.label + " (" + c.owner + ")" + (with.empty() ? "" : ", also " + with[0]) +
             (with.size() > 1 ? " and " + std::to_string(with.size() - 1) + " more" : "") + "\n";
    }
    s += "--\n";
    for (int w = 0; w < VH_KEY_COUNT; ++w) {
        if (getHookKey(w)) {
            s += comboText({getHookKey(w)}) + ": " + (w == VH_KEY_CONSOLE ? "the console" : "reload plugins") + " (ViceHook)\n";
        }
    }
    s += "--\n";
    for (const KnownKey& k : kKnownKeys) {
        s += comboText(sortedKeys(k.keys, 3)) + ": " + k.what + " (" + k.who + ")\n";
    }
    return copyStr(s.c_str(), out, cap);
}

VH_API int inputOwnerPush(void* module, const char* name, uint32_t block) {
    if (!name || !*name || std::strlen(name) > 100) return 0;
    std::lock_guard<std::mutex> lk(g_owner_mutex);
    if (g_owners.size() >= kOwnersMax) return 0;
    const int id = g_owner_next_id++;
    g_owners.push_back(InputOwner{id, module, name, block & (VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV | VH_BLOCK_MOUSE | VH_BLOCK_MOUSE_POINTER)});
    return id;
}

VH_API BOOL inputOwnerPop(int id) {
    std::lock_guard<std::mutex> lk(g_owner_mutex);
    auto it = std::find_if(g_owners.begin(), g_owners.end(), [id](const InputOwner& o) { return o.id == id; });
    if (it == g_owners.end()) return FALSE;
    g_owners.erase(it);
    return TRUE;
}

VH_API BOOL inputOwnerIsTop(int id) {
    std::lock_guard<std::mutex> lk(g_owner_mutex);
    return (!g_owners.empty() && g_owners.back().id == id) ? TRUE : FALSE;
}

VH_API int inputOwnerTop(char* name, int cap) {
    std::lock_guard<std::mutex> lk(g_owner_mutex);
    copyStr(g_owners.empty() ? "" : g_owners.back().name.c_str(), name, cap);
    return g_owners.empty() ? 0 : g_owners.back().id;
}

VH_API BOOL entityOwnerSet(Entity entity, const char* owner) {
    if (!onScriptThread() || (owner && std::strlen(owner) > kEntityOwnerMax)) return FALSE;
    const bool clear = !owner || !*owner;
    if (!clear && !entityExistsNative(entity)) return FALSE;
    std::lock_guard<std::mutex> lk(g_entity_owner_mutex);
    auto it = std::find_if(g_entity_tags.begin(), g_entity_tags.end(),
                           [&](const EntityTag& t) { return t.entity == entity; });
    if (clear) {
        if (it == g_entity_tags.end()) return FALSE;
        g_entity_tags.erase(it);
        return TRUE;
    }
    if (it != g_entity_tags.end()) {
        it->owner = owner;
        return TRUE;
    }
    if (g_entity_tags.size() >= kEntityTagsMax) pruneEntityTagsLocked();
    if (g_entity_tags.size() >= kEntityTagsMax) return FALSE;
    g_entity_tags.push_back(EntityTag{entity, owner});
    return TRUE;
}

VH_API int entityOwnerGet(Entity entity, char* out, int cap) {
    copyStr("", out, cap);
    if (!onScriptThread()) return 0;
    std::lock_guard<std::mutex> lk(g_entity_owner_mutex);
    auto it = std::find_if(g_entity_tags.begin(), g_entity_tags.end(),
                           [&](const EntityTag& t) { return t.entity == entity; });
    if (it == g_entity_tags.end()) return 0;
    if (!entityExistsNative(entity)) {
        g_entity_tags.erase(it);
        return 0;
    }
    return copyStr(it->owner.c_str(), out, cap);
}

VH_API int entitiesOwnedBy(const char* owner, Entity* out, int cap) {
    if (!onScriptThread()) return 0;
    std::lock_guard<std::mutex> lk(g_entity_owner_mutex);
    pruneEntityTagsLocked();
    int n = 0;
    for (const EntityTag& t : g_entity_tags) {
        if (owner && *owner && t.owner != owner) continue;
        if (out && n < cap) out[n] = t.entity;
        ++n;
    }
    return n;
}

VH_API int getVehicleParts(Vehicle vehicle, uint32_t* out, int cap) {
    if (!vpReady() || !vehicle.valid() || cap < 0 || (cap && !out)) return -1;
    return vpReadParts(vehicle, out, cap);
}
VH_API BOOL addVehiclePart(Vehicle vehicle, uint32_t part) {
    if (!vpReady() || !vehicle.valid()) return FALSE;
    return vpAddPart(vehicle, part) ? TRUE : FALSE;
}
VH_API BOOL removeVehiclePart(Vehicle vehicle, uint32_t part) {
    if (!vpReady() || !vehicle.valid()) return FALSE;
    return vpRemovePart(vehicle, part) ? TRUE : FALSE;
}

namespace {
struct PaintColour {
    uint32_t part, rgb;
};
#include "paintcolours.inc"

struct Lab {
    float L, a, b;
};

Lab toLab(uint32_t rgb) {
    const auto lin = [](float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); };
    const float r = lin(((rgb >> 16) & 255u) / 255.0f);
    const float g = lin(((rgb >> 8) & 255u) / 255.0f);
    const float b = lin((rgb & 255u) / 255.0f);
    const float x = (0.4124564f * r + 0.3575761f * g + 0.1804375f * b) / 0.95047f;
    const float y = 0.2126729f * r + 0.7151522f * g + 0.0721750f * b;
    const float z = (0.0193339f * r + 0.1191920f * g + 0.9503041f * b) / 1.08883f;
    const auto f = [](float t) { return t > 0.008856f ? std::cbrt(t) : 7.787f * t + 16.0f / 116.0f; };
    return {116.0f * f(y) - 16.0f, 500.0f * (f(x) - f(y)), 200.0f * (f(y) - f(z))};
}

struct PaintSlot {
    const PaintColour* parts;
    size_t n;
    std::vector<Lab> lab;
};
PaintSlot g_paint[5] = {
    {kPaint1, std::size(kPaint1), {}}, {kPaint2, std::size(kPaint2), {}}, {kPaint3, std::size(kPaint3), {}},
    {kPaint4, std::size(kPaint4), {}}, {kPaint5, std::size(kPaint5), {}},
};
std::once_flag g_paintLab;

bool nearestPaint(int slot, uint32_t rgb, uint32_t* part, uint32_t* colour, float* distance) {
    if (slot < 1 || slot > 5) return false;
    std::call_once(g_paintLab, [] {
        for (PaintSlot& s : g_paint) {
            for (size_t i = 0; i < s.n; ++i) s.lab.push_back(toLab(s.parts[i].rgb));
        }
    });
    const PaintSlot& s = g_paint[slot - 1];
    const Lab want = toLab(rgb & 0xFFFFFFu);
    size_t best = 0;
    float bestD = 1e30f;
    for (size_t i = 0; i < s.n; ++i) {
        const float dl = s.lab[i].L - want.L;
        const float da = s.lab[i].a - want.a;
        const float db = s.lab[i].b - want.b;
        const float d = dl * dl + da * da + db * db;
        if (d < bestD) {
            bestD = d;
            best = i;
        }
    }
    if (part) *part = s.parts[best].part;
    if (colour) *colour = s.parts[best].rgb;
    if (distance) *distance = std::sqrt(bestD);
    return true;
}
}  // namespace

VH_API BOOL paintNearest(int slot, uint32_t rgb, uint32_t* part, uint32_t* colour, float* distance) {
    return nearestPaint(slot, rgb, part, colour, distance) ? TRUE : FALSE;
}

VH_API BOOL vehiclePaintNearest(Vehicle vehicle, int slot, uint32_t rgb, uint32_t* part, uint32_t* colour, float* distance) {
    uint32_t p = 0;
    if (!nearestPaint(slot, rgb, &p, colour, distance)) return FALSE;
    if (part) *part = p;
    return addVehiclePart(vehicle, p);
}

VH_API void unloadHandlerRegister(void*, void (*handler)()) {
    if (handler) g_unloadHandlers.push_back(handler);
}

VH_API uint32_t getGameVersion() {
    const auto* h = g_host.load(std::memory_order_acquire);
    return h ? h->title_timestamp : 0u;
}
VH_API uint32_t getHookVersion() { return kHookVersion; }
VH_API void* getGameBase() {
    const auto* h = g_host.load(std::memory_order_acquire);
    return h ? reinterpret_cast<void*>(h->title_base) : nullptr;
}
VH_API int getGameBuildName(char* out, int cap) {
    if (getGameVersion() == kBuild1021) return copyStr("1.0.2.1", out, cap);
    char b[32];
    snprintf(b, sizeof(b), "%u", getGameVersion());
    return copyStr(b, out, cap);
}
VH_API bool gameStoryKnown() { return false; }
VH_API int getNativeCount() {
    const auto* h = g_host.load(std::memory_order_acquire);
    if (h && hasAbiV12(h) && h->natives_ext.count) {
        return static_cast<int>(h->natives_ext.count(h->natives_ext.ctx));
    }
    return 0;
}
VH_API int getLayerName(char* out, int cap) { return copyStr("PengVIn (native ABI v1)", out, cap); }
VH_API int getLogPath(char* out, int cap) {
    std::string p = g_data_dir.empty() ? "ViceHook.log" : (g_data_dir + "/ViceHook.log");
    return copyStr(p.c_str(), out, cap);
}
VH_API int getPatterns(char* out, int cap) { return copyStr("PengVIn native ABI v1", out, cap); }
VH_API int getHookBuild(char* out, int cap) { return copyStr("0.28.1 pengvin-native", out, cap); }
VH_API BOOL supportBundle(char* outPath, int cap) { return copyStr("", outPath, cap), FALSE; }
VH_API int getHookFeature(const char* name) {
    if (!name || !*name) return -1;
    if (std::strcmp(name, "outfitApply") == 0 || std::strcmp(name, "spawnPedOutfit") == 0)
        return resolvePat(EP_OUTFIT_REQUEST) ? 1 : 0;
    if (std::strcmp(name, "worldGetAll") == 0 || std::strcmp(name, "poolCapacity") == 0 ||
        std::strcmp(name, "scriptSpawnCount") == 0 || std::strcmp(name, "scriptSpawnCounts") == 0)
        return (resolvePat(EP_PED_POOL) && resolvePat(EP_ENTITY_HANDLE)) ? 1 : 0;
    if (std::strcmp(name, "mapMarkerInfo") == 0)
        return resolvePat(EP_BLIP_POOL) ? 1 : 0;
    if (std::strcmp(name, "moneyAdd") == 0)
        return (resolvePat(EP_PAY_CREDIT) && resolvePat(EP_LOCAL_INVENTORY)) ? 1 : 0;
    if (std::strcmp(name, "hudObjective") == 0 || std::strcmp(name, "hudHint") == 0 ||
        std::strcmp(name, "hudSubtitle") == 0 || std::strcmp(name, "hudNotice") == 0 ||
        std::strcmp(name, "hudPrompt") == 0 || std::strcmp(name, "hudPromptFor") == 0 ||
        std::strcmp(name, "presentRegister") == 0 || std::strcmp(name, "captureScreen") == 0 ||
        std::strcmp(name, "rpfModInstall") == 0 || std::strcmp(name, "flowRun") == 0 ||
        std::strcmp(name, "addStoryCash") == 0 || std::strcmp(name, "textLabelSet") == 0 ||
        std::strcmp(name, "timecycleVarSet") == 0 || std::strcmp(name, "pedBoneRotationSet") == 0 ||
        std::strcmp(name, "pedBoneTransformSet") == 0 || std::strcmp(name, "vehiclePlateGet") == 0 ||
        std::strcmp(name, "vehiclePlateSet") == 0 || std::strcmp(name, "gameAtlas") == 0 ||
        std::strcmp(name, "catalogGet") == 0 || std::strcmp(name, "gameFieldGet") == 0 ||
        std::strcmp(name, "itemAwardGrant") == 0 || std::strcmp(name, "itemInfoAdd") == 0 ||
        std::strcmp(name, "shopItemAdd") == 0 || std::strcmp(name, "streamFiles") == 0 ||
        std::strcmp(name, "pictureDictionaryLoad") == 0 || std::strcmp(name, "scriptList") == 0 ||
        std::strcmp(name, "updatesCheck") == 0 || std::strcmp(name, "supportBundle") == 0 ||
        std::strcmp(name, "thumbGet") == 0 || std::strcmp(name, "vehicleHandlingSet") == 0 ||
        std::strcmp(name, "vehicleHandlingGet") == 0 || std::strcmp(name, "cameraViewMode") == 0 ||
        std::strcmp(name, "cameraViewModeSet") == 0 || std::strcmp(name, "weaponStatGet") == 0 ||
        std::strcmp(name, "weaponStatSet") == 0 || std::strcmp(name, "pedAmmo") == 0 ||
        std::strcmp(name, "pedAmmoSet") == 0 || std::strcmp(name, "vehiclePedal") == 0 ||
        std::strcmp(name, "vehicleWheels") == 0 || std::strcmp(name, "radioStationAdd") == 0 ||
        std::strcmp(name, "pauseRowAdd") == 0 || std::strcmp(name, "alertOpen") == 0 ||
        std::strcmp(name, "settingsSectionAdd") == 0 || std::strcmp(name, "textureSwapAdd") == 0 ||
        std::strcmp(name, "textureReplace") == 0 || std::strcmp(name, "pedsDressed") == 0 ||
        std::strcmp(name, "pedWorn") == 0 || std::strcmp(name, "pedWornKeys") == 0 ||
        std::strcmp(name, "pedWornEquip") == 0 || std::strcmp(name, "pedBody") == 0 ||
        std::strcmp(name, "pedBodySet") == 0 || std::strcmp(name, "phoneAppAdd") == 0 ||
        std::strcmp(name, "phoneHomeApps") == 0 || std::strcmp(name, "phoneThreads") == 0 ||
        std::strcmp(name, "phoneScreenShow") == 0)
        return 0;
    return 1;
}
VH_API float getPluginTime(int, float* most) {
    if (most) *most = 0.0f;
    return -1.0f;
}
VH_API int getHookKey(int which) {
    if (which == VH_KEY_CONSOLE) return 0;
    if (which == VH_KEY_RELOAD) return 0;
    return -1;
}
VH_API BOOL setHookKey(int, int) { return FALSE; }
VH_API void setPerfLog(BOOL) {}
VH_API void requestPluginReload() {}
VH_API void pluginsReload() {}
VH_API int getPluginCount() { return 0; }
VH_API int getPluginNeeds(int, char* out, int cap) { return copyStr("", out, cap), 0; }
VH_API int getPluginInfo(int, char* name, int cap, uint32_t* error) {
    if (error) *error = 0;
    return copyStr("", name, cap);
}
VH_API BOOL gameInView() {
    const auto* h = g_host.load(std::memory_order_acquire);
    return (h && h->input.window_focused && h->input.window_focused()) ? TRUE : FALSE;
}

VH_API BOOL addStoryCash() { return FALSE; }
VH_API int flowRun(const char*, char* out, int cap) { return copyStr("flow unavailable on PengVIn native", out, cap); }
VH_API BOOL getFlowState(VhFlow* out) {
    if (out) *out = VhFlow{};
    return FALSE;
}
VH_API BOOL setFlowRunning(BOOL) { return FALSE; }
VH_API int getFlowActiveNodes(uint32_t*, int) { return 0; }
VH_API uint32_t holdGameSaves(uint32_t) { return 0; }
VH_API void dropHeldSaves(uint32_t) {}
VH_API int autosaveRunning() {
    uint64_t jobGlobal = resolvePat(EP_AUTOSAVE_JOB);
    if (!jobGlobal) return 0;
    uint64_t job = rd64(jobGlobal);
    if (!job) return 0;
    return rd32(job + 8ull) == 1u ? 1 : 0;
}
VH_API BOOL nativeWatch(uint64_t, NativeWatcher) { return FALSE; }
VH_API int scriptList(uint32_t*, uint32_t*, int) { return -1; }
VH_API void* scriptStatics(uint32_t, uint32_t) { return nullptr; }
VH_API BOOL scriptFunctionCall(uint32_t, uint32_t, const uint64_t*, int, uint64_t*, int) { return FALSE; }
VH_API BOOL scriptNativeAs(uint32_t, uint64_t, const uint64_t*, int, uint64_t*, int) { return FALSE; }
VH_API BOOL phoneAppAdd(uint32_t, uint64_t) { return FALSE; }
VH_API BOOL phoneAppRemove(uint32_t) { return FALSE; }
VH_API int phoneAppShown(uint32_t) { return 0; }
VH_API int phoneHomeApps(uint32_t*, int) { return -1; }
VH_API int phoneHomeStatus(uint32_t*, uint32_t*, int) { return -1; }
VH_API int phoneHomeGeneration() { return -1; }
VH_API uint32_t phoneFocusedApp() { return 0; }
VH_API int phoneThreads(VhPhoneThread*, int) { return -1; }
VH_API int phoneMessages(uint32_t, uint32_t*, int) { return -1; }
VH_API int phoneMessageState(uint32_t) { return -1; }
VH_API BOOL phoneScreenShow(int) { return FALSE; }
VH_API BOOL phoneScreenOpen() { return FALSE; }

// ---- vicerpf mods (Windows-only) ------------------------------------------
VH_API int rpfModInstall(const char*) { return 0; }
VH_API int rpfModUninstall(const char*) { return 0; }
VH_API int rpfModList() { return 0; }
VH_API int rpfModJobState(int) { return VH_RPFMOD_UNKNOWN; }
VH_API int rpfModJobOutput(int, char* out, int cap) { return copyStr("rpfMod unavailable on PengVIn native", out, cap), -1; }
VH_API int rpfModInfo(char* out, int cap) { return copyStr("vicerpf unavailable on PengVIn native", out, cap); }

// ---- Native PengVIn bridge helpers ----------------------------------------

VH_API const char* vhDataDir() { return g_data_dir.c_str(); }
VH_API const char* vhModDir() { return g_mod_dir.c_str(); }

VH_API bool vhIsKeyDown(uint8_t vk) {
    const auto* h = g_host.load(std::memory_order_acquire);
    if (h && h->input.window_focused && !h->input.window_focused()) return false;
    if (h && h->input.is_key_down) return h->input.is_key_down(vk);
    return g_key_down[vk].load(std::memory_order_relaxed);
}

VH_API uint64_t vhNowMs() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - g_start_time).count());
}

VH_API void vhSyncMenuInputState(bool open, bool textInput, const uint8_t openVks[2], const uint8_t navMask[256]) {
    g_menu_open.store(open, std::memory_order_release);
    g_text_input.store(textInput, std::memory_order_release);
    if (openVks) {
        g_open_vks[0].store(openVks[0], std::memory_order_relaxed);
        g_open_vks[1].store(openVks[1], std::memory_order_relaxed);
    }
    if (navMask) {
        for (size_t i = 0; i < 256; ++i) {
            g_nav_vks[i].store(navMask[i] != 0, std::memory_order_relaxed);
        }
    }
}

VH_API bool vhActionFiberBusy() {
    return g_active_fiber.load(std::memory_order_acquire) != 0;
}

VH_API bool vhScreenSize(int* w, int* h) {
    float ow = g_overlay_w.load(std::memory_order_relaxed);
    float oh = g_overlay_h.load(std::memory_order_relaxed);
    if (!(ow > 0.0f) || !(oh > 0.0f)) return false;
    if (w) *w = static_cast<int>(ow);
    if (h) *h = static_cast<int>(oh);
    return true;
}

VH_API bool vhRunActionFiber(void (*fn)(void*), void* user) {
    if (!fn) return false;
    const auto* h = g_host.load(std::memory_order_acquire);
    if (g_in_fiber.load(std::memory_order_acquire)) {
        fn(user);
        return true;
    }
    if (h && hasAbiV12(h) && h->fibers.spawn) {
        if (g_active_fiber.load(std::memory_order_acquire) != 0) {
            return false;
        }
        auto* task = new FiberTask{fn, user};
        uint64_t handle = h->fibers.spawn(h->fibers.ctx, fiberEntry, reinterpret_cast<uintptr_t>(task));
        if (handle != 0) {
            g_active_fiber.store(handle, std::memory_order_release);
            return true;
        }
        delete task;
    }
    fn(user);
    return true;
}

// ---- Chaos VI PengVIn helpers ---------------------------------------------

extern "C" bool chaos_pengvin_is_readable(uint64_t addr, size_t len) {
    try {
        return readable(addr, len);
    } catch (...) {
        return false;
    }
}

extern "C" bool chaos_pengvin_read(uint64_t addr, void* out, size_t len) {
    try {
        return rd(addr, out, len);
    } catch (...) {
        return false;
    }
}

extern "C" bool chaos_pengvin_write(uint64_t addr, const void* data, size_t len) {
    try {
        return wr(addr, data, len);
    } catch (...) {
        return false;
    }
}

extern "C" bool chaos_pengvin_run_guarded(void (*fn)(uintptr_t), uintptr_t arg) {
    try {
        const auto* h = g_host.load(std::memory_order_acquire);
        if (h && h->memory_ext.run_guarded) {
            uint32_t sig = 0;
            uintptr_t fault_addr = 0;
            return h->memory_ext.run_guarded(h->memory_ext.ctx, fn, arg, &sig, &fault_addr);
        }
        if (fn) fn(arg);
        return true;
    } catch (...) {
        return false;
    }
}

extern "C" bool chaos_pengvin_is_key_down(uint8_t vk) {
    try {
        return vhIsKeyDown(vk);
    } catch (...) {
        return false;
    }
}

extern "C" void chaos_pengvin_sync_input(bool menu_open, bool text_input) {
    try {
        g_menu_open.store(menu_open, std::memory_order_release);
        g_text_input.store(text_input, std::memory_order_release);
    } catch (...) {
    }
}

extern "C" const char* chaos_pengvin_mod_dir() {
    return g_mod_dir.c_str();
}

extern "C" const char* chaos_pengvin_data_dir() {
    return g_data_dir.c_str();
}

extern "C" bool chaos_pengvin_format_action(uint32_t action_id, char* out, size_t cap) {
    try {
        if (!out || cap == 0) return false;
        out[0] = '\0';
        const auto* h = g_host.load(std::memory_order_acquire);
        if (!h || !action_id || !h->actions_ext.format_binding) return false;
        const size_t n = h->actions_ext.format_binding(h->actions_ext.ctx, action_id, reinterpret_cast<uint8_t*>(out), cap - 1);
        out[std::min(n, cap - 1)] = '\0';
        return n > 0;
    } catch (...) {
        if (out && cap > 0) out[0] = '\0';
        return false;
    }
}

extern "C" bool chaos_pengvin_spawn_worker(void (*fn)(void*), void* user) {
    try {
        return vhRunActionFiber(fn, user);
    } catch (...) {
        return false;
    }
}

extern "C" uint64_t chaos_pengvin_title_tls_block() {
    try {
        const auto* h = g_host.load(std::memory_order_acquire);
        return (h && h->memory.title_tls_block) ? static_cast<uint64_t>(h->memory.title_tls_block()) : 0;
    } catch (...) {
        return 0;
    }
}
