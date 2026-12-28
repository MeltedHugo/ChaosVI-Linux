#include "win_compat.h"
#include <curl/curl.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <ctype.h>
#include <deque>
#include <map>
#include <mutex>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "natives.h"  // ViceHook SDK: natives, plus main.h for drawRect / drawText / nativeExists
extern "C" int chaos_bridge_connect_twitch();
extern "C" int chaos_bridge_connect_proxy();
extern "C" void chaos_bridge_set_state(int vkcapture_wanted, int twitch_wanted, int http_port,
                                       int github_wanted, const char* owncast_host, int owncast_port);
extern "C" void chaos_bridge_stop_game_relays(void);
extern "C" bool chaos_water_mode(int mode, float* out_base_z);
extern "C" bool chaos_textureless_available();
extern "C" bool chaos_textureless_mode(bool on);
extern "C" void chaos_fps_limit(int fps);
extern "C" void chaos_fps_hold(bool hold);
extern "C" int vh_host_listen_loopback(uint16_t port, uint32_t backlog, uint16_t* out_port);
extern "C" int vh_host_http_get(const char* url, const char* headers, uint32_t timeout_ms, uint64_t body_cap,
                                uint32_t* out_status, char** out_body, size_t* out_len);

inline curl_socket_t bridgeOpenSocketCb(void*, curlsocktype purpose, struct curl_sockaddr*) {
    if (purpose != CURLSOCKTYPE_IPCXN) return CURL_SOCKET_BAD;
    const int fd = chaos_bridge_connect_proxy();
    return fd >= 0 ? curl_socket_t(fd) : CURL_SOCKET_BAD;
}
inline int bridgeSockOptCb(void*, curl_socket_t, curlsocktype) {
    return CURL_SOCKOPT_ALREADY_CONNECTED;
}
inline void applyBridgeProxy(CURL* curl) {
    curl_easy_setopt(curl, CURLOPT_PROXY, "http://127.0.0.1:1");
    curl_easy_setopt(curl, CURLOPT_HTTPPROXYTUNNEL, 1L);
    curl_easy_setopt(curl, CURLOPT_OPENSOCKETFUNCTION, bridgeOpenSocketCb);
    curl_easy_setopt(curl, CURLOPT_SOCKOPTFUNCTION, bridgeSockOptCb);
}
/// Restricts allowed libcurl protocols and redirects across both libcurl >= 7.85 and older distro libcurl.
inline void restrictCurlProtocols(CURL* curl, bool allowHttp, long maxRedirs) {
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, maxRedirs);
#if LIBCURL_VERSION_NUM >= 0x075500
    const char* protos = allowHttp ? "http,https" : "https";
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, protos);
    if (maxRedirs > 0) curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, protos);
#else
    const long protos = allowHttp ? long(CURLPROTO_HTTP | CURLPROTO_HTTPS) : long(CURLPROTO_HTTPS);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS, protos);
    if (maxRedirs > 0) curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, protos);
#endif
}
static std::atomic<bool> g_curlInitialized{false};
// v0.14.0: effects come from Lua packs only (C++ pack DLLs are no longer loaded). An effect a Lua file adds is
// described by this, as the old C++ pack header did.
enum ChaosLength { CHAOS_INSTANT = 0, CHAOS_SHORT = 1, CHAOS_LONG = 2, CHAOS_META = 3 };
struct ChaosEffect {
    const char* name;
    const char* category;
    int length;  // a ChaosLength
    const char* desc;
    void (*start)(void);
    void (*tick)(double dt);
    void (*stop)(void);
    int (*usable)(void);
    const char* conflict;  // effects with the same conflict name never run at once
    int weight;            // 1-10 (0: 5)
    int startsOff;         // off (weight 0) until turned on in the menu
    float duration;        // 0: use Timing setting; > 0: custom length in seconds
    const char* metaCat;   // optional override: "certainly_deadly", "probably_deadly", "harmless", "screen"
};
extern "C" int cvi_audio_play_utf8(const char* path, float volume);  // audio_impl.c
extern "C" int cvi_audio_play_wav_mem(const void* data, size_t size, float volume);
extern "C" void cvi_audio_stop_all(void);
extern "C" void cvi_audio_shutdown(void);
inline int cvi_audio_play(const wchar_t* path, float volume) {
    if (!path) return -3;
    return cvi_audio_play_utf8(normPathW(path).c_str(), volume);
}
#include "lua.h"  // v0.12.0: Lua effect packs (Lua compiled as C++, so no extern "C")
#include "lualib.h"
#include "lauxlib.h"
#include <utility>
#include <array>

#define KEROSENE_CALL  // the callbacks' old calling-convention mark (Kerosene's addon API); plain functions now

namespace {

#include "menu.inc"

KeroItem g_masterItem = 0;
bool g_on = false;
bool g_overlay = true;
int g_interval = 30;    // seconds between effects
int g_shortSecs = 30, g_longSecs = 90;  // timed effect lengths
int g_metaSecs = 0, g_metaEvery = 300;  // v0.10.27: g_metaSecs 0 = the Long Effect Time // how long a meta effect lasts, and how often one comes
bool g_metaOn = true;
double g_metaNext = 0;
float g_chaosSpeed = 1.f;  // meta: the timer to the next effect runs this fast
float g_lenMul = 1.f;      // meta: new effects last this many times their length
int g_multi = 1;           // meta (Combo Time): effects started each time the timer runs out
int g_shownAs = -1;        // an effect's start can set this: the list shows that effect's name instead (the fakes)
bool g_noChaos = false;    // meta: nothing starts when the timer runs out
bool g_hideUi = false;     // meta: the overlay is hidden
bool g_noPause = false;    // No Pausing effect: blocks pause & map keys
std::vector<int> g_history;  // the last effects started (not metas), newest last
int g_pick = 0;
double g_now = 0, g_next = 0;
bool g_cancelling = false;  // stopAll in progress: effects that act when they run out (the vehicle bomb) stay quiet

// ---------------------------------------------------------------------------------------------------------------
// Small helpers (mirroring Kerosene's game.cpp)
// ---------------------------------------------------------------------------------------------------------------
Ped self() { return PLAYER::PLAYER_PED_ID(); }
bool exists(const Entity& e) { return e.valid() && ENTITY::DOES_ENTITY_EXIST(e); }
Vector3 vec(float x, float y, float z) { return Vector3{x, y, z, 0.f}; }
Vector3 coords(const Entity& e) { return ENTITY::GET_ENTITY_COORDS(e, FALSE); }
float dist(Vector3 a, Vector3 b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}
Vehicle myVehicle() { return PED::GET_VEHICLE_PED_IS_USING(self(), FALSE); }
bool inVehicle() { return exists(myVehicle()) && PED::IS_PED_IN_ANY_VEHICLE(self(), FALSE, FALSE, FALSE); }
Entity mover() {
    const Vehicle v = myVehicle();
    return exists(v) ? v : self();
}
std::atomic<uint64_t> g_rng{0};
int rnd() {
    uint64_t x = g_rng.load(std::memory_order_relaxed);
    if (!x) x = (uint64_t(__rdtsc()) ^ (uint64_t(GetTickCount64()) << 21) ^ (uint64_t(GetCurrentProcessId()) << 40)) | 1;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    g_rng.store(x, std::memory_order_relaxed);
    return int((x * 0x2545F4914F6CDD1Dull) >> 33);  // 0 .. 2^31-1
}
float frand(float lo, float hi) { return lo + (hi - lo) * float(rnd()) / 2147483647.f; }

// The game's 32-bit name hash (Kerosene util.cpp joaat): weather and camera shake names.
uint32_t joaat(const char* s) {
    uint32_t h = 0;
    for (; *s; ++s) {
        char c = *s;
        if (c >= 'A' && c <= 'Z') c = char(c + 32);
        h += static_cast<uint8_t>(c);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

// An impulse scaled by mass, so the same number moves a ped and a truck alike (Kerosene sandbox.cpp push()).
void push(const Entity& e, float fx, float fy, float fz) {
    ENTITY::APPLY_FORCE_TO_ENTITY(e, 1, vec(fx, fy, fz), vec(0, 0, 0), 0, FALSE, TRUE, TRUE, FALSE, TRUE);
}

void notify(const char* text) { showNotification(text); }
void logLine(const char* text) {
    char line[600];
    snprintf(line, sizeof line, "[Chaos VI] %s", text);
    ::logLine(line);  // ViceHook.log
}

namespace perf {
double ms() {
    static LARGE_INTEGER f{};
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return double(c.QuadPart) * 1000.0 / double(f.QuadPart);
}
struct Stats { double since = 0, tickSum = 0, tickMax = 0, ownSum = 0, ownMax = 0, worstDt = 0, luaMax = 0; int frames = 0, hitches = 0, hitchesLogged = 0; const char* name = ""; };
std::map<int, Stats> g_run;  // the timed effects running now
double g_luaMs = 0;          // this frame: Lua work that was waiting (chaos.wait, spawns, chaos.run)
double g_lastHitchLog = -10.0;
void begin(int idx, const char* name) {
    g_run[idx] = Stats{g_now};
    g_run[idx].name = name;
}
void tick(int idx, double took) {
    auto it = g_run.find(idx);
    if (it == g_run.end()) return;
    it->second.tickSum += took;
    it->second.tickMax = std::max(it->second.tickMax, took);
}
void frame(double dt, double own) {
    // Only log live hitches when Chaos VI itself actually caused a spike (or severe freeze alongside our work),
    // rate-limited so slow frames or background loads don't flood the log.
    const bool chaosSpike = own >= 15.0 || (dt > 0.25 && own >= 5.0);
    if (chaosSpike && !g_run.empty() && (g_now - g_lastHitchLog) >= 3.0) {
        std::string names;
        bool log = false;
        for (auto& kv : g_run) {
            if (kv.second.hitchesLogged < 3) {
                log = true;
                ++kv.second.hitchesLogged;
            }
            names += (names.empty() ? "" : ", ") + std::string(kv.second.name);
        }
        if (log) {
            g_lastHitchLog = g_now;
            char m[300];
            snprintf(m, sizeof m, "perf: hitch %.0f ms (Chaos VI %.2f ms; running: %s)", dt * 1000.0, own, names.c_str());
            logLine(m);
        }
    }
    for (auto& kv : g_run) {
        Stats& st = kv.second;
        ++st.frames;
        st.ownSum += own;
        st.ownMax = std::max(st.ownMax, own);
        st.luaMax = std::max(st.luaMax, g_luaMs);
        st.worstDt = std::max(st.worstDt, dt);
        if (dt > 0.05) ++st.hitches;
    }
    g_luaMs = 0;
}
void end(int idx, const char* name) {
    auto it = g_run.find(idx);
    if (it == g_run.end()) return;
    const Stats& st = it->second;
    if (st.tickMax >= 5.0 || st.ownMax >= 10.0) {
        const double secs = std::max(0.001, g_now - st.since);
        char m[400];
        snprintf(m, sizeof m, "perf: %s ran %.0f s: tick avg %.2f ms (max %.2f ms), own avg %.2f ms (max %.2f ms, lua %.2f ms); %d over 50 ms (worst %.0f ms)",
                 name, secs, st.frames ? st.tickSum / st.frames : 0.0, st.tickMax, st.frames ? st.ownSum / st.frames : 0.0,
                 st.ownMax, st.luaMax, st.hitches, st.worstDt * 1000.0);
        logLine(m);
    }
    g_run.erase(it);
}
void slow(const char* what, const char* name, double took) {
    if (took < 20.0) return;
    char m[200];
    snprintf(m, sizeof m, "perf: %s%s%s took %.1f ms", what, name ? " " : "", name ? name : "", took);
    logLine(m);
}
}  // namespace perf

// ---- Background jobs: one worker fiber (workerMain) runs them in turn; it may WAIT. Both fibers run on the game's
// script thread and only switch at WAIT, so the queue needs no lock (Kerosene jobs.cpp).
struct Job {
    void (*fn)(void*);
    void* user;
};
std::deque<Job> g_jobs;
bool g_jobRunning = false;  // v0.12.6: the worker is inside a job (Reload Effects waits for it)
void reloadTick();
bool postJob(void (*fn)(void*), void* user) {
    if (g_jobs.size() >= 24) return false;
    g_jobs.push_back({fn, user});
    return true;
}

// ---- What's around you (Kerosene game.cpp nearbyPeds / nearbyVehicles) ----
// GET_PED_NEARBY_PEDS / _VEHICLES write a pointer to the game's own managed array into the first cell of the buffer:
// {type, ?, count, ?, element type, then 16-byte entity references from qword 5}. Every reference is checked again.
constexpr uint64_t kNearbyPeds = 0x8173B594DC070A03ull;
constexpr uint64_t kNearbyVehicles = 0x05DEF27D30079634ull;

bool readablePtr(uint64_t p, size_t n) {
    return chaos_pengvin_is_readable(p, n);
}

template <typename Fill, typename Accept>
void scanManaged(Fill fill, Accept accept) {
    alignas(16) uint64_t buf[8] = {};
    fill(reinterpret_cast<Any>(buf));
    const uint64_t arr = buf[0];
    if (!readablePtr(arr, 0x30)) return;
    const uint64_t* q = reinterpret_cast<const uint64_t*>(arr);
    const uint64_t count = q[2];
    if (count == 0 || count > 512) return;
    if (!readablePtr(arr + 0x28, size_t(count) * 16)) return;
    for (uint64_t i = 0; i < count; ++i) {
        Entity e;
        e.a = q[5 + i * 2];
        e.b = q[6 + i * 2];
        if (e.valid()) accept(e);
    }
}

bool g_nearbyOk = false;  // both natives exist in this game build

// Your story character, kept hidden while Animal Planet or Suspect Is a Furry has you in another ped: never touched.
Ped g_hiddenSelf;

// The peds `from` knows of (its own surroundings), within `radius` of c, added to `out` (no repeats, no players).
void pedsKnownTo(const Ped& from, Vector3 c, float radius, int max, std::vector<Ped>& out) {
    if (!g_nearbyOk || !exists(from)) return;
    const Ped me = self();
    scanManaged([&](Any buf) { PED::GET_PED_NEARBY_PEDS(from, buf, -1); }, [&](const Entity& e) {
        if (int(out.size()) >= max || e == me || (g_hiddenSelf.valid() && e == g_hiddenSelf)) return;
        for (const Ped& o : out)
            if (o == e) return;
        if (!ENTITY::DOES_ENTITY_EXIST(e) || !ENTITY::IS_ENTITY_A_PED(e) || PED::IS_PED_A_PLAYER(e)) return;
        if (dist(coords(e), c) > radius) return;
        out.push_back(e);
    });
}

// v0.14.8: nearest first, each position read once (the sort used to read two positions per comparison: hundreds of
// game calls for a list of 40).
template <class T> void sortByDistance(std::vector<T>& v, Vector3 c) {
    std::vector<std::pair<float, T>> d;
    d.reserve(v.size());
    for (const T& e : v) d.emplace_back(dist(coords(e), c), e);
    std::sort(d.begin(), d.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    for (size_t k = 0; k < v.size(); ++k) v[k] = d[k].second;
}
template <class T>
std::vector<T> poolEntitiesWithin(int kind, float radius, int max, bool isPed, bool* poolOk) {
    std::vector<T> out;
    if (poolOk) *poolOk = false;
    const Ped me = self();
    const Entity refEnt = mover();
    if (!exists(me) || !exists(refEnt)) return out;
    const Vector3 c = coords(refEnt);
    const Vehicle mine = myVehicle();
    static std::vector<Entity> pool(1024);
    int n = worldGetAll(kind, pool.data(), int(pool.size()));
    if (n > int(pool.size())) {
        pool.resize(size_t(n) + 128);
        n = worldGetAll(kind, pool.data(), int(pool.size()));
    }
    if (n >= 0 && poolOk) *poolOk = true;
    std::vector<Entity> raw;
    raw.reserve(size_t(std::max(0, n)) + 64);
    auto addRaw = [&](const Entity& e) {
        if (!exists(e)) return;
        for (const Entity& o : raw)
            if (o == e) return;
        raw.push_back(e);
    };
    for (int i = 0; i < std::min(n, int(pool.size())); ++i) addRaw(pool[size_t(i)]);
    if (g_nearbyOk) {
        if (isPed) {
            scanManaged([&](Any buf) { PED::GET_PED_NEARBY_PEDS(me, buf, -1); }, addRaw);
        } else {
            scanManaged([&](Any buf) { PED::GET_PED_NEARBY_VEHICLES(me, buf); }, addRaw);
        }
    }
    std::vector<std::pair<float, T>> found;
    found.reserve(raw.size());
    for (const Entity& e : raw) {
        if (isPed) {
            if (e == me || (g_hiddenSelf.valid() && e == g_hiddenSelf) || !ENTITY::IS_ENTITY_A_PED(e) ||
                PED::IS_PED_A_PLAYER(e))
                continue;
        } else {
            if (e == mine || !ENTITY::IS_ENTITY_A_VEHICLE(e)) continue;
        }
        const float d = dist(coords(e), c);
        if (d <= radius) found.emplace_back(d, T(e));
    }
    std::sort(found.begin(), found.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    static bool logged[2] = {false, false};
    const int li = isPed ? 0 : 1;
    if (!logged[li]) {
        logged[li] = true;
        char msg[160];
        snprintf(msg, sizeof msg, "chaos: worldGetAll(%s) -> %d (within %.0fm: %zu, closest %.1fm)",
                 isPed ? "PEDS" : "VEHICLES", n, radius, found.size(), found.empty() ? -1.f : found[0].first);
        logLine(msg);
    }
    if (max > 0 && int(found.size()) > max) found.resize(size_t(max));
    out.reserve(found.size());
    for (const auto& it : found) out.push_back(it.second);
    return out;
}

std::vector<Ped> nearbyPeds(float radius, int max) {
    bool poolOk = false;
    std::vector<Ped> out = poolEntitiesWithin<Ped>(VH_WORLD_PEDS, radius, max, true, &poolOk);
    if (poolOk) return out;
    const Ped me = self();
    if (!g_nearbyOk || !me.valid()) return out;
    const Vector3 c = coords(me);
    pedsKnownTo(me, c, radius, max, out);
    sortByDistance(out, c);
    return out;
}

std::vector<Vehicle> nearbyVehicles(float radius, int max) {
    bool poolOk = false;
    std::vector<Vehicle> out = poolEntitiesWithin<Vehicle>(VH_WORLD_VEHICLES, radius, max, false, &poolOk);
    if (poolOk) return out;
    const Ped me = self();
    if (!g_nearbyOk || !me.valid()) return out;
    const Vector3 c = coords(me);
    const Vehicle mine = myVehicle();
    scanManaged([&](Any buf) { PED::GET_PED_NEARBY_VEHICLES(me, buf); }, [&](const Entity& e) {
        if (int(out.size()) >= max || e == mine) return;
        for (const Vehicle& o : out)
            if (o == e) return;
        if (!ENTITY::DOES_ENTITY_EXIST(e) || !ENTITY::IS_ENTITY_A_VEHICLE(e)) return;
        if (dist(coords(e), c) > radius) return;
        out.push_back(e);
    });
    sortByDistance(out, c);
    return out;
}

std::vector<Ped> pedsWide(float radius, size_t max);         // v0.12.4, below
std::vector<Vehicle> vehiclesWide(float radius, size_t max);

// Push everything in `list` away from `c` (Kerosene sandbox.cpp pushAway).
template <typename List>
void pushAwayAll(const List& list, Vector3 c, float radius, float strength, float upShare) {
    for (const Entity& e : list) {
        if (!exists(e)) continue;
        const Vector3 p = coords(e);
        float dx = p.x - c.x, dy = p.y - c.y;
        const float l = std::sqrt(dx * dx + dy * dy);
        if (l < 0.05f) { dx = 0.f; dy = 1.f; } else { dx /= l; dy /= l; }
        const float k = strength * (1.f - 0.5f * std::min(1.f, dist(p, c) / std::max(radius, 0.1f)));
        if (ENTITY::IS_ENTITY_A_PED(e)) PED::SET_PED_CAN_RAGDOLL(e, TRUE);
        push(e, dx * k, dy * k, k * upShare);
    }
}

// ---- Line probe (Kerosene sandbox.cpp probe): where a line first hits the map (1), a vehicle (2) or a prop (16)
bool probe(Vector3 from, Vector3 to, const Entity& ignore, Vector3* at) {
    const int h = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(from, to, 1 | 2 | 16, ignore, 7);
    alignas(16) uint64_t hit[2] = {}, end[2] = {}, normal[2] = {}, ent[2] = {};
    const uint32_t st = vh::invoke<uint32_t>(0xAEF704E212175383ull, h, hit, end, normal, ent, FALSE);
    if (st != 2 || !(hit[0] & 0xFF)) return false;
    memcpy(at, end, sizeof(Vector3));
    return true;
}
// The floor under a point: a line down from `top` to 8 m under `at`.
bool floorUnder(Vector3 at, float top, const Entity& ignore, float* z) {
    Vector3 hit{};
    if (!probe(vec(at.x, at.y, top), vec(at.x, at.y, at.z - 8.f), ignore, &hit)) return false;
    *z = hit.z;
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Effect state
// ---------------------------------------------------------------------------------------------------------------

bool inCutscene();
int seatIn(const Ped& p, const Vehicle& v);
extern std::vector<Entity> g_swapMade;

// ---- Safe landing: you take no damage until you've landed (ejector seat, yeets, gravity jumps)
bool g_godOn = false;       // the God Mode effect is running: leave invincibility alone
bool g_cutsceneGod = false; // cutscene protection is holding god mode on the player
double g_safeFrom = -1;     // when the safe spell started (re-armed on landing); -1: off
void safeStart() {
    if (!g_godOn && !g_cutsceneGod) ENTITY::SET_ENTITY_INVINCIBLE(self(), TRUE);
    g_safeFrom = g_now;
}
void safeEnd() {
    if (!g_godOn && !g_cutsceneGod) ENTITY::SET_ENTITY_INVINCIBLE(self(), FALSE);
    g_safeFrom = -1;
}

// ---- Flight: you on foot, moved through the air by us every frame.
// Kerosene found that a velocity set on a ped barely holds (lab sbxtest slam, 2026-12-13: "40 m/s" fell like a plain
// fall), and pushes never lift a standing ped, which is why v0.1's yeets hardly moved you. So, as Ground Slam does,
// you're placed along your own path each frame (SET_ENTITY_COORDS_NO_OFFSET) with the velocity set to match. A line
// probe ahead stops you at walls and ceilings instead of passing through them; one down finds the floor to land on.
struct Fly {
    bool on;
    float vx, vy, vz;
    float grav;   // share of normal gravity
    float drag;   // sideways slow-down, per second
    float vdrag;  // up/down slow-down, per second (zero gravity: you drift to a stop)
    double from;
};
Fly g_fly{};
constexpr float kStand = 1.03f;  // your position is this far over your feet standing (Kerosene lab sbxtest jump)

void flyStart(float vx, float vy, float vz, float grav, float drag, float vdrag) {
    g_fly = {true, vx, vy, vz, grav, drag, vdrag, g_now};
    safeStart();
}

// Knocked out: a yeet sends you as a ragdoll. The SDK has no SET_PED_TO_RAGDOLL; Kerosene's Ragdoll Gun found that
// TASK_KNOCKED_OUT(ped, 0, FALSE) makes a ragdoll on the next frame but drops health to 10 (given back while you're
// down), and CLEAR_PED_TASKS ends it: you stand up about 1.7 s later (research/sandbox/NOTES.md). Kerosene only does it
// to NPCs; on you it's untested. You get up kKoAfterLanding after the flight ends, 25 s at most.
struct Knockout {
    bool on;
    int hp;          // your health before it
    double getUp;    // 0 while still flying
    double from;
    double sent;     // v0.14.9: when the get-up was sent (0: not yet); you're up once you're no longer a ragdoll
    bool hard;       // the instant get-up was sent too
    double still;    // since when you've been nearly still (0: moving)
    double minUntil; // optional minimum ragdoll time (used by Ragdoll effect)
};
Knockout g_ko{};
constexpr double kKoAfterLanding = 0.4;
extern bool g_selfAirborne;  // a throw (below) still has you in the air

bool wantsUp() {  // you're trying to move: a stick pushed or a move, jump or sprint key/button held
    static const Hash lr = joaat("INPUT_MOVE_LR"), ud = joaat("INPUT_MOVE_UD"), jump = joaat("INPUT_JUMP"), sprint = joaat("INPUT_SPRINT");
    return std::fabs(PAD::GET_CONTROL_NORMAL(0, lr)) > 0.4f || std::fabs(PAD::GET_CONTROL_NORMAL(0, ud)) > 0.4f ||
           PAD::IS_CONTROL_PRESSED(0, jump) || PAD::IS_CONTROL_PRESSED(0, sprint);
}
void knockOut(double minSecs = 0.0) {
    const Ped me = self();
    if (!exists(me) || PED::IS_PED_DEAD_OR_DYING(me, TRUE) || inCutscene()) return;
    if (!g_ko.on) g_ko.hp = ENTITY::GET_ENTITY_HEALTH(me);
    g_ko.on = true;
    g_ko.getUp = 0;
    g_ko.from = g_now;
    g_ko.sent = 0;
    g_ko.hard = false;
    g_ko.still = 0;
    g_ko.minUntil = minSecs > 0.0 ? g_now + minSecs : 0.0;
    PED::SET_PED_CAN_RAGDOLL(me, TRUE);
    TASK::TASK_KNOCKED_OUT(me, 0, FALSE);
}
void koTick() {
    const Ped me = self();
    const bool alive = exists(me) && !PED::IS_PED_DEAD_OR_DYING(me, TRUE);
    if (alive && ENTITY::GET_ENTITY_HEALTH(me) < g_ko.hp && ENTITY::GET_ENTITY_HEALTH(me) <= 10)
        ENTITY::SET_ENTITY_HEALTH(me, g_ko.hp, Entity{}, FALSE, FALSE);  // the knockout's drop to 10, given back
    // landed: thrown or not (Ragdoll), lying nearly still for 0.3 s
    if (alive && ENTITY::GET_ENTITY_SPEED(me) < 1.0f) {
        if (g_ko.still == 0) g_ko.still = g_now;
    } else g_ko.still = 0;
    const bool minDone = g_now >= g_ko.minUntil;
    const bool rested = minDone && g_ko.still > 0 && g_now - g_ko.still >= 0.3 && g_now - g_ko.from > 0.5;
    if (g_ko.getUp == 0 && !g_fly.on && !g_selfAirborne && (rested || g_now - g_ko.from > 15.0)) {
        g_ko.getUp = g_now + kKoAfterLanding;
        char m[96];
        snprintf(m, sizeof m, "chaos: ko: landed %.1f s after the knockout", g_now - g_ko.from);
        logLine(m);
    }
    if (minDone && g_ko.getUp > 0 && g_now < g_ko.getUp && alive && wantsUp()) g_ko.getUp = g_now;
    if (alive && g_now - g_ko.from < 25.0 && (g_ko.getUp == 0 || g_now < g_ko.getUp)) return;
    // Try soft CLEAR_PED_TASKS first to let an organic get-up animation start; if the player hasn't begun getting
    // up within 0.8 s (TASK_KNOCKED_OUT on ground often ignores soft clear), fall back to CLEAR_PED_TASKS_IMMEDIATELY.
    const bool rag = alive && PED::IS_PED_RAGDOLL(me);
    const bool gettingUp = alive && TASK::IS_PED_GETTING_UP(me);
    const bool koFlag = alive && PED::WAS_PED_KNOCKED_OUT(me);
    auto done = [&](const char* how) {
        char m[160];
        snprintf(m, sizeof m, "chaos: ko: up %.1f s after the knockout (%s)", g_now - g_ko.from, how);
        logLine(m);
        g_ko.on = false;
    };
    if (!alive || inVehicle()) return done(!alive ? "not alive" : "in a vehicle");
    if (g_ko.sent == 0) {
        TASK::CLEAR_PED_TASKS(me, FALSE, FALSE);
        g_ko.sent = g_now;
        return;
    }
    if (!rag && !gettingUp && !koFlag && g_now - g_ko.sent >= 0.25) {
        return done(g_now - g_ko.from >= 25.0 ? "25 s cap" : "landed");
    }
    if (!gettingUp && !g_ko.hard && g_now - g_ko.sent >= 0.8) {
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(me, FALSE, FALSE);
        g_ko.hard = true;
        return;
    }
    if (g_now - g_ko.sent > 6.0) done("gave up: still a ragdoll");
}
void flyEnd() {
    g_fly.on = false;
    if (g_safeFrom >= 0) g_safeFrom = g_now;  // still safe for a moment after landing
}
void flyTick(double dt) {
    const Ped me = self();
    if (!exists(me) || inVehicle() || PED::IS_PED_DEAD_OR_DYING(me, TRUE) || ENTITY::IS_ENTITY_IN_WATER(me) ||
        g_now - g_fly.from > 25.0) {
        flyEnd();
        return;
    }
    const float t = float(std::min(dt, 0.1));
    g_fly.vz -= 9.8f * g_fly.grav * t;
    if (g_fly.vdrag > 0.f) g_fly.vz *= std::exp(-g_fly.vdrag * t);
    if (g_fly.drag > 0.f) {
        const float k = std::exp(-g_fly.drag * t);
        g_fly.vx *= k;
        g_fly.vy *= k;
    }
    const Vector3 at = coords(me);
    Vector3 to = vec(at.x + g_fly.vx * t, at.y + g_fly.vy * t, at.z + g_fly.vz * t);
    Vector3 hit{};
    const float hs = std::sqrt(g_fly.vx * g_fly.vx + g_fly.vy * g_fly.vy);
    if (hs > 0.1f && probe(at, vec(to.x + g_fly.vx / hs * 0.5f, to.y + g_fly.vy / hs * 0.5f, at.z), me, &hit)) {
        g_fly.vx = g_fly.vy = 0.f;  // a wall: stop short of it and drop
        to.x = at.x;
        to.y = at.y;
    }
    if (g_fly.vz > 0.f && probe(at, vec(to.x, to.y, to.z + 1.0f), me, &hit)) {
        g_fly.vz = 0.f;  // a ceiling
        to.z = at.z;
    }
    float fz = 0.f;
    if (g_ko.on && PED::IS_PED_RAGDOLL(me) && g_fly.vz <= 0.f && floorUnder(to, at.z + 0.3f, me, &fz) && to.z - fz < 0.45f) {
        ENTITY::SET_ENTITY_VELOCITY(me, vec(g_fly.vx * 0.6f, g_fly.vy * 0.6f, 0.f));
        flyEnd();
        return;
    }
    if (g_fly.vz <= 0.f && floorUnder(to, at.z + 0.3f, me, &fz) && to.z - fz < kStand + 0.05f) {
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(me, vec(to.x, to.y, fz + kStand), FALSE, FALSE, FALSE, -1.0f);
        ENTITY::SET_ENTITY_VELOCITY(me, vec(0.f, 0.f, 0.f));
        flyEnd();
        return;
    }
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(me, to, FALSE, FALSE, FALSE, -1.0f);
    ENTITY::SET_ENTITY_VELOCITY(me, vec(g_fly.vx, g_fly.vy, g_fly.vz));
}

void safeTick() {
    if (g_safeFrom < 0 || g_fly.on) return;
    // mover(): seated mid-yeet (a Boomazoom), you stay safe until the vehicle lands
    if (g_now - g_safeFrom > 1.0 && (!ENTITY::IS_ENTITY_IN_AIR(mover()) || g_now - g_safeFrom > 20.0)) safeEnd();
}

struct Thrown { Entity e; Vector3 v; double at, thrown, kicked; bool me; };
std::vector<Thrown> g_thrown;
bool g_selfAirborne = false;  // you were thrown: not up again until you've landed
double g_selfThrownAt = 0;
struct DownedPed { Ped p; int hp; double getUp; };
std::vector<DownedPed> g_downedPeds;
void throwEntity(const Entity& e, Vector3 v, bool me) {
    for (Thrown& t : g_thrown)
        if (t.e == e) { t.v = v; return; }
    g_thrown.push_back({e, v, g_now, 0.0, 0.0, me});
    if (me) { g_selfAirborne = true; g_selfThrownAt = g_now; }
}
void throwTick() {
    for (size_t i = 0; i < g_thrown.size();) {
        Thrown& t = g_thrown[i];
        bool done = !exists(t.e) || g_now - t.at > 2.0;
        if (!done && t.thrown == 0) {
            const bool rag = PED::IS_PED_RAGDOLL(t.e) != FALSE;
            if (rag) t.thrown = g_now;
            else if (g_now - t.at > 1.0) {
                if (t.me) {  // you never went down: the old Flight instead
                    flyStart(t.v.x, t.v.y, t.v.z, 1.f, 0.f, 0.f);
                    logLine("chaos: throw: you didn't go down as a ragdoll in 1 s: carried by the script instead");
                    done = true;
                } else t.thrown = g_now;
            } else if (g_now - t.kicked > 0.25) {
                push(t.e, t.v.x * 0.1f, t.v.y * 0.1f, 3.f);
                t.kicked = g_now;
            }
        }
        if (!done && t.thrown > 0) {
            ENTITY::SET_ENTITY_VELOCITY(t.e, t.v);
            done = g_now - t.thrown > 0.25;
        }
        if (done) {
            g_thrown[i] = g_thrown.back();
            g_thrown.pop_back();
        } else ++i;
    }
    if (g_selfAirborne) {
        const Ped me = self();
        const bool thrownNow = std::any_of(g_thrown.begin(), g_thrown.end(), [](const Thrown& t) { return t.me; });
        // v0.14.9 (trace): landed once you've been nearly still for 0.3 s. Slower than 2.5 m/s alone was also true at
        // the top of the throw, and IS_ENTITY_IN_AIR stays true for a ragdoll lying on the ground.
        static double stillSince = 0;
        if (ENTITY::GET_ENTITY_SPEED(me) < 1.0f) {
            if (stillSince < g_selfThrownAt) stillSince = g_now;
        } else stillSince = 0;
        if (!exists(me) || g_fly.on ||
            (!thrownNow && g_now - g_selfThrownAt > 0.6 &&
             ((stillSince >= g_selfThrownAt && g_now - stillSince >= 0.3) || g_now - g_selfThrownAt > 12.0)))
            g_selfAirborne = false;
    }
    for (size_t i = 0; i < g_downedPeds.size();) {
        DownedPed& d = g_downedPeds[i];
        const bool alive = exists(d.p) && !PED::IS_PED_DEAD_OR_DYING(d.p, TRUE);
        if (alive && ENTITY::GET_ENTITY_HEALTH(d.p) < d.hp && ENTITY::GET_ENTITY_HEALTH(d.p) <= 10)
            ENTITY::SET_ENTITY_HEALTH(d.p, d.hp, Entity{}, FALSE, FALSE);  // the knockout's drop to 10, given back
        if (alive && g_now < d.getUp) { ++i; continue; }
        if (alive) TASK::CLEAR_PED_TASKS(d.p, FALSE, FALSE);
        g_downedPeds[i] = g_downedPeds.back();
        g_downedPeds.pop_back();
    }
}
// You, thrown at v as a ragdoll, safe until you land (a ragdoll already, as after Ragdoll: thrown as you are).
void throwMe(Vector3 v) {
    const Ped me = self();
    if (!exists(me) || inCutscene()) return;
    if (!(g_ko.on && PED::IS_PED_RAGDOLL(me))) {
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(me, FALSE, FALSE);  // out of whatever you were doing, as the ejector does
        knockOut();
    } else {
        g_ko.getUp = 0;
        g_ko.from = g_now;
    }
    safeStart();
    throwEntity(me, v, true);
}
// An NPC knocked down and thrown (Peds Go Flying).
void throwPed(const Ped& p, Vector3 v) {
    if (!exists(p) || PED::IS_PED_DEAD_OR_DYING(p, TRUE) || PED::IS_PED_A_PLAYER(p) || ENTITY::IS_ENTITY_A_MISSION_ENTITY(p)) return;
    const int hp = ENTITY::GET_ENTITY_HEALTH(p);
    PED::SET_PED_CAN_RAGDOLL(p, TRUE);
    TASK::TASK_KNOCKED_OUT(p, 0, FALSE);
    bool known = false;
    for (DownedPed& d : g_downedPeds)
        if (d.p == p) { d.getUp = g_now + 5.0; known = true; }
    if (!known) g_downedPeds.push_back({p, hp, g_now + 5.0});
    throwEntity(p, v, false);
}

std::vector<Vehicle> g_light;
float g_gravShare = 1.f;
bool g_zeroG = false;
double g_lightScan = 0, g_prevAt = -1;
Vector3 g_prevPos{};

void gravStart(float share) {
    g_gravShare = share;
    g_zeroG = share <= 0.f;
    g_lightScan = 0;
    g_prevAt = -1;
}
void gravTick(double dt) {
    const bool cut = inCutscene();
    if (g_now >= g_lightScan) {
        g_lightScan = g_now + 0.5;
        std::vector<Vehicle> want;
        const Vehicle mine = myVehicle();
        if (!cut && exists(mine)) want.push_back(mine);
        for (const Vehicle& v : nearbyVehicles(120.f, 48))
            if (v != mine && !ENTITY::IS_ENTITY_A_MISSION_ENTITY(v)) want.push_back(v);
        for (const Vehicle& v : g_light)
            if (exists(v) && std::find(want.begin(), want.end(), v) == want.end()) ENTITY::SET_ENTITY_HAS_GRAVITY(v, TRUE);
        for (const Vehicle& v : want)
            if (std::find(g_light.begin(), g_light.end(), v) == g_light.end()) {
                ENTITY::SET_ENTITY_HAS_GRAVITY(v, FALSE);
                if (g_zeroG) push(v, frand(-0.5f, 0.5f), frand(-0.5f, 0.5f), frand(1.f, 2.5f));  // drift off the road
            }
        g_light.swap(want);
    }
    const float down = 9.8f * g_gravShare * float(std::min(dt, 0.1));
    if (down > 0.f)
        for (const Vehicle& v : g_light)
            if (exists(v)) push(v, 0.f, 0.f, -down);

    if (cut) {
        g_prevAt = -1;
        return;
    }
    // On foot: your speed from where you were last frame (the SDK has no GET_ENTITY_VELOCITY).
    const Ped me = self();
    const Vector3 at = coords(me);
    const bool haveV = g_prevAt >= 0 && g_now - g_prevAt > 0.001;
    float vx = 0.f, vy = 0.f, vz = 0.f;
    if (haveV) {
        const float k = 1.f / float(g_now - g_prevAt);
        vx = std::max(-15.f, std::min(15.f, (at.x - g_prevPos.x) * k));
        vy = std::max(-15.f, std::min(15.f, (at.y - g_prevPos.y) * k));
        vz = std::max(-30.f, std::min(30.f, (at.z - g_prevPos.z) * k));
    }
    g_prevPos = at;
    g_prevAt = g_now;
    if (!haveV || g_fly.on || inVehicle() || !PED::IS_PED_ON_FOOT(me) || PED::IS_PED_RAGDOLL(me) || PED::IS_PED_SWIMMING(me) ||
        PED::IS_PED_CLIMBING(me))
        return;
    float fz = 0.f;
    const float h = floorUnder(at, at.z + 0.5f, me, &fz) ? at.z - fz : 99.f;
    const float vdrag = g_zeroG ? 0.5f : 0.f;
    // A plain jump lifts you about half a metre: once you're off the floor it carries on at the lower gravity.
    if (PED::IS_PED_JUMPING(me) && h > kStand + 0.08f) flyStart(vx, vy, std::max(vz, 4.5f), g_gravShare, 0.f, vdrag);
    else if (h > kStand + 0.6f && vz < -0.5f) flyStart(vx, vy, vz, g_gravShare, 0.f, vdrag);  // off a ledge
}
void gravStop() {
    for (const Vehicle& v : g_light)
        if (exists(v)) ENTITY::SET_ENTITY_HAS_GRAVITY(v, TRUE);
    g_light.clear();
    if (g_fly.on) {  // mid-jump: normal gravity from here, still a safe landing
        g_fly.grav = 1.f;
        g_fly.vdrag = 0.f;
    }
}
// v0.14.0: Low Gravity and Zero Gravity are Lua now; chaos.gravity(share) turns this on (share under 1) or off (1),
// and the main loop ticks it while it's on. Clean Up Chaos turns it off too.
bool g_gravOn = false;
void gravHelper(float share) {
    if (share >= 1.f) {
        if (g_gravOn) gravStop();
        g_gravOn = false;
        return;
    }
    gravStart(std::max(0.f, share));
    g_gravOn = true;
}

// ---- Weather (Kerosene weather.cpp: SET_WEATHER_TYPE takes 7 cells: hash, now, persist, overTime, seconds, flags, p6)
constexpr uint64_t kSetWeather = 0x01F6A4A5A6E8B0E5ull;
uint32_t g_weatherBefore = 0;
void weatherSet(const char* name) {
    if (!nativeExists(kSetWeather)) return;
    if (!g_weatherBefore) g_weatherBefore = MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME();
    vh::invoke<void>(kSetWeather, joaat(name), 1, 1, 0, 0.0f, 2, 0);  // now, persistent, clouds too
}
void weatherRelease() {
    MISC::CLEAR_OVERRIDE_WEATHER();
    MISC::CLEAR_WEATHER_TYPE_PERSIST();
    // A forced weather that isn't in the cycle stays persistent after the clear: set the one from before the cycle's
    // way (now, not persistent), as Kerosene's releaseWeather does.
    if (g_weatherBefore && nativeExists(kSetWeather)) vh::invoke<void>(kSetWeather, g_weatherBefore, 1, 0, 0, 0.0f, 0, 0);
    g_weatherBefore = 0;
}

enum CombatId { CB_ALWAYS_FIGHT = 7, CB_ALWAYS_FLEE = 8, CB_OVERWHELMED = 15, CB_CHARGE = 16, CB_CHASE_ON_FOOT = 17,
                CB_FISTS_VS_ARMED = 23, CB_NO_FLEE = 43, CB_DRIVEBYS = 61, CB_FLEE_VEH_DAMAGED = 64, CB_FLEE_IN_VEHICLE = 65,
                CB_LEAVE_VEHICLES = 75, CB_USE_VEHICLE = 115 };
void fightHard(Ped p) {
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, TRUE);
    PED::SET_PED_KEEP_TASK(p, TRUE);
    PED::SET_PED_COMBAT_ABILITY(p, 2);  // professional
    for (int id : {CB_ALWAYS_FIGHT, CB_FISTS_VS_ARMED, CB_NO_FLEE, CB_CHARGE, CB_CHASE_ON_FOOT, CB_LEAVE_VEHICLES})
        PED::SET_PED_COMBAT_ATTRIBUTES(p, id, TRUE);
    for (int id : {CB_ALWAYS_FLEE, CB_OVERWHELMED, CB_FLEE_VEH_DAMAGED, CB_FLEE_IN_VEHICLE}) PED::SET_PED_COMBAT_ATTRIBUTES(p, id, FALSE);
}
void giveLoadout(Ped p, int index) {
    static const char* const kSets[] = {"LOADOUT_CHEAT_BASIC_WEAPONS", "LOADOUT_CHEAT_GUNSLINGER_WEAPONS",
                                        "LOADOUT_CHEAT_HEAVY_WEAPONS", "LOADOUT_CHEAT_STEALTH_WEAPONS"};
    if (!exists(p) || index < 0 || index > 3) return;
    WEAPON::_GIVE_WEAPON_COLLECTION_TO_PED(p, joaat(kSets[index]), joaat("loadout"));
    const Hash best = WEAPON::GET_BEST_PED_WEAPON(p, FALSE, FALSE);
    if (best) WEAPON::SET_CURRENT_PED_WEAPON(p, best, TRUE, 0, FALSE, FALSE, 0);
}

// Anti-Gravity Zone, Earthquake, Meteor Shower and Time Lapse moved to Lua in v0.14.0 (effects\Chaos VI\).

// ---- Ejector seat (Kerosene sandbox.cpp eject): out of the seat, sent up, no damage until you land
double g_ejectFrom = -1;
Vehicle g_ejectVeh;
void ejectStart() {
    if (inCutscene()) return;
    const Vehicle v = myVehicle();
    if (!exists(v)) return;
    const bool owned = ENTITY::IS_ENTITY_A_MISSION_ENTITY(v) && std::find(g_swapMade.begin(), g_swapMade.end(), v) == g_swapMade.end();
    if (owned && seatIn(self(), v) != -1) return;
    const Ped me = self();
    const Vector3 seat = coords(me);
    ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(me, v, TRUE);
    ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(v, me, TRUE);
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(me, FALSE, FALSE);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(me, seat, FALSE, FALSE, FALSE, -1.0f);
    ENTITY::SET_ENTITY_VELOCITY(me, vec(0.f, 0.f, 14.f));
    safeStart();
    g_ejectVeh = v;
    g_ejectFrom = g_now;
}
void ejectTick() {
    const Ped me = self();
    const double t = g_now - g_ejectFrom;
    if (t < 0.4) {
        ENTITY::SET_ENTITY_VELOCITY(me, vec(0.f, 0.f, 35.f * float(std::min(1.0, 0.4 + t / 0.1 * 0.6))));
    } else if (t > 1.0) {
        if (exists(g_ejectVeh)) {
            ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(me, g_ejectVeh, FALSE);
            ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(g_ejectVeh, me, FALSE);
        }
        g_ejectFrom = -1;
    }
}

// ---- Vehicle bomb: your vehicle blows up when the countdown runs out (unless you got out)

// ---- Car Rain / Ped Rain (Kerosene sandbox.cpp drop / fallTick)
// The game's 64-bit model key for a name (Kerosene util.cpp modelKey: MurmurHash3 x64-128 of the lower-case name,
// low half; checked against two keys from the game's own table at init).
uint64_t rotl64(uint64_t x, int r) { return (x << r) | (x >> (64 - r)); }
uint64_t fmix64(uint64_t k) {
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    k *= 0xc4ceb9fe1a85ec53ULL;
    k ^= k >> 33;
    return k;
}
uint64_t modelKey(const char* name) {
    std::string s(name);
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c + 32);
    const uint8_t* data = reinterpret_cast<const uint8_t*>(s.data());
    const size_t len = s.size(), nblocks = len / 16;
    uint64_t h1 = 0, h2 = 0;
    const uint64_t c1 = 0x87c37b91114253d5ULL, c2 = 0x4cf5ad432745937fULL;
    for (size_t i = 0; i < nblocks; ++i) {
        uint64_t k1, k2;
        memcpy(&k1, data + i * 16, 8);
        memcpy(&k2, data + i * 16 + 8, 8);
        k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1;
        h1 = rotl64(h1, 27); h1 += h2; h1 = h1 * 5 + 0x52dce729;
        k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2;
        h2 = rotl64(h2, 31); h2 += h1; h2 = h2 * 5 + 0x38495ab5;
    }
    const uint8_t* tail = data + nblocks * 16;
    uint64_t k1 = 0, k2 = 0;
    switch (len & 15) {
    case 15: k2 ^= uint64_t(tail[14]) << 48; [[fallthrough]];
    case 14: k2 ^= uint64_t(tail[13]) << 40; [[fallthrough]];
    case 13: k2 ^= uint64_t(tail[12]) << 32; [[fallthrough]];
    case 12: k2 ^= uint64_t(tail[11]) << 24; [[fallthrough]];
    case 11: k2 ^= uint64_t(tail[10]) << 16; [[fallthrough]];
    case 10: k2 ^= uint64_t(tail[9]) << 8; [[fallthrough]];
    case 9:  k2 ^= uint64_t(tail[8]);
             k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2; [[fallthrough]];
    case 8:  k1 ^= uint64_t(tail[7]) << 56; [[fallthrough]];
    case 7:  k1 ^= uint64_t(tail[6]) << 48; [[fallthrough]];
    case 6:  k1 ^= uint64_t(tail[5]) << 40; [[fallthrough]];
    case 5:  k1 ^= uint64_t(tail[4]) << 32; [[fallthrough]];
    case 4:  k1 ^= uint64_t(tail[3]) << 24; [[fallthrough]];
    case 3:  k1 ^= uint64_t(tail[2]) << 16; [[fallthrough]];
    case 2:  k1 ^= uint64_t(tail[1]) << 8; [[fallthrough]];
    case 1:  k1 ^= uint64_t(tail[0]);
             k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1; break;
    default: break;
    }
    h1 ^= len;
    h2 ^= len;
    h1 += h2;
    h2 += h1;
    h1 = fmix64(h1);
    h2 = fmix64(h2);
    return h1 + h2;
}

// Every vehicle model Kerosene lists (data/vehicles.txt: all 327 of build 1.0.2.1, boats, planes and trains too) and
// every preset of each model's kits (data/vehicle_parts.txt: plain, police, taxi, news, wrapped...), generated by
// tools/gen_vehicles.py into vehicles_all.inc.
#include "vehicles_all.inc"
constexpr int kCarCount = int(sizeof(kCars) / sizeof(kCars[0]));
bool carIsTrailerOrTrain(const CarModel& c) { return strcmp(kCarCats[c.cat], "Trailers & Trains") == 0; }
const CarModel* carByKey(uint64_t key) {
    for (const CarModel& c : kCars)
        if (c.key == key) return &c;
    return nullptr;
}
// How often a vehicle comes up: trains a tenth and planes a fifth as often as anything else.
bool carIsTrain(const CarModel& c) {
    static const char* const trains[] = {"freight", "freightcar", "freightgrain", "metrotrain2", "tankercar", "train",
                                         "traincar2"};
    for (const char* t : trains)
        if (strcmp(c.name, t) == 0) return true;
    return false;
}
float carWeight(const CarModel& c) {
    if (carIsTrain(c)) return 0.1f;
    if (strcmp(kCarCats[c.cat], "Planes") == 0) return 0.2f;
    return 1.f;
}
float keyWeight(uint64_t key) {
    const CarModel* c = carByKey(key);
    return c ? carWeight(*c) : 1.f;
}
// A random vehicle by weight. drivable: no trailers or trains.
const CarModel& pickCar(bool drivable) {
    float total = 0.f;
    for (const CarModel& c : kCars)
        if (!drivable || !carIsTrailerOrTrain(c)) total += carWeight(c);
    float r = frand(0.f, total);
    const CarModel* last = &kCars[0];
    for (const CarModel& c : kCars) {
        if (drivable && carIsTrailerOrTrain(c)) continue;
        last = &c;
        r -= carWeight(c);
        if (r <= 0.f) return c;
    }
    return *last;
}

// A random version of the car, as Kerosene's Spawner puts a version on (vehicles.cpp applySetup): one preset of any of
// its kits, after its first frames (its parts are set up then). Worker fiber (it waits). Returns the kit's name
// ("Police Lowline"), or null when nothing was applied.
constexpr uint64_t kApplyPreset = 0x6641A3E95C5A9BCFull;  // _APPLY_VEHICLE_PRESET_BY_HASH (vehicle, preset)
const char* randomVersion(const Entity& v, const CarModel& c, uint32_t* applied) {
    int total = 0;
    for (int k = 0; k < c.kits; ++k) total += kCarKits[c.kit + k].presets;
    if (!total || !nativeExists(kApplyPreset)) return nullptr;
    for (int i = 0; i < 3 && exists(v); ++i) WAIT(0);
    if (!exists(v)) return nullptr;
    int r = rnd() % total;
    for (int k = 0; k < c.kits; ++k) {
        const CarKit& kit = kCarKits[c.kit + k];
        if (r < kit.presets) {
            const uint32_t p = kCarPresets[kit.preset + r];
            vh::invoke<void>(kApplyPreset, v, uint64_t(p));
            if (applied) *applied = p;
            return kit.name;
        }
        r -= kit.presets;
    }
    return nullptr;
}

// Every person and every animal Kerosene lists (data/peds.txt: people in all its categories but the two leads' own
// models; animals of every class), generated by tools/gen_peds.py into peds_all.inc. Not every listed kit is a model
// the game will make, so each is checked (IS_MODEL_A_PED) before it's loaded.
#include "peds_all.inc"

// Natives called with the full 64-bit key (natives.h declares them with a 32-bit Hash), as Kerosene's game.cpp does.
constexpr uint64_t kRequestModel = 0x9DB903CF05D701C5ull, kHasModelLoaded = 0x622A2E49ED7C4747ull,
                   kModelNoLongerNeeded = 0xD742B065B5269106ull, kIsModelAPed = 0x292E82253C0F6216ull,
                   kIsModelAVehicle = 0xD21824F5CAB09D98ull;
bool bool8(uint64_t v) { return (v & 0xFF) != 0; }

struct Rain {
    bool peds = false, animals = false, on = false, busy = false, triedLoad = false;
    float rate = 2.f;  // drops a second, at most (a drop takes the game a few frames to make)
    double next = 0;
    std::vector<uint64_t> loaded;
    std::deque<Entity> made;
    int dropped = 0, failed = 0;  // this rain's drops, for the log line when it stops
    int hung = 0, setDown = 0;    // drops that stopped in mid-air, and those of them put on the floor in the end
};
Rain g_carRain, g_pedRain, g_animalRain;
// Drops of rains that are over, handed back to the game: Clean Up Chaos deletes the ones still around (v0.10.11).
std::deque<Entity> g_leftovers;
constexpr int kRainKeep = 24;  // the oldest drop is deleted past this many: the game's vehicle budget is small

float modelBase(uint64_t key);
constexpr uint64_t kShouldFreezeWaiting = 0x09FD360B8BF34B0Cull, kLoadCollisionFlag = 0x12B7F8D164611CE5ull;
struct Soft { Entity e; double until; };
std::vector<Soft> g_softLanding;
void softTick() {
    for (size_t i = 0; i < g_softLanding.size();) {
        if (!exists(g_softLanding[i].e) || g_now >= g_softLanding[i].until) {
            if (exists(g_softLanding[i].e)) ENTITY::SET_ENTITY_INVINCIBLE(g_softLanding[i].e, FALSE);
            g_softLanding[i] = g_softLanding.back();
            g_softLanding.pop_back();
            continue;
        }
        ++i;
    }
}
struct Falling {
    Entity e;
    uint64_t key;
    Rain* r;
    bool ped;
    float lastZ;   // lowest height yet
    double moved;  // when it last went down
    double until;
    int tries;     // times woken while hanging
    bool driven = false;  // carried down by the script, frame by frame (v0.10.8)
    float vz = 0.f, floorZ = 0.f;
    double lastT = 0;
    float vx = 0.f, vy = 0.f, rx = 0.f, ry = 0.f, rz = 0.f, vr = 0.f;
};
std::vector<Falling> g_falling;

void wakeDrop(const Entity& e) {
    if (nativeExists(kShouldFreezeWaiting)) vh::invoke<void>(kShouldFreezeWaiting, e, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(e, FALSE);
    ENTITY::SET_ENTITY_HAS_GRAVITY(e, TRUE);
    ENTITY::SET_ENTITY_DYNAMIC(e, TRUE);
    PHYSICS::ACTIVATE_PHYSICS(e);
}

void fallTick() {
    for (size_t i = 0; i < g_falling.size();) {
        Falling& f = g_falling[i];
        bool done = !exists(f.e) || g_now > f.until;
        if (!done && f.driven) {
            // Falling under gravity, moved by the script with tumble until floor contact, then handed to physics with momentum.
            const Vector3 at = coords(f.e);
            const float dt = float(std::min(0.1, std::max(0.0, g_now - f.lastT)));
            f.lastT = g_now;
            f.vz = std::min(40.f, f.vz + 12.0f * dt);
            const float rest = f.floorZ + modelBase(f.key) + 0.10f;
            const float x = at.x + f.vx * dt, y = at.y + f.vy * dt, z = at.z - f.vz * dt;
            if (!f.ped && f.vr != 0.f) {
                f.rx += f.vr * dt;
                f.ry += f.vr * 0.7f * dt;
                ENTITY::SET_ENTITY_ROTATION(f.e, vec(f.rx, f.ry, f.rz), 2, TRUE);
            }
            if (z > rest) {
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(f.e, vec(x, y, z), FALSE, FALSE, FALSE, -1.0f);
            } else {
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(f.e, vec(x, y, rest), FALSE, FALSE, FALSE, -1.0f);
                wakeDrop(f.e);
                ENTITY::SET_ENTITY_VELOCITY(f.e, vec(f.vx, f.vy, -std::max(10.f, f.vz * 0.75f)));
                if (!f.ped) ENTITY::APPLY_FORCE_TO_ENTITY(f.e, 1, vec(f.vx * 0.35f, f.vy * 0.35f, -3.f), vec(0.4f, 0.3f, 0.f), 0, FALSE, TRUE, TRUE, FALSE, TRUE);
                ++f.r->setDown;
                done = true;
            }
        } else if (!done) {
            const Vector3 at = coords(f.e);
            if (at.z < f.lastZ - 0.05f) {
                f.lastZ = at.z;
                f.moved = g_now;
            } else if (g_now - f.moved > 0.55) {  // not going down: landed, or hanging
                Vector3 hit{};
                const bool floor = probe(at, vec(at.x, at.y, at.z - 150.f), f.e, &hit);
                const float base = modelBase(f.key);
                if (!floor || at.z - hit.z < base + 1.0f) {
                    done = true;  // down (or nothing under it, as over water: left to the game)
                } else {
                    if (!f.ped || f.r->animals) ++f.r->hung;
                    f.driven = true;
                    f.vz = 6.f;
                    f.floorZ = hit.z;
                    f.lastT = g_now;
                    f.until = g_now + 8.0;
                    if (!f.ped) {
                        const Vector3 r0 = ENTITY::GET_ENTITY_ROTATION(f.e, 2);
                        f.rx = r0.x; f.ry = r0.y; f.rz = r0.z;
                        f.vr = frand(-2.5f, 2.5f);
                        f.vx = frand(-4.0f, 4.0f);
                        f.vy = frand(-4.0f, 4.0f);
                    }
                }
            }
        }
        if (done) {
            if (exists(f.e) && nativeExists(kLoadCollisionFlag)) vh::invoke<void>(kLoadCollisionFlag, f.e, FALSE);
            if (f.ped && exists(f.e)) g_softLanding.push_back({f.e, g_now + 4.0});  // hurtable again 4 s after landing
            g_falling[i] = g_falling.back();
            g_falling.pop_back();
            continue;
        }
        ++i;
    }
}

// Deleted at once (the oldest, past kRainKeep), or handed back to the game, which clears it away when it likes.
void dropEntity(Entity e, bool now) {
    if (!exists(e) || e == self() || e == myVehicle()) return;
    Entity ref = e;  // these natives take the address of a reference
    if (!now) {
        ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&ref));
        return;
    }
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(ref, TRUE, TRUE);
    if (ENTITY::IS_ENTITY_A_PED(ref)) PED::DELETE_PED(reinterpret_cast<Any>(&ref));
    else VEHICLE::DELETE_VEHICLE(reinterpret_cast<Any>(&ref));
    if (ENTITY::DOES_ENTITY_EXIST(e)) {
        ref = e;
        ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&ref));
    }
}

// On Kerosene's worker fiber (it waits): load a few models once, then make one drop over a random spot near you.
void KEROSENE_CALL rainJob(void* user) {
    Rain* r = static_cast<Rain*>(user);
    if (!r->triedLoad) {
        r->triedLoad = true;
        std::vector<uint64_t> want;
        // A fresh dozen each time it rains, from everything there is.
        constexpr size_t kPick = 12;
        if (r->peds) {
            std::vector<uint64_t> all;
            if (r->animals) all.assign(std::begin(kRainAnimals), std::end(kRainAnimals));
            else all.assign(std::begin(kRainPeople), std::end(kRainPeople));
            for (size_t i = all.size(); i > 1; --i) std::swap(all[i - 1], all[size_t(rnd()) % i]);
            for (uint64_t k : all) {
                if (want.size() >= kPick) break;
                if (bool8(vh::invoke<uint64_t>(kIsModelAPed, k))) want.push_back(k);
            }
        } else {  // weighted without replacement (u^(1/w), the largest kPick): trains and planes seldom make it in
            std::vector<std::pair<float, uint64_t>> scored;
            for (const CarModel& c : kCars)
                if (bool8(vh::invoke<uint64_t>(kIsModelAVehicle, c.key)))
                    scored.emplace_back(std::pow(frand(0.0001f, 1.f), 1.f / carWeight(c)), c.key);
            const size_t n = std::min(kPick, scored.size());
            std::partial_sort(scored.begin(), scored.begin() + long(n), scored.end(),
                              [](const std::pair<float, uint64_t>& x, const std::pair<float, uint64_t>& y) { return x.first > y.first; });
            for (size_t i = 0; i < n; ++i) want.push_back(scored[i].second);
        }
        for (uint64_t k : want) vh::invoke<void>(kRequestModel, k, FALSE);
        for (int waited = 0; waited < 6000; waited += 50) {
            bool all = true;
            for (uint64_t k : want) all = all && bool8(vh::invoke<uint64_t>(kHasModelLoaded, k));
            if (all) break;
            WAIT(50);
            for (uint64_t k : want) vh::invoke<void>(kRequestModel, k, FALSE);
        }
        for (uint64_t k : want)
            if (bool8(vh::invoke<uint64_t>(kHasModelLoaded, k))) r->loaded.push_back(k);
            else vh::invoke<void>(kModelNoLongerNeeded, k);
        char msg[96];
        snprintf(msg, sizeof msg, "chaos: %s rain: %d of %d models loaded", r->animals ? "animal" : r->peds ? "ped" : "car", int(r->loaded.size()),
                 int(want.size()));
        logLine(msg);
    }
    if (!r->on) {  // stopped while the models loaded
        for (uint64_t k : r->loaded) vh::invoke<void>(kModelNoLongerNeeded, k);
        r->loaded.clear();
        r->triedLoad = false;
    }
    if (r->loaded.empty() || !r->on) {
        r->busy = false;
        return;
    }
    const Vector3 c = coords(self());
    Vector3 look = vec(0.f, 0.f, 0.f);
    {
        // The camera sits behind you, so camera-to-you is the way it looks (no rotation units to guess); in first
        // person (camera on you) the way you face.
        const Vector3 cam = CAM::GET_FINAL_RENDERED_CAM_COORD();
        float dx = c.x - cam.x, dy = c.y - cam.y, len = std::sqrt(dx * dx + dy * dy);
        if (len < 0.5f) {
            const Vector3 fw = ENTITY::GET_ENTITY_FORWARD_VECTOR(inVehicle() ? myVehicle() : self());
            dx = fw.x;
            dy = fw.y;
            len = std::sqrt(dx * dx + dy * dy);
        }
        if (len > 0.001f) look = vec(dx / len, dy / len, 0.f);
    }
    const float a = (look.x || look.y ? std::atan2(look.y, look.x) + frand(-0.87f, 0.87f) : frand(0.f, 6.2831853f));
    const float d = (inCutscene() ? 12.f + 24.f : 8.f + 27.f) * std::sqrt(frand(0.f, 1.f));
    float ax = 0.f, ay = 0.f;
    if (inVehicle()) {
        const Vector3 fw = ENTITY::GET_ENTITY_FORWARD_VECTOR(myVehicle());
        const float ahead = std::min(60.f, ENTITY::GET_ENTITY_SPEED(myVehicle()) * 1.6f);
        ax = fw.x * ahead;
        ay = fw.y * ahead;
    }
    const Vector3 at = vec(c.x + std::cos(a) * d + ax, c.y + std::sin(a) * d + ay, c.z + (r->peds ? 25.f : 35.f));
    uint64_t key = r->loaded[size_t(rnd()) % r->loaded.size()];
    if (!r->peds) {  // by weight here too, so a train that made the dozen still comes down seldom
        float total = 0.f;
        for (uint64_t k : r->loaded) total += keyWeight(k);
        float pick = frand(0.f, total);
        for (uint64_t k : r->loaded) {
            key = k;
            pick -= keyWeight(k);
            if (pick <= 0.f) break;
        }
    }
    const float heading = frand(-180.f, 180.f);
    Entity e;
    bool ok;
    if (r->peds) {
        Ped p;
        ok = spawnPed(key, at, heading, &p) && p.valid();
        e = p;
    } else {
        Vehicle v;
        ok = spawnVehicle(key, at, heading, &v) && v.valid();
        e = v;
    }
    if (ok && exists(e)) ENTITY::SET_ENTITY_VISIBLE(e, TRUE);
    if (ok && exists(e) && !r->on) {
        dropEntity(e, false);  // stopped while it was being made
    } else if (ok && exists(e)) {
        ++r->dropped;
        if (r->peds) {
            PED::SET_PED_CAN_RAGDOLL(e, TRUE);
            ENTITY::SET_ENTITY_INVINCIBLE(e, TRUE);  // v0.10.29: alive at the bottom (softTick lets go 4 s after landing)
        }
        else if (const CarModel* c = carByKey(key)) randomVersion(e, *c, nullptr);
        if (!exists(e) || !r->on) {  // gone, or the rain stopped while its version went on
            if (exists(e)) ENTITY::SET_ENTITY_INVINCIBLE(e, FALSE);
            dropEntity(e, false);
            r->busy = false;
            return;
        }
        ENTITY::SET_ENTITY_VISIBLE(e, TRUE);  // again, after its version went on
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, at, FALSE, FALSE, FALSE, -1.0f);  // in case the game moved it
        if (nativeExists(kLoadCollisionFlag)) vh::invoke<void>(kLoadCollisionFlag, e, TRUE);
        if (inCutscene()) {
            const Ped me = self();
            const Vehicle mine = myVehicle();
            if (exists(me)) {
                ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(e, me, FALSE);
                ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(me, e, FALSE);
            }
            if (exists(mine)) {
                ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(e, mine, FALSE);
                ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(mine, e, FALSE);
            }
        }
        wakeDrop(e);
        if (!r->peds) {
            const float dvx = frand(-3.5f, 3.5f), dvy = frand(-3.5f, 3.5f);
            ENTITY::SET_ENTITY_VELOCITY(e, vec(dvx, dvy, -15.f));
            ENTITY::APPLY_FORCE_TO_ENTITY(e, 1, vec(dvx * 0.4f, dvy * 0.4f, -4.f), vec(0.4f, 0.3f, 0.f), 0, FALSE, TRUE, TRUE, FALSE, TRUE);
        } else {
            ENTITY::SET_ENTITY_VELOCITY(e, vec(0.f, 0.f, -12.f));
        }
        g_falling.push_back({e, key, r, r->peds, at.z, g_now, g_now + 15.0, 0});
        r->made.push_back(e);
        while (int(r->made.size()) > kRainKeep) {
            dropEntity(r->made.front(), true);
            r->made.pop_front();
        }
    } else {
        if (++r->failed <= 3) {
            char m[96];
            snprintf(m, sizeof m, "chaos: %s rain: model 0x%016llX wasn't made", r->animals ? "animal" : r->peds ? "ped" : "car",
                     (unsigned long long)key);
            logLine(m);
        }
        r->loaded.erase(std::remove(r->loaded.begin(), r->loaded.end(), key), r->loaded.end());  // this one won't make
        vh::invoke<void>(kModelNoLongerNeeded, key);
    }
    r->busy = false;
}

void rainStart(Rain& r) {
    r.on = true;
    r.next = 0;
    r.dropped = r.failed = r.hung = r.setDown = 0;
}
void rainTick(Rain& r) {
    if (r.busy || g_now < r.next) return;
    r.next = g_now + 1.0 / r.rate;
    r.busy = true;
    if (!postJob(rainJob, &r))
        r.busy = false;
}
// Stopped: no more drops. What fell stays where it lies and is handed back to the game to clear away in its own time.
void rainStop(Rain& r) {
    char m[160];
    snprintf(m, sizeof m, "chaos: %s rain over: %d dropped, %d failed, %d hung in the air (%d of them carried down by the script)",
             r.animals ? "animal" : r.peds ? "ped" : "car", r.dropped, r.failed, r.hung, r.setDown);
    logLine(m);
    r.on = false;
    for (const Entity& e : r.made) {
        dropEntity(e, false);
        g_leftovers.push_back(e);
    }
    while (g_leftovers.size() > 150) g_leftovers.pop_front();
    r.made.clear();
    for (uint64_t k : r.loaded) vh::invoke<void>(kModelNoLongerNeeded, k);
    r.loaded.clear();
    r.triedLoad = false;
}

// ---- Replace Vehicle: the car you're in becomes a random other one. The steps of Kerosene's Vehicle Spawner when it
// swaps the car you sit in (vehicles.cpp spawnNow, Despawn Previous): the model loads before anything is touched, the
// old car holds still, the new one is made, you're seated in it, the old one goes, and you keep your speed. Two things
// differ: the new car is made out of the way (60 m up) and then takes the old one's place, so it's a swap where you
// are; and a car the game owns (a mission entity: a mission's car, your own) isn't deleted but left parked beside you.
// Like the Spawner's No Key Needed and No Trackers, the new car is unlocked and its tracker parts are taken off, now
// and again 1 s and 4 s later (Kerosene nokey.cpp / trackers.cpp removeAll; its tracker-free preset swap isn't copied).
constexpr uint64_t kGetModelDimensions = 0x2FAB58182347222Aull;
constexpr uint64_t kSetLockState = 0xF8A2AA2669087595ull;  // SET_VEHICLE_DOORS_LOCKED: 1 unlocked
constexpr uint64_t kImmobilizerA = 0xE0EF4FFB6A7C23C7ull;  // (vehicle, FALSE): clears immobilizer bit 13
constexpr uint64_t kImmobilizerB = 0xEF7185CF3B34C7C6ull;  // (vehicle, FALSE): clears bit 12
constexpr uint64_t kRemovePart = 0xBAF45734DD937C4Eull;    // (vehicle, item): the game scripts take trackers off with it
constexpr uint32_t kTrackerItems[] = {0x8BC8BE8Du, 0x3A402C7Eu, 0xBCD8A25Fu, 0x6CFDDD3Eu, 0x2147F71Cu, 0x8C570222u};

bool g_swapBusy = false;
std::vector<Entity> g_swapMade;  // cars Replace Vehicle made (mission entities): these may be replaced again
struct SwapFix {
    Entity v;
    double born;
    int next;
};
std::vector<SwapFix> g_swapFix;  // unlock / tracker passes still to do (UI fiber)

// Its origin's height above its lowest point (Kerosene vehicles.cpp footprint; 1 m when the game won't say).
float modelBase(uint64_t key) {
    alignas(16) float mn[8] = {}, mx[8] = {};
    if (nativeExists(kGetModelDimensions))
        vh::invoke<void>(kGetModelDimensions, key, reinterpret_cast<Any>(mn), reinterpret_cast<Any>(mx));
    const float h = mx[2] - mn[2];
    return std::isfinite(h) && h > 0.3f && h < 25.f && mn[2] < 0.f && mn[2] > -6.f ? -mn[2] : 1.0f;
}

void swapFixNow(const Entity& v) {
    if (!exists(v)) return;
    if (nativeExists(kSetLockState) && nativeExists(kImmobilizerA) && nativeExists(kImmobilizerB)) {
        vh::invoke<void>(kSetLockState, v, 1);
        vh::invoke<void>(kImmobilizerA, v, FALSE);
        vh::invoke<void>(kImmobilizerB, v, FALSE);
    }
    if (nativeExists(kRemovePart))
        for (uint32_t item : kTrackerItems) vh::invoke<void>(kRemovePart, v, uint64_t(item));
}
void swapFixTick() {
    static const double kAgain[] = {1.0, 4.0};
    for (size_t i = 0; i < g_swapFix.size();) {
        SwapFix& f = g_swapFix[i];
        bool done = !exists(f.v);
        if (!done && g_now >= f.born + kAgain[f.next]) {
            swapFixNow(f.v);
            done = ++f.next >= 2;
        }
        if (done) g_swapFix.erase(g_swapFix.begin() + long(i));
        else ++i;
    }
}

bool deleteVehicleNow(Entity e) {
    for (int tries = 0; tries < 10; ++tries) {
        for (int seat = -1; seat < 8; ++seat) {  // the game won't delete a car someone sits in
            const Entity p = VEHICLE::GET_PED_IN_VEHICLE_SEAT(e, seat);
            if (exists(p) && p != self()) TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
        }
        Entity ref = e;
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(ref, TRUE, TRUE);
        VEHICLE::DELETE_VEHICLE(reinterpret_cast<Any>(&ref));
        if (ENTITY::DOES_ENTITY_EXIST(e)) {
            ref = e;
            ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&ref));
        }
        if (!ENTITY::DOES_ENTITY_EXIST(e)) return true;
        WAIT(100);
    }
    return false;
}

// Beside a car that stays: right, left, ahead or behind, the first spot a line from the car reaches with ground under it.
bool spotBeside(Vector3 at, float headingDeg, const Entity& old, Vector3* out) {
    const float h = headingDeg * 0.0174532925f;
    const float fx = -std::sin(h), fy = std::cos(h), rx = std::cos(h), ry = std::sin(h);
    const float offs[4][2] = {{4.5f, 0.f}, {-4.5f, 0.f}, {0.f, 7.5f}, {0.f, -7.5f}};
    for (const auto& o : offs) {
        const Vector3 c = vec(at.x + rx * o[0] + fx * o[1], at.y + ry * o[0] + fy * o[1], at.z);
        Vector3 hit{};
        if (probe(vec(at.x, at.y, at.z + 1.f), vec(c.x, c.y, c.z + 1.f), old, &hit)) continue;
        float z = 0.f;
        if (!floorUnder(c, c.z + 3.f, old, &z)) continue;
        *out = vec(c.x, c.y, z);
        return true;
    }
    return false;
}

// On foot, a vehicle can be given whatever you're doing (swimming, falling, ragdolling, mid-yeet): only not dead.
bool onFootSwapOk() { return !PED::IS_PED_DEAD_OR_DYING(self(), TRUE); }
bool footBusy() {
    const Ped me = self();
    return PED::IS_PED_RAGDOLL(me) || TASK::IS_PED_GETTING_UP(me) || PED::IS_PED_BEING_STUNNED(me, 0) || PED::IS_PED_IN_MELEE_COMBAT(me) ||
           PED::IS_PED_BEING_STEALTH_KILLED(me) || PED::IS_PED_BEING_JACKED(me) || PED::IS_PED_FALLING(me) || PED::IS_PED_CLIMBING(me) ||
           g_ko.on || g_selfAirborne;
}

// Your velocity on foot. The SDK has no GET_ENTITY_VELOCITY (Kerosene sandbox.cpp says so too): a yeet flight's own,
// else measured over one frame. Worker fiber (it waits a frame).
Vector3 footVelocity() {
    if (g_fly.on) return vec(g_fly.vx, g_fly.vy, g_fly.vz);
    const Vector3 a = coords(self());
    const double t = g_now;
    WAIT(0);
    const double dt = g_now - t;
    if (dt <= 0.0001) return vec(0.f, 0.f, 0.f);
    const Vector3 b = coords(self());
    const float k = float(1.0 / dt);
    return vec((b.x - a.x) * k, (b.y - a.y) * k, (b.z - a.z) * k);
}

enum SwapResult { SWAP_DONE, SWAP_RETRY };
std::string g_swapWhy;  // why the last try didn't work
int g_cleanGen = 0;     // Clean Up Chaos counts up: a swap still trying stops
SwapResult swapTry(const CarModel* forced) {
    const char* what = forced ? forced->title : "Random Vehicle";
    if (inCutscene()) {
        g_swapWhy = "cutscene in progress";
        return SWAP_RETRY;
    }
    // Any vehicle Kerosene lists but trailers and trains (nothing to sit in, or nothing to drive it on).
    uint64_t key = 0;
    const CarModel* car = nullptr;
    for (int tries = 0; tries < (forced ? 2 : 6) && !key; ++tries) {
        const CarModel& c = forced ? *forced : pickCar(true);  // by weight: planes seldom
        const uint64_t k = c.key;
        if (carIsTrailerOrTrain(c) || !bool8(vh::invoke<uint64_t>(kIsModelAVehicle, k))) continue;
        vh::invoke<void>(kRequestModel, k, FALSE);
        for (int waited = 0; waited < 5000 && !bool8(vh::invoke<uint64_t>(kHasModelLoaded, k)); waited += 50) {
            WAIT(50);
            vh::invoke<void>(kRequestModel, k, FALSE);
        }
        if (bool8(vh::invoke<uint64_t>(kHasModelLoaded, k))) {
            key = k;
            car = &c;
        } else {
            vh::invoke<void>(kModelNoLongerNeeded, k);
        }
    }
    char msg[200];
    if (!key) {
        g_swapWhy = "couldn't load the vehicle";
        return SWAP_RETRY;
    }
    const bool onFoot = !inVehicle();
    const Vehicle cur = onFoot ? Vehicle{} : myVehicle();
    if (onFoot ? !onFootSwapOk() : !exists(cur)) {  // died, or the car went, while it loaded
        vh::invoke<void>(kModelNoLongerNeeded, key);
        return SWAP_DONE;
    }
    if (inCutscene()) {
        vh::invoke<void>(kModelNoLongerNeeded, key);
        g_swapWhy = "cutscene in progress";
        return SWAP_RETRY;
    }
    if (!onFoot && ENTITY::IS_ENTITY_A_MISSION_ENTITY(cur) &&
        std::find(g_swapMade.begin(), g_swapMade.end(), cur) == g_swapMade.end() && seatIn(self(), cur) != -1) {
        vh::invoke<void>(kModelNoLongerNeeded, key);
        g_swapWhy = "riding as passenger in a mission vehicle";
        return SWAP_RETRY;
    }
    if (onFoot && footBusy()) {
        vh::invoke<void>(kModelNoLongerNeeded, key);
        g_swapWhy = "you're down or in a fight";
        return SWAP_RETRY;
    }
    const Entity from = onFoot ? Entity(self()) : Entity(cur);
    Vector3 at = coords(from);
    const float heading = ENTITY::GET_ENTITY_HEADING(from), speed = ENTITY::GET_ENTITY_SPEED(from);
    std::vector<Entity> riders;  // everyone else aboard, the driver too if it isn't you
    for (int seat = -1; seat < 8 && !onFoot; ++seat) {
        const Entity p = VEHICLE::GET_PED_IN_VEHICLE_SEAT(cur, seat);
        if (exists(p) && p != self()) riders.push_back(p);
    }

    // The old car holds still; the new one is made out of the way.
    if (!onFoot) ENTITY::FREEZE_ENTITY_POSITION(cur, TRUE);
    const Vector3 high = vec(at.x, at.y, at.z + 60.f);
    Vehicle v;
    bool ok = spawnVehicle(key, high, heading, &v) && v.valid();
    if (!ok) {
        WAIT(250);
        vh::invoke<void>(kRequestModel, key, FALSE);
        ok = spawnVehicle(key, high, heading, &v) && v.valid();
    }
    vh::invoke<void>(kModelNoLongerNeeded, key);
    if (ok && exists(v)) ENTITY::SET_ENTITY_VISIBLE(v, TRUE);  // made invisible by the game's async create
    if (!ok || !exists(v)) {
        if (exists(cur)) ENTITY::FREEZE_ENTITY_POSITION(cur, FALSE);
        g_swapWhy = "couldn't make the vehicle (ViceHook.log has the reason)";
        return SWAP_RETRY;
    }
    ENTITY::FREEZE_ENTITY_POSITION(v, TRUE);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(v, high, FALSE, FALSE, FALSE, -1.0f);
    uint32_t preset = 0;
    const char* kitName = randomVersion(v, *car, &preset);  // a random version of it (police, taxi, a livery...)
    const char* name = kitName && *kitName ? kitName : car->title;
    swapFixNow(v);  // after the version: unlocked, no tracker
    g_swapMade.erase(std::remove_if(g_swapMade.begin(), g_swapMade.end(), [](const Entity& e) { return !exists(e); }),
                     g_swapMade.end());
    if (g_swapMade.size() < 64) g_swapMade.push_back(v);

    // You into the new one (the driver's seat), then everyone else into its free seats; who doesn't fit gets out.
    // On foot, where you are and how you're moving right now: a yeet or a fall goes on, as a scooter.
    Vector3 footVel = vec(0.f, 0.f, 0.f);
    float footHeading = heading;
    bool footInWater = false;
    if (onFoot) {
        footInWater = ENTITY::IS_ENTITY_IN_WATER(self());
        footVel = footVelocity();
        at = coords(self());
        footHeading = ENTITY::GET_ENTITY_HEADING(self());
        if (PED::IS_PED_RAGDOLL(self())) TASK::CLEAR_PED_TASKS_IMMEDIATELY(self(), FALSE, FALSE);  // so you can be seated
    }
    PED::SET_PED_INTO_VEHICLE(self(), v, -1);
    for (int i = 0; i < 20 && myVehicle() != v; ++i) WAIT(0);
    if (myVehicle() != v) {
        deleteVehicleNow(v);
        if (exists(cur)) ENTITY::FREEZE_ENTITY_POSITION(cur, FALSE);
        g_swapWhy = "couldn't seat you in it";
        return SWAP_RETRY;
    }
    const int seats = VEHICLE::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(v);
    int seat = 0;
    for (const Entity& p : riders) {
        while (seat < seats && !VEHICLE::IS_VEHICLE_SEAT_FREE(v, seat)) ++seat;
        if (seat < seats) PED::SET_PED_INTO_VEHICLE(p, v, seat++);
        else TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
    }
    WAIT(0);

    // The old car goes, unless the game owns it: then it stays where it was and the new one goes beside it.
    const bool owned = !onFoot && ENTITY::IS_ENTITY_A_MISSION_ENTITY(cur) &&
                       std::find(g_swapMade.begin(), g_swapMade.end(), cur) == g_swapMade.end();
    bool gone = false;
    if (exists(cur) && !owned) gone = deleteVehicleNow(cur);
    if (gone) g_swapMade.erase(std::remove(g_swapMade.begin(), g_swapMade.end(), cur), g_swapMade.end());
    Vector3 place = at;
    bool beside = false;
    if (!gone && exists(cur)) {
        ENTITY::FREEZE_ENTITY_POSITION(cur, FALSE);
        beside = spotBeside(at, heading, cur, &place);
        if (!beside) place = vec(at.x, at.y, at.z + 4.f);  // no room beside it: you land on its roof
    }

    // The new car takes the spot: on its wheels at the ground (Kerosene spooner putOnGround), at your speed.
    float gz = 0.f;
    float z = place.z + 0.5f;
    // On foot it goes on the ground only when the ground is right under you; in the air or the water it's made where
    // you are and falls, floats or sinks from there.
    bool ground = gone || beside;
    if (onFoot) {
        place = at;
        ground = !footInWater && floorUnder(place, place.z + 0.5f, v, &gz) && place.z - gz < 2.5f;
        z = place.z;
    }
    if (ground && floorUnder(place, place.z + (onFoot ? 0.5f : 2.5f), v, &gz)) z = gz + modelBase(key) + 0.05f;
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(v, vec(place.x, place.y, z), FALSE, FALSE, FALSE, -1.0f);
    ENTITY::SET_ENTITY_HEADING(v, onFoot ? footHeading : heading);
    ENTITY::FREEZE_ENTITY_POSITION(v, FALSE);
    if (ground) VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(v, FALSE, 0, FALSE);
    VEHICLE::SET_VEHICLE_ENGINE_ON(v, TRUE, TRUE, FALSE);
    if (onFoot) {
        if (std::fabs(footVel.x) + std::fabs(footVel.y) + std::fabs(footVel.z) > 1.f) ENTITY::SET_ENTITY_VELOCITY(v, footVel);
    } else if (speed > 2.f) {
        VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, speed, FALSE);
    }
    g_swapFix.push_back({v, g_now, 0});

    if (onFoot)
        snprintf(msg, sizeof msg, "Chaos: here's your %s", name);
    else
        snprintf(msg, sizeof msg, "Chaos: your ride is now a %s%s", name,
                 gone ? "" : beside ? " (the old one stays: the game owns it)" : " (the old one stays, under you)");
    notify(msg);
    snprintf(msg, sizeof msg, "chaos: %s: %s (%s, preset 0x%08X), %d rider(s), old car %s, %.1f m/s", what, name,
             car->name, preset, int(riders.size()),
             onFoot ? "none (on foot)" : gone ? "deleted" : owned ? "kept (mission entity)" : "kept (delete failed)", speed);
    logLine(msg);
    return SWAP_DONE;
}
// Worker fiber. user: the model to swap to (Boomazoom), or null for a random one. A try that doesn't work is tried again
// every 2 s for 60 s (you get it once the cutscene lets you go); Clean Up Chaos stops it.
void KEROSENE_CALL swapJob(void* user) {
    const CarModel* forced = static_cast<const CarModel*>(user);
    const char* what = forced ? forced->title : "Random Vehicle";
    const double until = g_now + 60.0;
    const int gen = g_cleanGen;
    char msg[220];
    for (int tries = 1;; ++tries) {
        g_swapWhy.clear();
        if (swapTry(forced) == SWAP_DONE) {
            if (tries > 1) {
                snprintf(msg, sizeof msg, "chaos: %s: worked on try %d (after a cutscene?)", what, tries);
                logLine(msg);
            }
            break;
        }
        if (g_cleanGen != gen) {
            snprintf(msg, sizeof msg, "chaos: %s: stopped by Clean Up Chaos while trying again", what);
            logLine(msg);
            break;
        }
        if (g_now > until) {
            snprintf(msg, sizeof msg, "Chaos: %s %s", what, g_swapWhy.c_str());
            notify(msg);
            snprintf(msg, sizeof msg, "chaos: %s: gave up after %d tries in 60 s: %s", what, tries, g_swapWhy.c_str());
            logLine(msg);
            break;
        }
        if (tries == 1) {
            snprintf(msg, sizeof msg, "chaos: %s: %s (a cutscene?): trying again every 2 s for 60 s", what, g_swapWhy.c_str());
            logLine(msg);
        }
        for (const double t = g_now + 2.0; g_now < t && g_cleanGen == gen;) WAIT(100);
    }
    g_swapBusy = false;
}

void swapStart() {
    if (g_swapBusy) return;
    g_swapBusy = true;
    if (!postJob(swapJob, nullptr)) g_swapBusy = false;
}

// Boomazoom: the same swap, always to the Boomazoom mobility scooter (model mobilityscooter, in one of its versions).
const CarModel* boomazoom() {
    for (const CarModel& c : kCars)
        if (strcmp(c.name, "mobilityscooter") == 0) return &c;
    return nullptr;
}
bool boomOk() { return boomazoom() && !g_swapBusy && (inVehicle() || onFootSwapOk()); }
void boomStart() {
    if (g_swapBusy || !boomazoom()) return;
    g_swapBusy = true;
    if (!postJob(swapJob, const_cast<CarModel*>(boomazoom())))
        g_swapBusy = false;
}

// ---- Remove Current Vehicle (v0.10.19): the vehicle you're in is gone and you fly on at its speed, as a ragdoll (a
// yeet: knockOut + flyStart, no damage until you land). Its velocity is measured over one frame (the SDK has no
// GET_ENTITY_VELOCITY). A car the game owns (a mission's, your own) isn't deleted, as Random Vehicle doesn't: it rolls on
// beside you, and you don't collide with it.
bool g_removeBusy = false;
void KEROSENE_CALL removeJob(void*) {
    struct Done { ~Done() { g_removeBusy = false; } } done;
    if (inCutscene()) return;
    const Vehicle v = myVehicle();
    if (!exists(v)) return;
    const bool ownedPre = ENTITY::IS_ENTITY_A_MISSION_ENTITY(v) && std::find(g_swapMade.begin(), g_swapMade.end(), v) == g_swapMade.end();
    if (ownedPre && seatIn(self(), v) != -1) return;
    const Vector3 a = coords(v);
    const double t = g_now;
    WAIT(0);
    if (inCutscene() || !exists(v) || myVehicle() != v) return;
    const double dt = g_now - t;
    const Vector3 b = coords(v);
    const float k = dt > 0.0001 ? float(1.0 / dt) : 0.f;
    const Vector3 vel = vec((b.x - a.x) * k, (b.y - a.y) * k, (b.z - a.z) * k);
    const Ped me = self();
    const Vector3 seat = coords(me);
    const bool owned = ENTITY::IS_ENTITY_A_MISSION_ENTITY(v) && std::find(g_swapMade.begin(), g_swapMade.end(), v) == g_swapMade.end();
    ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(me, v, TRUE);
    ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(v, me, TRUE);
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(me, FALSE, FALSE);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(me, seat, FALSE, FALSE, FALSE, -1.0f);
    knockOut();
    flyStart(vel.x, vel.y, vel.z + 1.5f, 1.f, 0.f, 0.f);  // first: the delete can take a few tries
    const bool gone = deleteVehicleNow(v);
    if (gone) g_swapMade.erase(std::remove(g_swapMade.begin(), g_swapMade.end(), v), g_swapMade.end());
    if (!gone && exists(v)) {  // kept: it carries on beside you, so you don't hit it
        ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(me, v, TRUE);
        ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(v, me, TRUE);
    }
    char m[160];
    snprintf(m, sizeof m, "chaos: Remove Current Vehicle: %s; you fly on at %.1f m/s", gone ? (owned ? "deleted (it was the game's)" : "deleted") : "the game wouldn't delete it",
             std::sqrt(vel.x * vel.x + vel.y * vel.y + vel.z * vel.z));
    logLine(m);
}
bool removeOk() { return inVehicle() && !g_removeBusy && !g_swapBusy; }
void removeStart() {
    if (g_removeBusy) return;  // v0.14.7: it's still going: this one is the same one
    g_removeBusy = true;
    if (!postJob(removeJob, nullptr)) g_removeBusy = false;
}

// ---------------------------------------------------------------------------------------------------------------
// The effects
// ---------------------------------------------------------------------------------------------------------------
enum Group { G_NONE = 0, G_SPEED, G_GRAVITY, G_WEATHER, G_CLOCK, G_PEDS, G_FLOAT, G_PLAYER_VIS, G_PLAYER_GOD, G_EJECT, G_MORPH, G_CAMERA, G_SIZE,
             G_META_SPEED, G_META_LEN, G_META_MULTI, G_CROWD_SIZE, G_FILTER, G_HEAD };
enum Len { L_INSTANT = 0, L_SHORT, L_LONG, L_META };  // how long: the Timing settings say how many seconds each is

struct Effect {
    const char* name;
    const char* desc;
    const char* category;
    int len;             // L_INSTANT, L_SHORT, L_LONG or L_META
    int group;           // two effects of one group never run together
    bool (*usable)();    // null: always
    void (*start)();
    void (*tick)(double dt);  // every frame while running; may be null
    void (*stop)();           // when it runs out or is stopped; may be null
    float duration;           // 0: use Timing setting; > 0: fixed duration in seconds
    int metaCat;              // index in g_metaCatNames
};

int effectIndexByName(const char* name);
bool needVehicle() { return inVehicle(); }
bool needNearby() { return g_nearbyOk; }

#include "animals_play.inc"
#include "looks.inc"  // Who Am I? and the fursuit (v0.10.6, v0.10.11)
constexpr uint64_t kChangePlayerPed = 0x0AB768C90340657Cull;
constexpr const char* kFurryModel = "ie_polcc_m_00";
struct Morph {
    bool on = false;    // the effect wants you as the other ped
    bool busy = false;  // a change or the way back is queued or running (worker fiber)
    bool furry = false;
    Ped original, body;
    const char* label = "";
    double nextFollow = 0, deadSince = 0, retryAt = 0, showUntil = 0;
    int tries = 0;
};
Morph g_morph;

void hidePed(const Ped& p, bool h) {
    ENTITY::SET_ENTITY_VISIBLE(p, h ? FALSE : TRUE);
    ENTITY::SET_ENTITY_COLLISION(p, h ? FALSE : TRUE, h ? FALSE : TRUE, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(p, h ? TRUE : FALSE);
    ENTITY::SET_ENTITY_INVINCIBLE(p, h ? TRUE : FALSE);
}
bool takeControlOf(const Ped& p) {  // worker fiber (waits up to 1.5 s)
    vh::invoke<uint64_t>(kChangePlayerPed, PLAYER::GET_PLAYER_INDEX(), p, TRUE, FALSE, FALSE);
    for (int i = 0; i < 30; ++i) {
        if (self() == p) return true;
        WAIT(50);
    }
    return self() == p;
}
bool loadPedModel(uint64_t k) {  // worker fiber
    vh::invoke<void>(kRequestModel, k, FALSE);
    for (int waited = 0; waited < 8000; waited += 50) {
        if (bool8(vh::invoke<uint64_t>(kHasModelLoaded, k))) return true;
        WAIT(50);
        vh::invoke<void>(kRequestModel, k, FALSE);
    }
    return false;
}
int seatIn(const Ped& p, const Vehicle& v) {
    if (!exists(v)) return -2;
    for (int s = -1; s < 16; ++s)
        if (VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, s) == p) return s;
    return -2;
}
void morphLog(const char* fmt, const char* a = "", const char* b = "") {
    char m[192];
    snprintf(m, sizeof m, fmt, a, b);
    logLine(m);
}
void raiseWanted(int by) {
    const Ped p = self();
    const int target = std::min(5, PLAYER::GET_PLAYER_WANTED_LEVEL(p) + by);
    PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p);  // VI_RAISE only raises (Kerosene player.cpp setWanted)
    PLAYER::VI_RAISE_PLAYER_WANTED_LEVEL(p, target);
}

constexpr uint32_t kCostumeCat = 0x596DBAB8u;
int g_suitLook = -1;  // the ie_polcc_m_00 look with an animal costume (this session)
bool hasCostume(Ped p) {
    std::vector<looks::Piece> now;
    if (!looks::worn(p, &now)) return false;
    return std::any_of(now.begin(), now.end(), [](const looks::Piece& x) { return x.cat == kCostumeCat; });
}
// Worker fiber: the fursuit look on p, a ped of ie_polcc_m_00. True when a costume is on.
bool suitLook(Ped p) {
    if (hasCostume(p)) return true;
    const uint64_t key = modelKey(kFurryModel);
    const int n = looks::countOf(key);
    char m[200];
    if (n <= 0) {
        snprintf(m, sizeof m, "chaos: Suspect Is a Furry: %s's looks can't be read (%s)", kFurryModel, n < 0 ? looks::g_why : "none");
        logLine(m);
        return false;
    }
    std::vector<int> order;
    if (g_suitLook >= 0 && g_suitLook < n) order.push_back(g_suitLook);
    for (int i = 0; i < n; ++i)
        if (i != g_suitLook) order.push_back(i);
    for (int idx : order) {
        if (!exists(p)) return false;
        const char* why = "";
        if (!looks::wearFrom(p, key, idx, &why)) continue;
        for (int t = 0; t < 8 && !hasCostume(p); ++t) WAIT(100);
        if (hasCostume(p)) {
            if (g_suitLook != idx) {
                snprintf(m, sizeof m, "chaos: Suspect Is a Furry: %s's look %d of %d is the fursuit", kFurryModel, idx, n);
                logLine(m);
            }
            g_suitLook = idx;
            return true;
        }
    }
    snprintf(m, sizeof m, "chaos: Suspect Is a Furry: none of %s's %d looks has an animal costume", kFurryModel, n);
    logLine(m);
    return false;
}
struct SuitItem { uint32_t item, pack, alt; const char* name; };
const SuitItem kOutfit2[] = {
    {0xC69879C5u, 0x44E21C90u, 0xEF7EB545u, "Animal Costume 5 Head"},
};
constexpr bool kSuitStrip = false;  // the whole suit would take his other clothes off once it was on
std::vector<uint32_t> g_suitOn;  // the items that went on (own or other), for the check and the way back
Ped g_suitDonor, g_suitDonor2;
constexpr uint64_t kShoeDonor = 0x840523A8D5E06B7Full;  // ag_beu_m_00
constexpr bool kShoeKit = false;
bool isSuitItem(uint32_t item) {
    for (const SuitItem& x : kOutfit2)
        if (item == x.item || (x.alt && item == x.alt)) return true;
    return std::find(g_suitOn.begin(), g_suitOn.end(), item) != g_suitOn.end();
}
bool wearing(Ped p, uint32_t item) {
    std::vector<looks::Piece> now;
    if (!looks::worn(p, &now)) return false;
    return std::any_of(now.begin(), now.end(), [item](const looks::Piece& x) { return x.item == item; });
}
int keyGender(Ped p) {  // from the ped's own keys (byte 8 is gender << 4 | 1); a man's pieces: 1 when unknown
    std::vector<looks::Piece> now;
    int count[16] = {};
    if (looks::worn(p, &now))
        for (const looks::Piece& x : now)
            if (x.keyed && (x.hi & 0x0Fu) == 1) ++count[(x.hi & 0xFFu) >> 4];
    int best = 1;
    for (int g = 0; g < 16; ++g)
        if (count[g] > count[best]) best = g;
    return best;
}
// Worker fiber: the hidden ped of ie_polcc_m_00 that keeps its kit registered.
bool suitDonor() {
    if (exists(g_suitDonor)) return true;
    const uint64_t key = modelKey(kFurryModel);
    vh::invoke<void>(kRequestModel, key, FALSE);
    for (int i = 0; i < 100 && !bool8(vh::invoke<uint64_t>(kHasModelLoaded, key)); ++i) WAIT(50);
    const Vector3 c = coords(self());
    Ped d;
    const bool made = spawnPed(key, vec(c.x, c.y, c.z + 60.f), 0.f, &d) && d.valid() && exists(d);
    vh::invoke<void>(kModelNoLongerNeeded, key);
    if (!made) { logLine("chaos: Suspect Is a Furry: the hidden ie_polcc_m_00 ped (its kit) wasn't made"); return false; }
    g_suitDonor = d;
    // The shoes' other kit (ag_beu_m_00), hidden the same way; the suit goes on without it if it isn't made.
    if (kShoeKit && !exists(g_suitDonor2)) {
        vh::invoke<void>(kRequestModel, kShoeDonor, FALSE);
        for (int i = 0; i < 100 && !bool8(vh::invoke<uint64_t>(kHasModelLoaded, kShoeDonor)); ++i) WAIT(50);
        Ped d2;
        if (spawnPed(kShoeDonor, vec(c.x + 3.f, c.y, c.z + 60.f), 0.f, &d2) && d2.valid() && exists(d2)) {
            g_suitDonor2 = d2;
            ENTITY::SET_ENTITY_AS_MISSION_ENTITY(d2, TRUE, TRUE);
            ENTITY::SET_ENTITY_VISIBLE(d2, FALSE);
            ENTITY::FREEZE_ENTITY_POSITION(d2, TRUE);
            ENTITY::SET_ENTITY_COLLISION(d2, FALSE, FALSE, FALSE);
            ENTITY::SET_ENTITY_INVINCIBLE(d2, TRUE);
            PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(d2, TRUE);
        } else {
            logLine("chaos: Suspect Is a Furry: the hidden ag_beu_m_00 ped (the shoes' other kit) wasn't made");
        }
        vh::invoke<void>(kModelNoLongerNeeded, kShoeDonor);
    }
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(d, TRUE, TRUE);
    ENTITY::SET_ENTITY_VISIBLE(d, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(d, TRUE);
    ENTITY::SET_ENTITY_COLLISION(d, FALSE, FALSE, FALSE);
    ENTITY::SET_ENTITY_INVINCIBLE(d, TRUE);
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(d, TRUE);
    WAIT(500);  // the kit comes in with the ped
    return true;
}
void suitDonorGone() {
    if (exists(g_suitDonor)) dropEntity(g_suitDonor, true);
    if (exists(g_suitDonor2)) dropEntity(g_suitDonor2, true);
    g_suitDonor = Ped{};
    g_suitDonor2 = Ped{};
    g_suitOn.clear();
}
// Worker fiber: one Outfit 2 piece on p. "" when it's on, else why not; *how says which way.
std::string wearSuitItem(Ped p, const SuitItem& x, int g, const char** how) {
    const char* why = "";
    if (looks::wearItem(p, x.item, &why)) {
        WAIT(150);
        if (wearing(p, x.item)) { *how = "catalog key"; g_suitOn.push_back(x.item); return ""; }
    }
    const uint32_t hi = uint32_t((g << 4) | 1) | (0x04u << 8) | (0x0Fu << 16) | (0xFFu << 24);
    const uint32_t items[2] = {x.item, x.alt};
    std::vector<uint32_t> packs{x.pack};
    if (x.item == 0x7C92E429u) { packs.push_back(0xC90F7944u); packs.push_back(0x1E2F0834u); }
    for (uint32_t it : items) {
        if (!it) continue;
        for (int round = 0; round < (packs.size() > 1 ? int(packs.size()) : 3); ++round) {  // the kit can still be coming in (v0.12.1: one round when there are several kits)
            const uint32_t pack = packs[size_t(round) % packs.size()];
            if (looks::wearKey(p, uint64_t(it) | (uint64_t(pack) << 32), hi)) {
                WAIT(150);
                if (wearing(p, it)) {
                    *how = it == x.item ? "kit key" : "kit key (other item)";
                    g_suitOn.push_back(it);
                    return "";
                }
            }
            if (!exists(p)) return "the ped is gone";
            WAIT(400);
        }
    }
    return why[0] ? std::string("no kit key took (") + why + ")" : "no kit key took";
}
int stripNotSuit(Ped p) {
    std::vector<looks::Piece> worn;
    if (!looks::worn(p, &worn)) return -1;
    std::vector<uint32_t> cats;
    for (const looks::Piece& w : worn) {
        if (isSuitItem(w.item)) continue;
        const bool covering = std::find(std::begin(looks::kCovering), std::end(looks::kCovering), w.cat) != std::end(looks::kCovering);
        const bool acc = std::find(std::begin(looks::kAccessories), std::end(looks::kAccessories), w.cat) != std::end(looks::kAccessories);
        if ((covering || acc) && std::find(cats.begin(), cats.end(), w.cat) == cats.end()) cats.push_back(w.cat);
    }
    // a category a suit piece is in stays (taking it off would take the suit piece too)
    cats.erase(std::remove_if(cats.begin(), cats.end(),
                              [&worn](uint32_t c) {
                                  return std::any_of(worn.begin(), worn.end(), [c](const looks::Piece& w) { return w.cat == c && isSuitItem(w.item); });
                              }),
               cats.end());
    if (!cats.empty()) looks::takeOff(p, cats);
    return int(cats.size());
}
int dressSuit(Ped p, bool* costume) {
    *costume = false;
    const int g = keyGender(p);
    int on = 0;
    std::string notes;
    for (const SuitItem& x : kOutfit2) {
        const char* how = "";
        const std::string why = wearSuitItem(p, x, g, &how);
        char one[120];
        snprintf(one, sizeof one, "%s%s %s", notes.empty() ? "" : "; ", x.name, why.empty() ? how : ("NOT on: " + why).c_str());
        notes += one;
        if (why.empty()) {
            ++on;
            if (&x == &kOutfit2[0]) *costume = true;
        }
        if (!exists(p)) break;
    }
    const int stripped = kSuitStrip && *costume ? stripNotSuit(p) : 0;
    char m[600];
    snprintf(m, sizeof m, "chaos: Suspect Is a Furry: %d of %d Outfit 2 pieces on (gender %d), %d other clothing places taken off after: %s", on,
             int(sizeof kOutfit2 / sizeof *kOutfit2), g, stripped, notes.c_str());
    logLine(m);
    WAIT(200);
    return on;
}

int quickSuit(Ped p, bool* costume) {
    // v0.13.0: every piece's files asked for together and waited for together (4 s at most), and only then his clothes
    // off and the pieces on, back to back: one swap, no waiting between pieces.
    uint32_t items[sizeof kOutfit2 / sizeof *kOutfit2];
    for (size_t i = 0; i < sizeof kOutfit2 / sizeof *kOutfit2; ++i) items[i] = kOutfit2[i].item;
    const double t0 = g_now;
    const int ready = looks::prefetch(p, items, int(sizeof items / sizeof *items), 160);
    char pm[120];
    snprintf(pm, sizeof pm, "chaos: Suspect Is a Furry: %d of %d pieces' files in, in %.1f s", ready, int(sizeof items / sizeof *items), g_now - t0);
    logLine(pm);
    for (const SuitItem& x : kOutfit2) {  // over his clothes: nothing comes off before the suit is on
        const char* why = "";
        looks::wearItem(p, x.item, &why, 20);
    }
    WAIT(150);
    int on = 0;
    std::string notes;
    for (const SuitItem& x : kOutfit2)
        if (wearing(p, x.item)) {
            ++on;
            if (std::find(g_suitOn.begin(), g_suitOn.end(), x.item) == g_suitOn.end()) g_suitOn.push_back(x.item);
        } else {
            notes += notes.empty() ? x.name : std::string(", ") + x.name;
        }
    *costume = wearing(p, kOutfit2[0].item);
    const int stripped = kSuitStrip && *costume ? stripNotSuit(p) : 0;
    char m[300];
    snprintf(m, sizeof m, "chaos: Suspect Is a Furry: quick dress: %d of %d pieces on%s%s; %d other clothing places off after", on,
             int(sizeof kOutfit2 / sizeof *kOutfit2), notes.empty() ? "" : "; not on: ", notes.c_str(), stripped);
    logLine(m);
    return on;
}

void KEROSENE_CALL morphJob(void*) {
    Morph& m = g_morph;
    struct Done { ~Done() { g_morph.busy = false; } } done;
    const char* who = m.furry ? "Suspect Is a Furry" : "Animal Planet";
    const Ped cur = self();
    if (!m.on || !exists(cur) || PED::IS_PED_DEAD_OR_DYING(cur, TRUE)) { m.on = false; return; }
    uint64_t key = 0;
    const char* label = "";
    if (m.furry) {
        key = modelKey(kFurryModel);
        label = "a fursuit";
        if (!bool8(vh::invoke<uint64_t>(kIsModelAPed, key))) key = 0;
    } else {
        const bool water = PED::IS_PED_SWIMMING(cur) != FALSE;
        constexpr int n = int(sizeof(kPlayAnimals) / sizeof(kPlayAnimals[0]));
        for (int t = 0; t < 12 && !key; ++t) {
            const PlayAnimal& a = kPlayAnimals[rnd() % n];
            if (a.water != water) continue;
            const uint64_t k = modelKey(a.name);
            if (bool8(vh::invoke<uint64_t>(kIsModelAPed, k))) { key = k; label = a.label; }
        }
    }
    if (!key) {
        morphLog("chaos: %s: no model the game will make (%s)", who, m.furry ? kFurryModel : "12 animals tried");
        m.on = false;
        return;
    }
    if (!loadPedModel(key)) morphLog("chaos: %s: %s didn't report loaded; made anyway", who, label);
    const Vehicle veh = PED::GET_VEHICLE_PED_IS_USING(cur, FALSE);
    const int seat = seatIn(cur, veh);
    Vector3 pos = coords(cur);
    const float h = ENTITY::GET_ENTITY_HEADING(cur);
    const int hp = ENTITY::GET_ENTITY_HEALTH(cur);
    Ped np;
    const bool made = spawnPed(key, vec(pos.x, pos.y, pos.z + 0.5f), h, &np) && np.valid();
    vh::invoke<void>(kModelNoLongerNeeded, key);
    if (!made || !exists(np)) {
        morphLog("chaos: %s: %s wasn't made", who, label);
        m.on = false;
        return;
    }
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(np, TRUE, TRUE);
    if (m.furry) {
        ENTITY::SET_ENTITY_VISIBLE(np, FALSE);  // hidden while it changes
        bool costume = false;
        if (looks::piecesOk()) dressSuit(np, &costume);
        if (!costume && !suitLook(np)) morphLog("chaos: %s: no fursuit: %s keeps its own look", who, label);
        if (!exists(np)) {
            morphLog("chaos: %s: %s was gone after dressing", who, label);
            m.on = false;
            return;
        }
    }
    ENTITY::SET_ENTITY_VISIBLE(np, TRUE);
    if (!m.on || self() != cur) {  // stopped, or you became someone else, while it was being made
        dropEntity(np, true);
        m.on = false;
        return;
    }
    if (!takeControlOf(np)) {
        morphLog("chaos: %s: the game didn't move control into %s", who, label);
        dropEntity(np, true);
        m.on = false;
        return;
    }
    m.original = cur;
    g_hiddenSelf = cur;
    m.body = np;
    m.label = label;
    m.deadSince = 0;
    m.nextFollow = g_now + 1.0;
    m.showUntil = g_now + 2.0;
    hidePed(cur, true);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(cur, vec(pos.x, pos.y, pos.z - 25.f), TRUE, TRUE, FALSE, -1.0f);  // frees the seat
    const bool sit = m.furry && seat >= -1 && exists(veh);
    if (sit) {
        PED::SET_PED_INTO_VEHICLE(np, veh, seat);
    } else {
        if (seat >= -1 && exists(veh)) pos = vec(coords(veh).x, coords(veh).y, coords(veh).z + 2.5f);  // onto the roof
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(np, pos, FALSE, FALSE, FALSE, -1.0f);
        ENTITY::SET_ENTITY_HEADING(np, h);
    }
    ENTITY::SET_ENTITY_VISIBLE(np, TRUE);
    if (hp > 0) ENTITY::SET_ENTITY_HEALTH(np, std::max(hp, ENTITY::GET_ENTITY_MAX_HEALTH(np, FALSE)), Entity{}, FALSE, FALSE);
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(np, TRUE);  // as for any player: no fleeing or reacting by itself
    char msg[96];
    snprintf(msg, sizeof msg, m.furry ? "Suspect is a furry!" : "You're a %s!", label);
    notify(msg);
    if (m.furry) morphLog("chaos: %s: you're %s", who, kFurryModel);
    else morphLog("chaos: %s: you're a %s", who, label);
}

void KEROSENE_CALL morphBackJob(void*) {
    Morph& m = g_morph;
    struct Done { ~Done() { g_morph.busy = false; } } done;
    const Ped orig = m.original, body = m.body;
    const Ped cur = self();
    auto finished = [&m] { m.original = Ped{}; m.body = Ped{}; m.tries = 0; g_hiddenSelf = Ped{}; };
    if (!exists(orig) || ENTITY::IS_ENTITY_DEAD(orig)) {
        logLine("chaos: back from your model change: your story character is gone (Kerosene's Restore Original Character brings it back)");
        notify("Chaos VI couldn't find your character: use Kerosene's Restore Original Character");
        finished();
        return;
    }
    if (cur == orig) {  // back already, some other way (a cutscene, the game's own switch)
        hidePed(orig, false);
        if (exists(body) && body != cur) dropEntity(body, true);
        finished();
        return;
    }
    const Vehicle veh = PED::GET_VEHICLE_PED_IS_USING(cur, FALSE);
    const int seat = seatIn(cur, veh);
    const Vector3 pos = coords(cur);
    const float h = ENTITY::GET_ENTITY_HEADING(cur);
    hidePed(orig, false);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(orig, pos, FALSE, FALSE, FALSE, -1.0f);
    ENTITY::SET_ENTITY_HEADING(orig, h);
    if (!takeControlOf(orig)) {  // a phone, a scene: tried again in 3 s (morphTick), 10 times
        hidePed(orig, true);
        m.retryAt = g_now + 3.0;
        char msg[96];
        snprintf(msg, sizeof msg, "chaos: back from %s: the game didn't hand control back (try %d)", m.label, m.tries + 1);
        logLine(msg);
        if (++m.tries >= 10) {
            notify("Chaos VI couldn't switch you back: use Kerosene's Restore Original Character");
            finished();
        }
        return;
    }
    if (exists(body) && body != self()) dropEntity(body, true);
    if (seat >= -1 && exists(veh)) PED::SET_PED_INTO_VEHICLE(orig, veh, seat);
    ENTITY::SET_ENTITY_VISIBLE(orig, TRUE);
    m.showUntil = g_now + 2.0;
    morphLog("chaos: back from %s", m.label);
    finished();
}

// Every frame (UI fiber): the hidden story character kept under you, the new ped kept visible for its first 2 s (the
// game may hide it once), the way back after a death or once the effect ends.
void morphTick() {
    Morph& m = g_morph;
    const Ped me = self();
    if (g_now < m.showUntil && exists(me) && !ENTITY::IS_ENTITY_VISIBLE(me)) ENTITY::SET_ENTITY_VISIBLE(me, TRUE);
    if (!m.original.valid() || m.busy) return;
    if (exists(m.original) && me != m.original && g_now >= m.nextFollow) {
        m.nextFollow = g_now + 1.0;
        const Vector3 c = coords(me);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(m.original, vec(c.x, c.y, c.z - 25.f), TRUE, TRUE, FALSE, -1.0f);
        if (ENTITY::IS_ENTITY_VISIBLE(m.original)) hidePed(m.original, true);
    }
    if (m.on && me == m.body && ENTITY::IS_ENTITY_DEAD(me)) {
        if (m.deadSince == 0) m.deadSince = g_now;
        if (g_now - m.deadSince > 1.5) m.on = false;
    }
    if (!m.on && g_now >= m.retryAt) {
        m.busy = true;
        if (!postJob(morphBackJob, nullptr)) m.busy = false;
    }
}
bool peeBodyBusy();
bool zooBusy();
bool morphOk() {
    return !g_morph.on && !g_morph.busy && !g_morph.original.valid() && !peeBodyBusy() && !zooBusy() && exists(self()) && !PED::IS_PED_DEAD_OR_DYING(self(), TRUE);
}
void morphStart(bool furry) {
    if (g_morph.busy) return;  // v0.14.7: it's still going: this one is the same one
    g_morph.on = true;
    g_morph.furry = furry;
    g_morph.busy = true;
    if (!postJob(morphJob, nullptr)) g_morph.on = g_morph.busy = false;
}
void morphStop() { g_morph.on = false; }

#include "whoami_models.inc"
constexpr uint64_t kGetEntityModel = 0x6DEF2C9A2589560Cull;
bool g_whoBusy = false;
struct WhoLook {
    bool on = false;
    Ped ped;
    int lead = -1, index = 0;
    uint64_t model = 0;
    char name[64] = "";
    std::vector<uint64_t> expect;  // the look's head / body / hair pieces (definitions)
    std::vector<looks::Piece> before;  // v0.13.5: what you wore before it, put back when it ends
    uint32_t outfit = 0;  // v0.14.8: ViceHook's saved copy of you before it (0: none)
    bool back = false, wanted = false;  // wanted: the effect still runs (it can end while the look is still going on)
    double nextCheck = 0, winStart = 0;
    int winCount = 0;
} g_who;
// v0.14.8: ViceHook 0.14's outfit copy (directly linked in PengVIn native port).
using VhOutfitSave = decltype(&::outfitSave);
using VhOutfitApply = decltype(&::outfitApply);
using VhOutfitRelease = decltype(&::outfitRelease);
template <class F> F vhFn(const char* name) {
    if (strcmp(name, "outfitSave") == 0) return reinterpret_cast<F>(&::outfitSave);
    if (strcmp(name, "outfitApply") == 0) return reinterpret_cast<F>(&::outfitApply);
    if (strcmp(name, "outfitRelease") == 0) return reinterpret_cast<F>(&::outfitRelease);
    if (strcmp(name, "giveWeapon") == 0) return reinterpret_cast<F>(&::giveWeapon);
    if (strcmp(name, "worldGetAll") == 0) return reinterpret_cast<F>(&::worldGetAll);
    return nullptr;
}
bool g_unloadHooked = true;
void onUnload() {
    chaos_water_mode(0, nullptr);
    chaos_textureless_mode(false);
    chaos_fps_limit(0);
    cvi_audio_shutdown();
    logLine("chaos: unloading: sound device closed");
}
bool soundSafe() {
    return true;
}
// 1 Jason, 0 Lucia, -1 neither (another model you became).
int leadOf(Ped p) {
    const uint64_t m = exists(p) ? vh::invoke<uint64_t>(kGetEntityModel, p) : 0;
    static const uint64_t jason = modelKey("player_story000_01"), lucia = modelKey("player_story000_00");
    return m == jason ? 1 : m == lucia ? 0 : -1;
}
void whoJob(void*) {
    const Ped me = self();
    const int lead = leadOf(me);
    const char* const* list = lead == 1 ? kWhoAmIMen : kWhoAmIWomen;
    const int count = lead == 1 ? int(sizeof kWhoAmIMen / sizeof *kWhoAmIMen) : int(sizeof kWhoAmIWomen / sizeof *kWhoAmIWomen);
    char msg[200];
    const char* why = "you aren't Jason or Lucia right now";
    // already in a look (Who Am I? again): what you wore before the first one is still what goes back
    const bool again = g_who.on && g_who.ped == me && (g_who.outfit || !g_who.before.empty());
    std::vector<looks::Piece> own;
    uint32_t outfit = 0;
    if (lead >= 0 && !again) {
        looks::worn(me, &own);
        static const VhOutfitSave save = vhFn<VhOutfitSave>("outfitSave");
        if (save) outfit = save(me);
    }
    for (int tries = 0; lead >= 0 && tries < 12; ++tries) {
        const char* name = list[rnd() % count];
        const uint64_t key = modelKey(name);
        const int n = looks::countOf(key);
        if (n < 0) { why = looks::g_why; break; }  // the routines aren't there: no point trying another model
        if (n == 0) continue;
        const int index = rnd() % n;
        if (looks::wearFrom(me, key, index, &why)) {
            g_who.on = false;
            if (!again) {
                static const VhOutfitRelease release = vhFn<VhOutfitRelease>("outfitRelease");
                if (g_who.outfit && release) release(g_who.outfit);
                g_who.before = own;
                g_who.outfit = outfit;
                outfit = 0;
            }
            g_who.ped = me;
            g_who.lead = lead;
            g_who.model = key;
            g_who.index = index;
            snprintf(g_who.name, sizeof g_who.name, "%s", name);
            g_who.on = g_who.wanted;
            g_who.back = !g_who.wanted;  // it ended while the look went on: straight back
            snprintf(msg, sizeof msg, "chaos: Who Am I?: %s in %s's look %d of %d (try %d); you before it %s", lead ? "Jason" : "Lucia",
                     name, index, n, tries + 1, g_who.outfit ? "saved by ViceHook" : "kept piece by piece");
            logLine(msg);
            notify("Who am I?");
            g_whoBusy = false;
            return;
        }
        snprintf(msg, sizeof msg, "chaos: Who Am I?: %s's look %d didn't go on: %s", name, index, why);
        logLine(msg);
        if (looks::g_faulted || PED::IS_PED_DEAD_OR_DYING(self(), TRUE) || self() != me) break;
    }
    if (outfit) {
        static const VhOutfitRelease release = vhFn<VhOutfitRelease>("outfitRelease");
        if (release) release(outfit);
    }
    snprintf(msg, sizeof msg, "chaos: Who Am I?: no look put on (%s)", why);
    logLine(msg);
    g_whoBusy = false;
}
bool zooBusy();
bool suitBusy();
// Worker fiber: your own look back when Who Am I? ends (v0.13.5): every piece you wore before that isn't on now, by
// its key; clothes of the look in places you had none taken off; and, if your own head or body still didn't come
// back, your character's own model look first, then your pieces again.
void KEROSENE_CALL whoBackJob(void*) {
    struct Done { ~Done() { g_whoBusy = false; } } done;
    g_who.back = false;
    const Ped p = g_who.ped;
    const std::vector<looks::Piece> before = std::move(g_who.before);
    g_who.before.clear();
    const uint32_t outfit = g_who.outfit;
    g_who.outfit = 0;
    static const VhOutfitApply apply = vhFn<VhOutfitApply>("outfitApply");
    static const VhOutfitRelease release = vhFn<VhOutfitRelease>("outfitRelease");
    struct Release { uint32_t o; ~Release() { if (o && release) release(o); } } rel{outfit};
    if ((before.empty() && !outfit) || !exists(p) || self() != p) {
        logLine("chaos: Who Am I?: over (your character isn't the one you control now: nothing put back)");
        return;
    }
    if (outfit && apply && apply(p, outfit)) {  // v0.14.8: the game's own copy of you, all of it at once
        logLine("chaos: Who Am I?: over: you put back as you were (ViceHook's saved outfit)");
        return;
    }
    if (outfit) logLine("chaos: Who Am I?: ViceHook couldn't put your saved outfit back (ViceHook.log says why): piece by piece instead");
    if (before.empty()) return;
    std::string fails;
    auto putBack = [&p, &before, &fails] {
        std::vector<looks::Piece> now;
        looks::worn(p, &now);
        int n = 0;
        for (const looks::Piece& x : before) {
            if (std::any_of(now.begin(), now.end(), [&x](const looks::Piece& y) { return y.item == x.item; })) continue;
            const char* why = "";
            bool ok = x.keyed ? looks::wearKey(p, x.lo, x.hi) : looks::wearItem(p, x.item, &why);
            if (!ok && x.keyed && x.item) ok = looks::wearItem(p, x.item, &why);  // its key didn't take: by item
            if (ok) ++n;
            else if (fails.size() < 600 && looks::bodyOrHair(x.cat)) {
                char f[80];
                snprintf(f, sizeof f, " %08X (category %08X): %s;", x.item, x.cat, why[0] ? why : x.keyed ? "its key didn't take" : "?");
                fails += f;
            }
            if (!exists(p)) break;
        }
        return n;
    };
    auto missingBody = [&p, &before](std::vector<uint32_t>* cats) {
        std::vector<looks::Piece> now;
        int n = 0;
        if (cats) cats->clear();
        if (!looks::worn(p, &now)) return -1;
        for (const looks::Piece& x : before)
            if (looks::bodyOrHair(x.cat) && std::none_of(now.begin(), now.end(), [&x](const looks::Piece& y) { return y.item == x.item; })) {
                ++n;
                if (cats && std::find(cats->begin(), cats->end(), x.cat) == cats->end()) cats->push_back(x.cat);
            }
        // and the look's own body/hair pieces in places he had nothing (a beard he never had)
        for (const looks::Piece& x : now)
            if (looks::bodyOrHair(x.cat) && std::none_of(before.begin(), before.end(), [&x](const looks::Piece& y) { return y.cat == x.cat; }) &&
                cats && std::find(cats->begin(), cats->end(), x.cat) == cats->end())
                cats->push_back(x.cat);
        return n;
    };
    // 1. the look's head/body/hair off where it differs from what he had
    std::vector<uint32_t> bodyCats;
    missingBody(&bodyCats);
    {
        std::vector<looks::Piece> now;
        if (looks::worn(p, &now))
            for (const looks::Piece& x : now)
                if (looks::bodyOrHair(x.cat) && std::none_of(before.begin(), before.end(), [&x](const looks::Piece& y) { return y.item == x.item; }) &&
                    std::find(bodyCats.begin(), bodyCats.end(), x.cat) == bodyCats.end())
                    bodyCats.push_back(x.cat);
    }
    if (!bodyCats.empty()) {
        looks::takeOff(p, bodyCats);
        WAIT(150);
    }
    // 2. his own pieces back
    int back = putBack();
    std::vector<looks::Piece> now;
    std::vector<uint32_t> extra;
    if (looks::worn(p, &now))
        for (const looks::Piece& x : now)
            if (looks::clothing(x.cat) && std::none_of(before.begin(), before.end(), [&x](const looks::Piece& y) { return y.cat == x.cat; }) &&
                std::find(extra.begin(), extra.end(), x.cat) == extra.end())
                extra.push_back(x.cat);
    if (!extra.empty()) looks::takeOff(p, extra);
    WAIT(250);
    back += putBack();  // the game can take a moment: once more for anything that didn't land
    int missing = missingBody(nullptr);
    // 3. still missing: his model's default look, then his own pieces over it
    bool rebuilt = false;
    const char* rebuildWhy = "";
    if (missing > 0) {
        rebuilt = looks::wearFrom(p, vh::invoke<uint64_t>(kGetEntityModel, p), 0, &rebuildWhy);
        if (rebuilt) {
            WAIT(250);
            std::vector<uint32_t> cats;
            missingBody(&cats);
            if (!cats.empty()) looks::takeOff(p, cats);
            back += putBack();
            missing = missingBody(nullptr);
        }
    }
    char m[900];
    snprintf(m, sizeof m, "chaos: Who Am I?: over: %d of your pieces back on, %d of the look's head/body/hair places and %d clothing places off%s%s%s%s%s",
             back, int(bodyCats.size()), int(extra.size()),
             missing > 0 ? "; still missing " : "", missing > 0 ? std::to_string(missing).c_str() : "",
             missing > 0 ? (rebuilt ? " after the default look" : (std::string(" (default look: ") + (rebuildWhy[0] ? rebuildWhy : "?") + ")").c_str()) : "",
             fails.empty() ? "" : "; failed:", fails.c_str());
    logLine(m);
}
void whoStop() {
    g_who.wanted = false;
    g_who.on = false;
    g_who.back = !g_who.before.empty() || g_who.outfit;
}
void whoTick() {
    if (g_who.back && !g_whoBusy) {
        g_whoBusy = true;
        if (!postJob(whoBackJob, nullptr)) g_whoBusy = false;
        return;
    }
}
#include "outfit_items.inc"
bool g_outfitBusy = false;
bool g_outfitAgain = false;  // v0.12.9: asked for again while one is being put on: that one starts over with new picks
// A piece for a place: from the catalog (pack 0) or, since v0.12.8, Kerosene's story and kit table pieces (with their pack).
struct OutfitPick { uint32_t item = 0, pack = 0; };
OutfitPick pickOutfit(int slot, int gender, uint32_t avoid) {
    OutfitPick pick;
    int seen = 0;
    for (const OutfitItem& o : kOutfitItems)
        if (o.slot == slot && (o.gender == 0 || o.gender == gender) && o.item != avoid && rnd() % ++seen == 0) pick = {o.item, 0};
    for (const OutfitExtra& o : kOutfitExtras)
        if (o.slot == slot && o.gender == gender && o.item != avoid && rnd() % ++seen == 0) pick = {o.item, o.pack};
    return pick;
}
// A piece outside the catalog: its key made the way the game's builder makes one (Kerosene wardrobe.cpp extraKey: item,
// pack, (body gender << 4) | 1, 0x04, every LOD, 0xFF; body gender 1 for a man's body, 0 for a woman's).
bool wearExtra(Ped p, uint32_t item, uint32_t pack, int gender) {
    const uint64_t lo = uint64_t(item) | (uint64_t(pack) << 32);
    const uint32_t hi = uint32_t(((gender == 1 ? 1 : 0) << 4) | 1) | (0x04u << 8) | (0x0Fu << 16) | (0xFFu << 24);
    return looks::wearKey(p, lo, hi, 30);
}
int coveringCount(const std::vector<looks::Piece>& w) {
    int n = 0;
    for (const looks::Piece& x : w)
        if (std::find(std::begin(looks::kCovering), std::end(looks::kCovering), x.cat) != std::end(looks::kCovering)) ++n;
    return n;
}
void KEROSENE_CALL outfitJob(void*) {
    struct Done { ~Done() { g_outfitBusy = false; } } done;
    const Ped me = self();
    const int lead = leadOf(me);
    if (lead < 0 || !exists(me)) return;
    const int gender = lead == 1 ? 1 : 2;
    std::vector<looks::Piece> before;
    looks::worn(me, &before);
    struct Want { int slot, tries; const char* name; };
    std::vector<Want> want;
again:
    g_outfitAgain = false;
    want.clear();
    if (rnd() % 100 < 30) want.push_back({8, 4, "story piece"});  // one of Jason's or Lucia's story outfit pieces
    if (rnd() % 4 == 0) want.push_back({6, 6, "one-piece"});
    else want.push_back({0, 6, "top"}), want.push_back({2, 6, "legs"});
    want.push_back({3, 6, "shoes"});
    if (rnd() % 100 < 40) want.push_back({1, 4, "jacket"});
    if (rnd() % 100 < 40) want.push_back({4, 4, "hat"});
    if (rnd() % 100 < 35) want.push_back({5, 4, "glasses"});
    for (int k = rnd() % 3; k > 0; --k) want.push_back({7, 4, "extra"});  // masks, jewellery, gloves, bags, armour...
    int on = 0;
    uint32_t legs = 0;  // the legs or one-piece that went on
    std::string missed;
    for (const Want& w : want) {
        if (g_outfitAgain) break;
        bool ok = false;
        uint32_t last = 0;
        for (int t = 0; t < w.tries && !ok; ++t) {
            const OutfitPick pk = pickOutfit(w.slot, gender, last);
            if (!pk.item) break;
            last = pk.item;
            const char* why = "";
            ok = pk.pack ? wearExtra(me, pk.item, pk.pack, gender) : looks::wearItem(me, pk.item, &why, 30);
            if (ok && (w.slot == 2 || w.slot == 6)) legs = pk.item;
            if (g_outfitAgain || !exists(me)) break;
        }
        if (g_outfitAgain) break;
        if (ok) ++on;
        else missed += missed.empty() ? w.name : std::string(", ") + w.name;
    }
    if (g_outfitAgain && exists(me)) {
        on = 0;
        missed.clear();
        logLine("chaos: Random Outfit: asked for again: new picks");
        goto again;
    }
    WAIT(150);
    // the legs: still on? If not (none went on, or a later piece took their place), legs again, then a one-piece
    bool legsOk = legs && wearing(me, legs);
    if (!legsOk && exists(me)) {
        for (int t = 0; t < 10 && !legsOk; ++t) {
            const OutfitPick pk = pickOutfit(t < 7 ? 2 : 6, gender, 0);
            if (!pk.item) continue;
            const char* why = "";
            if (pk.pack ? wearExtra(me, pk.item, pk.pack, gender) : looks::wearItem(me, pk.item, &why, 40)) {
                WAIT(100);
                legsOk = wearing(me, pk.item);
            }
        }
        logLine(legsOk ? "chaos: Random Outfit: the legs weren't on at the end: new ones on" : "chaos: Random Outfit: no legs would go on");
    }
    std::vector<looks::Piece> after;
    const bool read = looks::worn(me, &after);
    const int was = coveringCount(before), is = read ? coveringCount(after) : 0;
    char m[300];
    if (read && was > 0 && (is == 0 || is + 1 < was || !legsOk)) {
        int back = 0;
        for (const looks::Piece& x : before) {
            if (!x.keyed) continue;
            if (std::any_of(after.begin(), after.end(), [&](const looks::Piece& y) { return y.item == x.item; })) continue;
            if (looks::wearKey(me, x.lo, x.hi)) ++back;
        }
        snprintf(m, sizeof m, "chaos: Random Outfit: only %d clothes covered you after (%d before): %d of your own put back", is, was, back);
    } else {
        snprintf(m, sizeof m, "chaos: Random Outfit: %d of %d pieces on%s%s (clothes covering you: %d, before %d)", on, int(want.size()),
                 missed.empty() ? "" : "; didn't go on: ", missed.c_str(), is, was);
    }
    logLine(m);
}
bool outfitOk() {
    return looks::piecesOk() && !suitBusy() && !zooBusy() && !g_who.on && !g_whoBusy && !g_morph.on && !g_morph.busy &&
           !g_morph.original.valid() && leadOf(self()) >= 0 && !PED::IS_PED_DEAD_OR_DYING(self(), TRUE);
}
void outfitStart() {
    if (g_outfitBusy) {  // one is being put on: it starts over
        g_outfitAgain = true;
        return;
    }
    g_outfitBusy = true;
    if (!postJob(outfitJob, nullptr)) g_outfitBusy = false;
}

// v0.13.5: a Long effect: the look comes off again when it ends (whoBackJob).
bool isMan(const Ped& p) { return leadOf(p) == 1 || (leadOf(p) != 0 && PED::IS_PED_MALE(p)); }
bool whoOk() {
    return !g_whoBusy && !g_who.on && !suitBusy() && !zooBusy() && !g_morph.on && !g_morph.busy && !g_morph.original.valid() && !peeBodyBusy() &&
           leadOf(self()) >= 0 && !PED::IS_PED_DEAD_OR_DYING(self(), TRUE);
}
void whoStart() {
    if (g_whoBusy) return;  // v0.14.7: it's still going: this one is the same one
    g_who.wanted = true;
    g_whoBusy = true;
    if (!postJob(whoJob, nullptr)) g_whoBusy = false;
}

struct Suit {
    bool on = false, busy = false, back = false;  // back: the way back is still to run
    Ped ped;
    std::vector<looks::Piece> before;
    double nextCheck = 0;
    int redress = 0;
} g_suit;
bool suitWorn(Ped p) {
    std::vector<looks::Piece> now;
    if (!looks::worn(p, &now)) return true;  // can't tell now: leave it be
    for (const looks::Piece& x : now)
        if (x.cat == kCostumeCat || isSuitItem(x.item)) return true;
    return false;
}
void KEROSENE_CALL suitJob(void* again) {
    struct Done { ~Done() { g_suit.busy = false; } } done;
    const Ped me = self();
    char msg[160];
    if (!g_suit.on || leadOf(me) != 1) { g_suit.on = false; return; }
    if (!again) {
        std::vector<looks::Piece> now;
        if (!looks::worn(me, &now)) {
            logLine("chaos: Suspect Is a Furry: Jason's clothes couldn't be read: not dressed");
            g_suit.on = false;
            return;
        }
        g_suit.ped = me;
        g_suit.before.clear();
        for (const looks::Piece& x : now)
            if (looks::clothing(x.cat)) g_suit.before.push_back(x);
        g_suit.redress = 0;
    }
    bool costume = false;
    int on = quickSuit(me, &costume);
    if (!costume) {
        if (!again && !suitDonor()) {  // no kit: his clothes stay on
            logLine("chaos: Suspect Is a Furry: no suit for Jason; his clothes stay (the stars still come)");
            suitDonorGone();
            for (const looks::Piece& x : g_suit.before) {
                const char* why = "";
                x.keyed ? looks::wearKey(me, x.lo, x.hi) : looks::wearItem(me, x.item, &why);
            }
            g_suit.on = false;
            return;
        }
        on = dressSuit(me, &costume);
    }
    if (!costume && !again) {  // not the costume itself: he isn't left in a mask; his own clothes go back
        int back = 0;
        for (const looks::Piece& x : g_suit.before) {
            const char* why = "";
            if (x.keyed ? looks::wearKey(me, x.lo, x.hi) : looks::wearItem(me, x.item, &why)) ++back;
        }
        std::vector<uint32_t> cats;
        std::vector<looks::Piece> now;
        if (looks::worn(me, &now))
            for (const looks::Piece& x : now)
                if (isSuitItem(x.item) && std::find(cats.begin(), cats.end(), x.cat) == cats.end()) cats.push_back(x.cat);
        looks::takeOff(me, cats);
        snprintf(msg, sizeof msg, "chaos: Suspect Is a Furry: the costume didn't go on; %d of %d of Jason's pieces back (the stars still come)", back,
                 int(g_suit.before.size()));
        logLine(msg);
        g_suit.before.clear();
        suitDonorGone();
        g_suit.on = false;
        return;
    }
    g_suit.nextCheck = g_now + 3.0;
    if (again) {
        snprintf(msg, sizeof msg, "chaos: Suspect Is a Furry: the game dressed Jason again; suit put back (%d pieces)", on);
        logLine(msg);
        return;
    }
    int keyed = 0;
    for (const looks::Piece& x : g_suit.before) keyed += x.keyed ? 1 : 0;
    snprintf(msg, sizeof msg, "chaos: Suspect Is a Furry: Jason in the suit; his %d clothes and accessories (%d with keys) kept to put back",
             int(g_suit.before.size()), keyed);
    logLine(msg);
}
void KEROSENE_CALL suitBackJob(void*) {
    struct Done { ~Done() { g_suit.busy = false; } } done;
    g_suit.back = false;
    const Ped p = g_suit.ped;
    char msg[200];
    if (!exists(p) || self() != p) {
        logLine("chaos: back from a fursuit: Jason isn't the one you control now; nothing put back");
        g_suit.before.clear();
        suitDonorGone();
        return;
    }
    std::vector<looks::Piece> now;
    std::vector<uint32_t> cats;
    if (looks::worn(p, &now))
        for (const looks::Piece& x : now)
            if (isSuitItem(x.item) &&
                std::find(cats.begin(), cats.end(), x.cat) == cats.end())
                cats.push_back(x.cat);
    const bool off = looks::takeOff(p, cats);
    WAIT(250);
    int back = 0;
    for (const looks::Piece& x : g_suit.before) {
        const char* why = "";
        if (x.keyed ? looks::wearKey(p, x.lo, x.hi) : looks::wearItem(p, x.item, &why)) ++back;
        if (!exists(p)) break;
    }
    snprintf(msg, sizeof msg, "chaos: back from a fursuit: %d suit categories %s, %d of %d of Jason's pieces back on", int(cats.size()),
             off ? "off" : "NOT taken off", back, int(g_suit.before.size()));
    logLine(msg);
    g_suit.before.clear();
    suitDonorGone();
}
void suitTick() {
    if (g_suit.busy) return;
    if (g_suit.back) {
        g_suit.busy = true;
        if (!postJob(suitBackJob, nullptr)) g_suit.busy = false;
        return;
    }
    // v0.14.8 (reported: a stutter every few seconds during Suspect Is a Furry): the 3 s check that the suit was still on
    // read every piece Jason wore (looks::worn), like the head modes' old check. The suit now goes on once and is left;
    // if the game dresses him again, it stays that way until the effect ends.
}
bool suitBusy() { return g_suit.on || g_suit.busy || g_suit.back; }
bool furryOk() { return morphOk() && !g_suit.on && !g_suit.busy && !g_suit.back && !zooBusy(); }
double g_furryStarsAt = 0;  // v0.13.0: when the stars come (0: none to come)
int g_furryStarsTries = 0;
void furryStarsTick() {
    if (g_furryStarsAt <= 0 || g_now < g_furryStarsAt) return;
    const int lvl = PLAYER::GET_PLAYER_WANTED_LEVEL(self());
    if (g_furryStarsTries > 0 && lvl >= 3) {
        g_furryStarsAt = 0;
        char m[80];
        snprintf(m, sizeof m, "chaos: Suspect Is a Furry: %d stars (try %d)", lvl, g_furryStarsTries);
        logLine(m);
        return;
    }
    if (g_furryStarsTries >= 3) {
        g_furryStarsAt = 0;
        logLine("chaos: Suspect Is a Furry: the stars didn't stick after 3 tries (is Kerosene's Never Wanted or Police Ignore You on?)");
        return;
    }
    if (g_furryStarsTries == 0) notify("Suspect is a furry! The police are on their way");
    ++g_furryStarsTries;
    raiseWanted(std::max(1, 3 - lvl));
    g_furryStarsAt = g_now + 1.0;
}
void furryStart() {
    g_furryStarsAt = g_now + 5.0;
    g_furryStarsTries = 0;
    notify("Suspect is a furry!");
    if (g_suit.busy) return;  // v0.14.7: it's still going: this one is the same one
    if (leadOf(self()) == 1 && looks::piecesOk()) {
        g_suit.on = true;
        g_suit.busy = true;
        if (!postJob(suitJob, nullptr)) g_suit.on = g_suit.busy = false;
        return;
    }
    morphStart(true);
}
void furryStop() {
    g_furryStarsAt = 0;  // v0.13.0: stopped before the stars came: none come
    if (g_suit.on || g_suit.busy) {
        g_suit.on = false;
        g_suit.back = true;  // suitTick runs it once nothing else of the suit's is running
        return;
    }
    morphStop();
}

// ---- Zootopia: every human ped nearby (including mission NPCs and the player, even in cutscenes) wears a fursuit
// without touching police wanted behavior or ped AI/tasks, then restores their original outfits on stop.
struct ZooKey {
    uint64_t a = 0, b = 0;
    bool operator==(const ZooKey& o) const { return a == o.a && b == o.b; }
};
struct ZooHash {
    size_t operator()(const ZooKey& k) const { return size_t(k.a ^ (k.b * 0x9E3779B97F4A7C15ull)); }
};
ZooKey zooKey(const Ped& p) { return {p.a, p.b}; }
struct ZooEntry {
    Ped ped;
    uint32_t outfit = 0;
    std::vector<looks::Piece> pieces;
    bool replacedLook = false;
};
struct ZooState {
    bool on = false, busy = false, back = false;
    double nextScan = 0;
    Ped donor;
    std::unordered_map<ZooKey, ZooEntry, ZooHash> entries;
    std::unordered_set<ZooKey, ZooHash> skip;
} g_zoo;
bool zooBusy() { return g_zoo.on || g_zoo.busy || g_zoo.back; }
bool zooWearExtra(Ped p, uint32_t item, uint32_t pack, int gender, int waits) {
    const uint64_t lo = uint64_t(item) | (uint64_t(pack) << 32);
    const uint32_t hi = uint32_t(((gender == 1 ? 1 : 0) << 4) | 1) | (0x04u << 8) | (0x0Fu << 16) | (0xFFu << 24);
    return looks::wearKey(p, lo, hi, waits);
}
void zooDonorClear() {
    if (exists(g_zoo.donor)) dropEntity(g_zoo.donor, true);
    g_zoo.donor = Ped{};
}
bool zooDonorEnsure() {
    if (exists(g_zoo.donor)) return true;
    const uint64_t key = modelKey(kFurryModel);
    if (!bool8(vh::invoke<uint64_t>(kIsModelAPed, key))) return false;
    loadPedModel(key);
    const Vector3 c = coords(self());
    Ped dp;
    const bool made = spawnPed(key, vec(c.x, c.y, c.z + 60.f), 0.f, &dp) && dp.valid() && exists(dp);
    vh::invoke<void>(kModelNoLongerNeeded, key);
    if (!made) return false;
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(dp, TRUE, TRUE);
    hidePed(dp, true);
    WAIT(200);
    if (g_suitLook < 0 && g_zoo.on && exists(dp)) suitLook(dp);
    g_zoo.donor = dp;
    return true;
}
void zooRestoreEntry(ZooEntry& e, VhOutfitApply apply, VhOutfitRelease release, bool selfProtected) {
    if (exists(e.ped) && !selfProtected) {
        if (e.outfit && apply && apply(e.ped, e.outfit)) {
            // Native outfit restore succeeded cleanly.
        } else if (looks::piecesOk()) {
            looks::takeOff(e.ped, {kCostumeCat});
            if (e.replacedLook) {
                std::vector<looks::Piece> now;
                if (looks::worn(e.ped, &now)) {
                    std::vector<uint32_t> extra;
                    for (const looks::Piece& x : now)
                        if ((looks::clothing(x.cat) || looks::bodyOrHair(x.cat)) &&
                            std::none_of(e.pieces.begin(), e.pieces.end(), [&](const looks::Piece& y) { return y.item == x.item; }))
                            extra.push_back(x.cat);
                    if (!extra.empty()) looks::takeOff(e.ped, extra);
                }
                const char* dwhy = "";
                looks::wearFrom(e.ped, vh::invoke<uint64_t>(kGetEntityModel, e.ped), 0, &dwhy);
            }
            std::vector<looks::Piece> cur;
            looks::worn(e.ped, &cur);
            for (const looks::Piece& x : e.pieces) {
                if (!exists(e.ped)) break;
                if (std::any_of(cur.begin(), cur.end(), [&](const looks::Piece& y) { return y.item == x.item; })) continue;
                const char* dwhy = "";
                if (x.keyed) looks::wearKey(e.ped, x.lo, x.hi, 6);
                else if (x.item) looks::wearItem(e.ped, x.item, &dwhy, 6);
            }
        }
    }
    if (e.outfit && release) release(e.outfit);
    e.outfit = 0;
}
void KEROSENE_CALL zooJob(void*) {
    struct Done { ~Done() { g_zoo.busy = false; } } done;
    if (!g_zoo.on || !looks::piecesOk()) { g_zoo.nextScan = g_now + 0.75; return; }
    static const VhOutfitSave save = vhFn<VhOutfitSave>("outfitSave");
    static const VhOutfitApply apply = vhFn<VhOutfitApply>("outfitApply");
    static const VhOutfitRelease release = vhFn<VhOutfitRelease>("outfitRelease");

    // 1. Prune despawned peds first so outfitSave collection handles never leak.
    for (auto it = g_zoo.entries.begin(); it != g_zoo.entries.end();) {
        if (!exists(it->second.ped)) {
            if (it->second.outfit && release) release(it->second.outfit);
            it = g_zoo.entries.erase(it);
        } else {
            ++it;
        }
    }
    if (g_zoo.skip.size() > 256) g_zoo.skip.clear();
    const bool firstPass = g_zoo.entries.empty() && !exists(g_zoo.donor);
    zooDonorEnsure();
    if (!g_zoo.on) return;

    const Ped me = self();
    const bool skipMe = g_morph.on || g_morph.busy || g_suit.on || g_suit.busy || g_who.on || g_whoBusy;
    const Vector3 ref = inCutscene() ? CAM::GET_FINAL_RENDERED_CAM_COORD() : coords(me);

    // 2. Gather human peds from the full ped pool (including cutscene/mission actors & passengers).
    std::vector<Ped> raw;
    {
        static std::vector<Entity> pool(512);
        int n = worldGetAll(VH_WORLD_PEDS, pool.data(), int(pool.size()));
        if (n > int(pool.size())) {
            pool.resize(size_t(n) + 128);
            n = worldGetAll(VH_WORLD_PEDS, pool.data(), int(pool.size()));
        }
        if (n > 0) {
            for (int i = 0; i < std::min(n, int(pool.size())); ++i) raw.push_back(Ped(pool[size_t(i)]));
        } else {
            raw = pedsWide(160.f, 64);
            if (exists(me)) raw.push_back(me);
        }
    }
    struct Cand { Ped ped; int prio; float dist; };
    std::vector<Cand> cands;
    cands.reserve(raw.size());
    std::unordered_set<ZooKey, ZooHash> seen;
    for (const Ped& p : raw) {
        if (!exists(p)) continue;
        if (p == g_zoo.donor || p == g_suitDonor || p == g_suitDonor2 || p == g_hiddenSelf) continue;
        if (p == me && skipMe) continue;
        const ZooKey k = zooKey(p);
        if (!seen.insert(k).second) continue;
        if (g_zoo.entries.count(k) || g_zoo.skip.count(k)) continue;
        if (!PED::IS_PED_HUMAN(p) || PED::IS_PED_DEAD_OR_DYING(p, TRUE)) continue;
        const bool mission = p != me && ENTITY::IS_ENTITY_A_MISSION_ENTITY(p) != FALSE;
        const float d = p == me ? 0.f : dist(coords(p), ref);
        if (p != me && d > (mission ? 350.f : 160.f)) continue;
        cands.push_back({p, p == me ? 0 : mission ? 1 : 2, d});
    }
    std::sort(cands.begin(), cands.end(), [](const Cand& x, const Cand& y) {
        return x.prio != y.prio ? x.prio < y.prio : x.dist < y.dist;
    });

    constexpr size_t kZooCap = 48;
    constexpr size_t kZooOutfitCap = 36;
    int savedCount = 0;
    for (const auto& kv : g_zoo.entries)
        if (kv.second.outfit) ++savedCount;

    // 3. Pass 1: try direct animal costume piece (preserves ped's clothes/role); queue wearFrom fallback where needed.
    struct LookTry { ZooKey key; ZooEntry entry; };
    std::vector<LookTry> lookPending;
    int dressedItem = 0, dressedLook = 0, skipped = 0;
    bool playerOk = skipMe ? false : (g_zoo.entries.count(zooKey(me)) > 0);
    std::string lastWhy;
    int step = 0;
    for (const Cand& c : cands) {
        if (!g_zoo.on) break;
        if (g_zoo.entries.size() + lookPending.size() >= kZooCap) {
            if (c.prio >= 2) break;
            ZooKey victim{};
            float farDist = -1.f;
            for (const auto& kv : g_zoo.entries) {
                if (kv.second.ped == me || (exists(kv.second.ped) && ENTITY::IS_ENTITY_A_MISSION_ENTITY(kv.second.ped))) continue;
                const float ed = exists(kv.second.ped) ? dist(coords(kv.second.ped), ref) : 9999.f;
                if (ed > farDist) { farDist = ed; victim = kv.first; }
            }
            if (!victim.a && !victim.b) break;
            auto vit = g_zoo.entries.find(victim);
            if (vit != g_zoo.entries.end()) {
                if (vit->second.outfit) --savedCount;
                zooRestoreEntry(vit->second, apply, release, false);
                g_zoo.entries.erase(vit);
            }
        }
        const Ped p = c.ped;
        if (!exists(p) || PED::IS_PED_DEAD_OR_DYING(p, TRUE)) continue;
        if (hasCostume(p)) {
            if (p == me) playerOk = true;
            g_zoo.skip.insert(zooKey(p));
            continue;
        }
        ZooEntry e;
        e.ped = p;
        if (save && (savedCount < int(kZooOutfitCap) || c.prio < 2)) {
            e.outfit = save(p);
            if (e.outfit) ++savedCount;
        }
        looks::worn(p, &e.pieces);
        const char* why = "";
        const int wFirst = (firstPass && step == 0) || p == me ? 15 : 2;
        const int gen = isMan(p) ? 1 : 2;
        bool on = looks::wearItem(p, kOutfit2[0].item, &why, wFirst) && hasCostume(p);
        if (!on && exists(p) && kOutfit2[0].pack)
            on = zooWearExtra(p, kOutfit2[0].item, kOutfit2[0].pack, gen, wFirst) && hasCostume(p);
        if (!on && exists(p) && kOutfit2[0].alt)
            on = zooWearExtra(p, kOutfit2[0].item, kOutfit2[0].alt, gen, wFirst) && hasCostume(p);
        if (!on && exists(p) && gen != 1 && kOutfit2[0].pack) {
            on = zooWearExtra(p, kOutfit2[0].item, kOutfit2[0].pack, 1, 2) && hasCostume(p);
            if (!on && exists(p) && kOutfit2[0].alt)
                on = zooWearExtra(p, kOutfit2[0].item, kOutfit2[0].alt, 1, 2) && hasCostume(p);
        }
        if (on) {
            g_zoo.entries[zooKey(p)] = std::move(e);
            ++dressedItem;
            if (p == me) playerOk = true;
        } else if (exists(p) && g_suitLook >= 0 && (e.outfit || p == me) &&
                   looks::wearFrom(p, modelKey(kFurryModel), g_suitLook, &why)) {
            e.replacedLook = true;
            lookPending.push_back({zooKey(p), std::move(e)});
        } else {
            if (why && why[0] && lastWhy.empty()) lastWhy = why;
            if (e.outfit) --savedCount;
            if (e.outfit && release) release(e.outfit);
            g_zoo.skip.insert(zooKey(p));
            ++skipped;
        }
        if (++step % 4 == 0) WAIT(0);
    }

    // 4. Pass 2: verify batched wearFrom peds together in a short shared wait window.
    if (!lookPending.empty()) {
        for (int t = 0; t < 6 && g_zoo.on; ++t) {
            bool allIn = true;
            for (const LookTry& lt : lookPending)
                if (exists(lt.entry.ped) && !hasCostume(lt.entry.ped)) { allIn = false; break; }
            if (allIn) break;
            WAIT(50);
        }
        for (LookTry& lt : lookPending) {
            if (g_zoo.on && exists(lt.entry.ped) && hasCostume(lt.entry.ped)) {
                if (lt.entry.ped == me) playerOk = true;
                g_zoo.entries[lt.key] = std::move(lt.entry);
                ++dressedLook;
            } else {
                zooRestoreEntry(lt.entry, apply, release, false);
                g_zoo.skip.insert(lt.key);
                ++skipped;
            }
        }
    }
    if (dressedItem + dressedLook > 0 || (firstPass && skipped > 0)) {
        char m[240];
        snprintf(m, sizeof m, "chaos: Zootopia: +%d costume, +%d look (%zu active, %d skipped, you: %s%s%s)",
                 dressedItem, dressedLook, g_zoo.entries.size(), skipped,
                 skipMe ? "kept" : (playerOk ? "yes" : "no"),
                 lastWhy.empty() ? "" : ", err: ", lastWhy.c_str());
        logLine(m);
    }
    g_zoo.nextScan = g_now + 0.75;
}
void KEROSENE_CALL zooBackJob(void*) {
    struct Done { ~Done() { g_zoo.busy = false; } } done;
    auto todo = std::move(g_zoo.entries);
    g_zoo.entries.clear();
    g_zoo.skip.clear();
    g_zoo.back = false;
    static const VhOutfitApply apply = vhFn<VhOutfitApply>("outfitApply");
    static const VhOutfitRelease release = vhFn<VhOutfitRelease>("outfitRelease");
    const Ped me = self();
    const bool protectSelf = g_morph.on || g_morph.busy || g_suit.on || g_suit.busy || g_who.on || g_whoBusy;
    int restored = 0, gone = 0;
    int step = 0;
    for (auto& kv : todo) {
        if (!exists(kv.second.ped)) ++gone;
        else ++restored;
        zooRestoreEntry(kv.second, apply, release, kv.second.ped == me && protectSelf);
        if (++step % 4 == 0) WAIT(0);
    }
    zooDonorClear();
    char m[128];
    snprintf(m, sizeof m, "chaos: Zootopia: over (%d restored, %d despawned)", restored, gone);
    logLine(m);
}
void zooStart() {
    g_zoo.back = false;
    g_zoo.on = true;
    g_zoo.nextScan = 0;
}
void zooStop() {
    g_zoo.on = false;
    g_zoo.back = !g_zoo.entries.empty() || exists(g_zoo.donor);
}
void zooTick() {
    if (g_zoo.back && !g_zoo.busy) {
        g_zoo.busy = true;
        if (!postJob(zooBackJob, nullptr)) g_zoo.busy = false;
        return;
    }
    if (g_zoo.on && !g_zoo.busy && g_now >= g_zoo.nextScan) {
        g_zoo.busy = true;
        if (!postJob(zooJob, nullptr)) g_zoo.busy = false;
    }
}

namespace fp {
constexpr uint64_t kStateRva = 0x05073C20;
constexpr uint32_t kModeAt = 0x98, kFirstPerson = 2;
const uint8_t kStateSig[] = {0x48, 0x83, 0xEC, 0x28, 0xE8, 0xA7, 0x00, 0x00, 0x00, 0x84, 0xC0, 0x74, 0x09};
int g_ok = 0;  // 0 unchecked, 1 ready, -1 not this build
bool g_held = false;
uint32_t g_saved = 0;
uint64_t guardedState(uint64_t fn) {
    uint64_t r = 0;
    if (!sehGuard([&]() { r = reinterpret_cast<uint64_t(MS_ABI*)()>(fn)(); })) return 0;
    return r;
}
uint32_t* mode() {
    static uint64_t base = 0;
    if (!g_ok) {
        g_ok = -1;
        base = reinterpret_cast<uint64_t>(getGameBase());
        uint32_t pe = 0, stamp = 0, size = 0;
        if (base && looks::readable(base, 0x400)) {
            memcpy(&pe, reinterpret_cast<const void*>(base + 0x3C), 4);
            if (pe >= 0x40 && pe <= 0x1000 && looks::readable(base + pe, 0x60)) {
                memcpy(&stamp, reinterpret_cast<const void*>(base + pe + 8), 4);
                memcpy(&size, reinterpret_cast<const void*>(base + pe + 0x18 + 0x38), 4);
            }
        }
        if (stamp == looks::kGameBuild && size == looks::kImageSize && looks::readable(base + kStateRva, sizeof kStateSig) &&
            memcmp(reinterpret_cast<const void*>(base + kStateRva), kStateSig, sizeof kStateSig) == 0)
            g_ok = 1;
        else
            logLine("chaos: First Person: the game's camera view state isn't where 1.0.2.1 has it: switched off");
    }
    if (g_ok < 0) return nullptr;
    const uint64_t st = guardedState(base + kStateRva);
    return st && looks::readable(st + kModeAt, 4) ? reinterpret_cast<uint32_t*>(st + kModeAt) : nullptr;
}
bool ok() { return mode() != nullptr; }
void tick(double) {
    uint32_t* m = mode();
    if (!m) return;
    if (!g_held) {
        g_saved = *m;
        g_held = true;
        char msg[96];
        snprintf(msg, sizeof msg, "chaos: First Person: saved view mode %u", g_saved);
        logLine(msg);
    }
    if (inCutscene()) return;
    PAD::DISABLE_CONTROL_ACTION(0, joaat("INPUT_NEXT_CAMERA"), TRUE);
    PAD::DISABLE_CONTROL_ACTION(0, joaat("INPUT_VEH_CIN_CAM"), TRUE);
    if (*m != kFirstPerson) *m = kFirstPerson;
}
void stop() {
    uint32_t* m = mode();
    if (m && g_held && g_saved != kFirstPerson) *m = g_saved;
    g_held = false;
}
}  // namespace fp

// ---- Locked In (v0.10.8): you can't get out of the vehicle you're in. Its doors locked with the player inside (lock
// state 4, as in GTA V), the game's exit control (INPUT_VEH_EXIT; VI looks controls up by the hash of the name)
// disabled every frame, and if you're out anyway (thrown out, a script) you're put back in your seat. Ends early if the
// vehicle is gone or wrecked or you die. The doors' lock state is put back.
struct Lock { Vehicle v; int seat = -1, was = 1; bool on = false; } g_lock;
void lockStart() {
    g_lock = Lock{};
    if (inCutscene()) return;
    const Vehicle v = myVehicle();
    if (!exists(v)) return;
    const bool owned = ENTITY::IS_ENTITY_A_MISSION_ENTITY(v) && std::find(g_swapMade.begin(), g_swapMade.end(), v) == g_swapMade.end();
    if (owned && seatIn(self(), v) != -1) return;
    g_lock.v = v;
    g_lock.seat = std::max(-1, seatIn(self(), v));
    g_lock.was = VEHICLE::GET_VEHICLE_DOOR_LOCK_STATUS(v);
    VEHICLE::SET_VEHICLE_DOORS_LOCKED(v, 4);
    g_lock.on = true;
}
void lockTick(double) {
    if (!g_lock.on) return;
    if (inVehicle() && myVehicle() != g_lock.v) {  // swapped into another (Replace Vehicle, Boomazoom): that one's locked now
        if (exists(g_lock.v)) VEHICLE::SET_VEHICLE_DOORS_LOCKED(g_lock.v, g_lock.was > 0 ? g_lock.was : 1);
        g_lock.v = myVehicle();
        g_lock.seat = std::max(-1, seatIn(self(), g_lock.v));
        g_lock.was = VEHICLE::GET_VEHICLE_DOOR_LOCK_STATUS(g_lock.v);
        VEHICLE::SET_VEHICLE_DOORS_LOCKED(g_lock.v, 4);
    }
    const Vehicle v = g_lock.v;
    if (!exists(v) || ENTITY::IS_ENTITY_DEAD(v) || PED::IS_PED_DEAD_OR_DYING(self(), TRUE)) {
        g_lock.on = false;
        return;
    }
    if (inCutscene()) return;
    PAD::DISABLE_CONTROL_ACTION(0, joaat("INPUT_VEH_EXIT"), TRUE);
    if (!PED::IS_PED_IN_VEHICLE(self(), v, FALSE, FALSE, FALSE)) {
        const int seat = exists(VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, g_lock.seat)) ? -2 : g_lock.seat;  // taken: any free seat
        PED::SET_PED_INTO_VEHICLE(self(), v, seat);
    }
}
void lockStop() {
    if (exists(g_lock.v)) VEHICLE::SET_VEHICLE_DOORS_LOCKED(g_lock.v, g_lock.was > 0 ? g_lock.was : 1);
    g_lock.on = false;
}

constexpr uint32_t kPeeScenario = 0xA1FE7ED0u;
constexpr int kPeeMs = 20000;
const char* const kPeeBlocked[] = {"INPUT_MOVE_LR", "INPUT_MOVE_UD", "INPUT_MOVE_UP_ONLY", "INPUT_MOVE_DOWN_ONLY", "INPUT_MOVE_LEFT_ONLY",
    "INPUT_MOVE_RIGHT_ONLY", "INPUT_SPRINT", "INPUT_JUMP", "INPUT_DUCK", "INPUT_ENTER", "INPUT_ATTACK", "INPUT_ATTACK2", "INPUT_AIM",
    "INPUT_MELEE_ATTACK_LIGHT", "INPUT_MELEE_ATTACK_HEAVY", "INPUT_MELEE_ATTACK_ALTERNATE", "INPUT_MELEE_BLOCK", "INPUT_COVER", "INPUT_RELOAD",
    "INPUT_SELECT_WEAPON", "INPUT_WEAPON_WHEEL_NEXT", "INPUT_WEAPON_WHEEL_PREV", "INPUT_NEXT_WEAPON", "INPUT_PREV_WEAPON", "INPUT_CONTEXT",
    "INPUT_TALK", "INPUT_DIVE", "INPUT_SPECIAL_ABILITY", "INPUT_DETONATE", "INPUT_VEH_EXIT", "INPUT_VEH_ACCELERATE", "INPUT_VEH_BRAKE",
    "INPUT_MELEE_ATTACK1", "INPUT_MELEE_ATTACK2", "INPUT_MELEE_GRAPPLE", "INPUT_MELEE_GRAPPLE_ATTACK", "INPUT_MELEE_GRAPPLE_CHOKE",
    "INPUT_MELEE_GRAPPLE_REVERSAL", "INPUT_MELEE_GRAPPLE_BREAKOUT", "INPUT_MELEE_GRAPPLE_STAND_SWITCH", "INPUT_MELEE_MODIFIER",
    "INPUT_CONTEXT_SECONDARY", "INPUT_CONTEXT_A", "INPUT_CONTEXT_B", "INPUT_CONTEXT_X", "INPUT_CONTEXT_Y", "INPUT_CONTEXT_LB",
    "INPUT_CONTEXT_RB", "INPUT_CONTEXT_LT", "INPUT_CONTEXT_RT", "INPUT_INTERACT_LOCKON", "INPUT_INTERACT_NEG", "INPUT_INTERACT_POS",
    "INPUT_INTERACT_OPTION1", "INPUT_INTERACT_OPTION2", "INPUT_PICKUP", "INPUT_ARREST", "INPUT_ACCURATE_AIM", "INPUT_THROW_GRENADE",
    "INPUT_WEAPON_SPECIAL", "INPUT_WEAPON_SPECIAL_TWO", "INPUT_DROP_WEAPON", "INPUT_DROP_AMMO", "INPUT_SPECIAL_ABILITY_SECONDARY",
    "INPUT_SPECIAL_ABILITY_PC", "INPUT_PHONE", "INPUT_WHISTLE", "INPUT_LOOT", "INPUT_LOOT2", "INPUT_LOOT3", "INPUT_DUCK_SECONDARY",
    "INPUT_SELECT_NEXT_WEAPON", "INPUT_SELECT_PREV_WEAPON", "INPUT_OPEN_WHEEL_MENU", "INPUT_OPEN_SATCHEL_MENU", "INPUT_QUICK_USE_ITEM",
    "INPUT_EMOTE_ACTION", "INPUT_EMOTE_GREET", "INPUT_EMOTE_TAUNT", "INPUT_EMOTE_COMM", "INPUT_EMOTE_DANCE", "INPUT_REVEAL_HUD",
    "INPUT_VEH_MOVE_LR", "INPUT_VEH_MOVE_UD", "INPUT_VEH_HANDBRAKE", "INPUT_VEH_DUCK", "INPUT_VEH_HEADLIGHT", "INPUT_VEH_HORN",
    "INPUT_VEH_ATTACK", "INPUT_VEH_ATTACK2", "INPUT_VEH_AIM", "INPUT_VEH_NEXT_RADIO", "INPUT_VEH_PREV_RADIO", "INPUT_VEH_LOOK_BEHIND",
    "INPUT_VEH_SELECT_NEXT_WEAPON", "INPUT_VEH_SELECT_PREV_WEAPON", "INPUT_VEH_SHUFFLE", "INPUT_VEH_JUMP", "INPUT_VEH_HOTWIRE_LEFT",
    "INPUT_VEH_HOTWIRE_RIGHT", "INPUT_VEH_PUSHBIKE_PEDAL", "INPUT_VEH_PUSHBIKE_SPRINT", "INPUT_VEH_SPECIAL", "INPUT_VEH_CINEMATIC_UD",
    "INPUT_VEH_CINEMATIC_LR", "INPUT_VEH_ROOF", "INPUT_VEH_DROP_PROJECTILE", "INPUT_VEH_FLY_ATTACK", "INPUT_VEH_FLY_ATTACK2",
    "INPUT_VEH_PASSENGER_ATTACK", "INPUT_VEH_PASSENGER_AIM", "INPUT_VEH_EXIT_SECONDARY"};
constexpr double kPeeRetryFor = 60.0, kPeeRetryEvery = 2.0;
struct Pee { bool on = false, playing = false, seen = false, leaving = false, swapping = false; Ped ped; double startAt = 0, playedAt = 0, seenAt = 0, until = 0; int tries = 0, replays = 0; } g_pee;
void peeBlock() {
    static std::vector<Hash> hashes;
    if (hashes.empty())
        for (const char* n : kPeeBlocked) hashes.push_back(joaat(n));
    for (Hash h : hashes) PAD::DISABLE_CONTROL_ACTION(0, h, TRUE);
}
bool peeLocked() { return g_pee.on && (g_pee.playing || g_pee.leaving || PED::IS_PED_IN_ANY_VEHICLE(g_pee.ped, FALSE, FALSE, FALSE)); }
void peePlay(const Ped& me) {
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(me, TRUE);
    ENTITY::FREEZE_ENTITY_POSITION(me, TRUE);  // v0.13.0: held where you stand: a stick can't walk you out of it
    TASK::CLEAR_PED_TASKS(me, TRUE, FALSE);
    TASK::TASK_START_SCENARIO_IN_PLACE_HASH(me, kPeeScenario, kPeeMs, TRUE, 0, -1.0f, FALSE);
    g_pee.playing = true;
    g_pee.playedAt = g_now;
    ++g_pee.tries;
}
// The man for Take a Piss (v0.13.5): made where you stand, control moved into him (as morphJob does), and the body you
// were (Jason, Lucia, a stranger, an animal) hidden 25 m under you until peeBackJob moves you back into it.
struct PeeBody { bool active = false, busy = false, back = false; Ped held, man; double nextFollow = 0, retryAt = 0; int tries = 0; } g_peeBody;
bool peeBodyBusy() { return g_peeBody.active || g_peeBody.busy; }
void KEROSENE_CALL peeSwapJob(void*) {
    struct Done { ~Done() { g_peeBody.busy = false; } } done;
    const Ped cur = self();
    if (!g_pee.on || !exists(cur)) return;
    uint64_t key = 0;
    const char* name = "";
    constexpr int n = int(sizeof kWhoAmIMen / sizeof *kWhoAmIMen);
    for (int t = 0; t < 12 && !key; ++t) {
        name = kWhoAmIMen[rnd() % n];
        const uint64_t k = modelKey(name);
        if (bool8(vh::invoke<uint64_t>(kIsModelAPed, k))) key = k;
    }
    if (!key) return;
    if (!loadPedModel(key)) morphLog("chaos: Take a Piss: %s didn't report loaded; made anyway", name);
    const Vehicle veh = PED::GET_VEHICLE_PED_IS_USING(cur, FALSE);
    const int seat = seatIn(cur, veh);
    const Vector3 pos = coords(cur);
    const float h = ENTITY::GET_ENTITY_HEADING(cur);
    Ped np;
    const bool made = spawnPed(key, vec(pos.x, pos.y, pos.z + 0.5f), h, &np) && np.valid();
    vh::invoke<void>(kModelNoLongerNeeded, key);
    if (!made || !exists(np)) return;
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(np, TRUE, TRUE);
    ENTITY::SET_ENTITY_VISIBLE(np, TRUE);
    if (!g_pee.on || self() != cur || !takeControlOf(np)) {
        dropEntity(np, true);
        return;
    }
    PeeBody& b = g_peeBody;
    b.held = cur;
    b.man = np;
    b.back = false;
    b.tries = 0;
    b.nextFollow = g_now + 1.0;
    b.active = true;
    if (!g_morph.original.valid()) g_hiddenSelf = cur;  // your story character: left out of the ped effects
    hidePed(cur, true);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(cur, vec(pos.x, pos.y, pos.z - 25.f), TRUE, TRUE, FALSE, -1.0f);  // frees the seat
    if (seat >= -1 && exists(veh)) {
        PED::SET_PED_INTO_VEHICLE(np, veh, seat);
    } else {
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(np, pos, FALSE, FALSE, FALSE, -1.0f);
        ENTITY::SET_ENTITY_HEADING(np, h);
    }
    PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(np, TRUE);
    morphLog("chaos: Take a Piss: you're %s for it", name);
}
void KEROSENE_CALL peeBackJob(void*) {
    PeeBody& b = g_peeBody;
    struct Done { ~Done() { g_peeBody.busy = false; } } done;
    const Ped held = b.held, man = b.man, cur = self();
    auto finished = [&b, held] {
        if (g_hiddenSelf == held && !g_morph.original.valid()) g_hiddenSelf = Ped{};
        b = PeeBody{};
    };
    // Control went elsewhere already (a body effect's own way back), or the body you were is gone: the man just goes.
    if (cur != man || !exists(held) || ENTITY::IS_ENTITY_DEAD(held)) {
        if (exists(man) && man != self()) dropEntity(man, true);
        if (exists(held) && held != self() && held != g_morph.original && held != g_morph.body) hidePed(held, false);
        finished();
        return;
    }
    const Vehicle veh = PED::GET_VEHICLE_PED_IS_USING(cur, FALSE);
    const int seat = seatIn(cur, veh);
    const Vector3 pos = coords(cur);
    const float h = ENTITY::GET_ENTITY_HEADING(cur);
    hidePed(held, false);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(held, pos, FALSE, FALSE, FALSE, -1.0f);
    ENTITY::SET_ENTITY_HEADING(held, h);
    if (!takeControlOf(held)) {  // tried again in 3 s, 10 times
        hidePed(held, true);
        b.retryAt = g_now + 3.0;
        if (++b.tries >= 10) {
            notify("Chaos VI couldn't switch you back: use Kerosene's Restore Original Character");
            finished();
        }
        return;
    }
    if (exists(man) && man != self()) dropEntity(man, true);
    if (seat >= -1 && exists(veh)) PED::SET_PED_INTO_VEHICLE(held, veh, seat);
    ENTITY::SET_ENTITY_VISIBLE(held, TRUE);
    logLine("chaos: Take a Piss: back in the body you were");
    finished();
}
// Every frame: the body you were kept 25 m under the man, and the way back once the leak is done.
void peeBodyTick() {
    PeeBody& b = g_peeBody;
    if (!b.active || b.busy) return;
    const Ped me = self();
    if (exists(b.held) && me == b.man && g_now >= b.nextFollow) {
        b.nextFollow = g_now + 1.0;
        const Vector3 c = coords(me);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(b.held, vec(c.x, c.y, c.z - 25.f), TRUE, TRUE, FALSE, -1.0f);
        if (ENTITY::IS_ENTITY_VISIBLE(b.held)) hidePed(b.held, true);
    }
    if (!b.back && !g_pee.on) b.back = true;
    if (b.back && g_now >= b.retryAt) {
        b.busy = true;
        if (!postJob(peeBackJob, nullptr)) b.busy = false;
    }
}
void peeStart() {
    g_pee = Pee{};
    g_pee.on = true;
    g_pee.ped = self();
    g_pee.until = g_now + kPeeRetryFor;
    g_pee.startAt = g_now;  // peeTick plays it (out of a vehicle first)
    const Ped me = g_pee.ped;
    const bool animal = g_morph.original.valid() && !g_morph.furry && me == g_morph.body;  // Animal Planet's body
    if ((animal || !isMan(me)) && !g_peeBody.busy && !g_peeBody.active && !g_morph.busy && !suitBusy()) {
        g_peeBody.busy = true;
        g_pee.swapping = postJob(peeSwapJob, nullptr);
        if (!g_pee.swapping) g_peeBody.busy = false;
    }
}
void peeEnd(const char* why) {
    g_pee.on = false;
    g_pee.swapping = false;
    if (g_peeBody.active) g_peeBody.back = true;  // peeBodyTick takes you back into the body you were
    if (exists(g_pee.ped)) {
        PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(g_pee.ped, FALSE);
        ENTITY::FREEZE_ENTITY_POSITION(g_pee.ped, FALSE);
    }
    char m[160];
    snprintf(m, sizeof m, "chaos: Take a Piss: %s (%d tr%s)", why, g_pee.tries, g_pee.tries == 1 ? "y" : "ies");
    logLine(m);
}
// Every frame, from the main tick.
void peeTick() {
    peeBodyTick();
    if (!g_pee.on) return;
    if (g_pee.swapping) {  // becoming a man first: held still until it's done
        peeBlock();
        if (g_peeBody.busy) return;
        g_pee.swapping = false;
        if (g_peeBody.active && self() == g_peeBody.man) g_pee.ped = self();
        else logLine("chaos: Take a Piss: no man to swap to: you go as you are");
        g_pee.startAt = g_now + 0.5;
        g_pee.until = g_now + kPeeRetryFor;
        return;
    }
    const Ped me = self();
    if (me != g_pee.ped || !exists(me) || PED::IS_PED_DEAD_OR_DYING(me, TRUE)) return peeEnd("you're not the one it was for any more");
    if (!g_pee.playing) {
        if (g_now > g_pee.until) return peeEnd("the game wouldn't play it in 60 s");
        if (g_now < g_pee.startAt) return;
        if (PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE)) {
            const Vehicle v = myVehicle();
            peeBlock();
            PAD::DISABLE_CONTROL_ACTION(0, joaat("INPUT_VEH_ACCELERATE"), TRUE);
            if (exists(v) && ENTITY::GET_ENTITY_SPEED(v) > 1.0f) {
                VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, ENTITY::GET_ENTITY_SPEED(v) * 0.85f, FALSE);
                VEHICLE::BRING_VEHICLE_TO_HALT(v, 1.5f, 2, FALSE, FALSE);
                return;
            }
            if (!g_pee.leaving) {
                TASK::TASK_LEAVE_ANY_VEHICLE(me, 0, 0);
                g_pee.leaving = true;
                g_pee.startAt = g_now + 6.0;  // still in after 6 s: told again
            } else if (g_now >= g_pee.startAt) {
                g_pee.leaving = false;
            }
            return;
        }
        if (g_pee.leaving) {  // just out: a moment to stand, then the scenario
            g_pee.leaving = false;
            g_pee.startAt = g_now + 0.6;
            peeBlock();
            return;
        }
        peeBlock();
        peePlay(me);
        return;
    }
    peeBlock();
    const bool in = PED::IS_PED_USING_SCENARIO_HASH(me, kPeeScenario) || PED::IS_PED_USING_ANY_SCENARIO(me, FALSE);
    if (in && !g_pee.seen) {
        g_pee.seen = true;
        g_pee.seenAt = g_now;
        logLine(g_pee.tries > 1 ? "chaos: Take a Piss: playing (after a wait: a cutscene?)" : "chaos: Take a Piss: playing");
    }
    if (g_pee.seen) {
        // v0.13.0: cut short before its time (a button), it's played again at once, as often as it takes
        if (!in && g_now - g_pee.seenAt < kPeeMs / 1000.0 - 1.5 && g_pee.replays < 40) {  // cut short: again
            ++g_pee.replays;
            const double seenAt = g_pee.seenAt;
            peePlay(me);
            g_pee.seen = true;  // its time keeps counting from the first start
            g_pee.seenAt = seenAt;
            if (g_pee.replays <= 3) logLine("chaos: Take a Piss: cut short: played again");
            return;
        }
        if (!in) return peeEnd("played through");
        if (g_now - g_pee.seenAt > kPeeMs / 1000.0 + 8.0) return peeEnd("still running long after its time: left to the game");
        return;
    }
    if (g_now - g_pee.playedAt > 3.0) {  // never started: the game wouldn't play it now (a cutscene); again in a moment
        g_pee.playing = false;
        g_pee.startAt = g_now + kPeeRetryEvery;
        if (g_pee.tries == 1) logLine("chaos: Take a Piss: the game didn't play it (a cutscene?): asking again every 2 s for 60 s");
    }
}
void peeStop() {
    if (!g_cancelling || !g_pee.on) return;  // the effect's time ran out: it still waits for its turn, or plays out
    const Ped me = g_pee.ped;
    if (g_pee.seen && exists(me) && PED::IS_PED_USING_ANY_SCENARIO(me, FALSE)) TASK::CLEAR_PED_TASKS(me, TRUE, FALSE);
    peeEnd("stopped");
}

namespace psize {
bool guardedRead(uint64_t a, float* m) {
    return chaos_pengvin_read(a, m, 64);
}
bool guardedWrite(uint64_t a, float v) {
    return chaos_pengvin_write(a, &v, sizeof(float));
}
uint64_t ptrAt(uint64_t a) {
    uint64_t v = 0;
    if (looks::readable(a, 8)) memcpy(&v, reinterpret_cast<const void*>(a), 8);
    return v > 0x10000 && (v >> 47) == 0 ? v : 0;
}
// `want` is size - 1. `own` gets the main matrix's value before the write. `lift`: metres added to the height of the
// matrices other than the ped's own.
bool set(uint64_t ped, float want, float* own = nullptr, float lift = 0.f) {
    float pm[16];
    if (!ped || !looks::readable(ped + 0x40, 64) || !guardedRead(ped + 0x40, pm)) return false;
    const uint64_t oa = ptrAt(ped + 0x28), ob = ptrAt(ped + 0x38);
    const uint64_t mats[4] = {ped + 0x40, oa ? oa + 0x160 : 0, oa ? oa + 0x1E0 : 0, ob ? ob + 0x50 : 0};
    bool wrote = false;
    for (int k = 0; k < 4; ++k) {
        float m[16];
        if (!mats[k] || !looks::readable(mats[k], 64) || !guardedRead(mats[k], m)) continue;
        const float w1 = m[7], w2 = m[11];
        if (!std::isfinite(w1) || !std::isfinite(w2) || std::fabs(w1) > 1.5f || std::fabs(w1 - w2) > 1e-5f) continue;
        if (std::fabs(m[12] - pm[12]) > 1.f || std::fabs(m[13] - pm[13]) > 1.f || std::fabs(m[14] - pm[14]) > 2.5f) continue;
        if (k == 0 && own) *own = w1;
        if (k > 0 && std::fabs(m[14] - (pm[14] + lift)) > 1e-4f) guardedWrite(mats[k] + 0x38, pm[14] + lift);
        if (std::fabs(w1 - want) < 1e-5f) continue;
        if (guardedWrite(mats[k] + 0x1C, want) && guardedWrite(mats[k] + 0x2C, want)) wrote = true;
    }
    return wrote;
}
bool scaleRows(uint64_t ped, float scale) {
    float m[16];
    if (!ped || !guardedRead(ped + 0x40, m)) return false;
    bool wrote = false;
    for (int r = 0; r < 3; ++r) {
        float* v = m + r * 4;
        const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (!std::isfinite(len) || len < 0.05f || len > 10.f) return false;  // not a matrix we know: leave it
        if (std::fabs(len - scale) < 1e-4f) continue;
        const float k = scale / len;
        for (int c = 0; c < 3; ++c)
            if (guardedWrite(ped + 0x40 + uint64_t(r * 16 + c * 4), v[c] * k)) wrote = true;
    }
    return wrote;
}
void anchor(uint64_t ped, const Ped& p, float hip, float scale) {
    float m[16];
    if (!ped || !guardedRead(ped + 0x40, m)) return;
    const float h = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(p, TRUE);
    if (!std::isfinite(h) || h < -1.f || h > 6.f) return;  // no ground under it the game knows: left alone
    const float target = (m[14] - h) + hip * scale;
    if (std::fabs(m[14] - target) > 0.01f) guardedWrite(ped + 0x40 + 0x38, target);
}
bool menyoo(uint64_t ped, float height) {
    float m[16];
    if (!ped || !guardedRead(ped + 0x40, m)) return false;
    const float upLen = std::sqrt(m[8] * m[8] + m[9] * m[9] + m[10] * m[10]);
    if (!std::isfinite(upLen) || upLen < 0.05f || upLen > 10.f) return false;  // not a matrix we know: leave it
    if (std::fabs(m[10] - height) < 1e-4f) return true;
    return guardedWrite(ped + 0x40 + 0x28, height);
}
}  // namespace psize
namespace pscale {
const uint8_t kSigComp[] = {0x89, 0xc8, 0x25, 0x00, 0x00, 0x3e, 0x00, 0x3d, 0x00, 0x00, 0x06, 0x00, 0x75, 0x3a, 0x81, 0xe1};
const uint8_t kSigSet[] = {0x56, 0x57, 0x48, 0x83, 0xec, 0x48, 0xc5, 0xf8, 0x29, 0x7c, 0x24, 0x30, 0xc5, 0xf8, 0x29, 0x74};
const uint8_t kSigClear[] = {0x56, 0x48, 0x83, 0xec, 0x30, 0xc5, 0xf8, 0x29, 0x74, 0x24, 0x20, 0x8b, 0x41, 0x10, 0xa8, 0x01};
constexpr uint64_t kComp = 0x4E726B0, kSet = 0x2968BA0, kClear = 0x2968D40;
int g_state = 0;  // 0 unchecked, 1 ready, -1 not this build or faulted
bool ok() {
    if (g_state == 0) {
        g_state = looks::check() && looks::same(kComp, kSigComp, sizeof kSigComp) && looks::same(kSet, kSigSet, sizeof kSigSet) &&
                          looks::same(kClear, kSigClear, sizeof kSigClear) ? 1 : -1;
        logLine(g_state > 0 ? "chaos: size: the game's ped scale routines found (Menyoo's way)"
                            : "chaos: size: the game's ped scale routines aren't where this build has them: the matrix write instead");
    }
    return g_state > 0;
}
uint64_t guardedComp(uint64_t ped) {
    uint64_t r = ~0ull;
    if (!sehGuard([&]() {
            const uint32_t id = *reinterpret_cast<const volatile uint32_t*>(ped + 0x9C);
            r = reinterpret_cast<uint64_t(MS_ABI*)(uint32_t)>(looks::g_base + kComp)(id);
        }))
        return ~0ull;
    return r;
}
int guardedSet(uint64_t comp, float scale) {
    return sehGuard([&]() { reinterpret_cast<void(MS_ABI*)(uint64_t, float, float)>(looks::g_base + kSet)(comp, scale, 0.f); }) ? 1 : 0;
}
int guardedClear(uint64_t comp) {
    return sehGuard([&]() { reinterpret_cast<void(MS_ABI*)(uint64_t, float)>(looks::g_base + kClear)(comp, 0.f); }) ? 1 : 0;
}
void fault(const char* what) {
    g_state = -1;
    char m[120];
    snprintf(m, sizeof m, "chaos: size: the game's ped scale routine faulted (%s): switched off, the matrix write instead", what);
    logLine(m);
}
// true if done the game's way; false: use the fallback
bool set(uint64_t ped, float scale) {
    if (!ped || !ok()) return false;
    const uint64_t c = guardedComp(ped);
    if (c == ~0ull) { fault("finding the component"); return false; }
    if (!c) return true;  // no scale component (yet): nothing to do this frame
    if (!guardedSet(c, scale)) { fault("set"); return false; }
    return true;
}
bool clear(uint64_t ped) {
    if (!ped || !ok()) return false;
    const uint64_t c = guardedComp(ped);
    if (c == ~0ull) { fault("finding the component"); return false; }
    if (!c) return true;
    if (!guardedClear(c)) { fault("clear"); return false; }
    return true;
}
}  // namespace pscale
constexpr bool g_sizeMenyoo = true;  // v0.11.3: Menyoo's only (the Kerosene method stays below, unused)  // Menyoo (matrix rows) or Kerosene (w slots + feet fix)
struct Size {
    bool on = false;
    Ped ped;
    float want = 0.f, own = 0.f;
    bool haveOwn = false;
    float hip = -1.f;      // the ped's height above the ground before it changed (-1: not read yet)
    bool lift = true;      // the feet fix; off if it moves the ped
    int drift = 0;         // frames in a row it drifted
} g_size;
bool sizeOk() { return looks::check() && !looks::g_faulted && exists(self()); }
void sizeStart(float scale) {
    g_size = Size{};
    g_size.on = true;
    g_size.ped = self();
    g_size.want = scale - 1.f;
}
void sizeTick(double) {
    if (!g_size.on || self() != g_size.ped || !exists(g_size.ped)) return;
    const uint64_t ped = looks::guardedResolve(g_size.ped.a, g_size.ped.b);
    if (!ped) return;
    if (g_sizeMenyoo) {  // v0.14.8: before the steady checks, which only the old way uses
        if (!pscale::set(ped, 1.f + g_size.want)) psize::menyoo(ped, 1.f + g_size.want);
        return;
    }
    const Ped me = g_size.ped;
    const bool onFoot = !PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE);
    const bool steady = onFoot && !PED::IS_PED_JUMPING(me) && !PED::IS_PED_FALLING(me) && !PED::IS_PED_CLIMBING(me) && !PED::IS_PED_RAGDOLL(me);
    if (g_size.hip < 0.f) {  // first frame: before anything is written
        const float h = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(me, TRUE);
        g_size.hip = steady && std::isfinite(h) && h > 0.6f && h < 1.4f ? h : 1.0f;
    }
    if (g_sizeMenyoo) {
        if (!pscale::set(ped, 1.f + g_size.want)) psize::menyoo(ped, 1.f + g_size.want);
        return;
    }
    if (false) {
        const float scale = 1.f + g_size.want;
        psize::scaleRows(ped, scale);
        if (g_size.lift && steady) {
            psize::anchor(ped, me, g_size.hip, scale);
            // safety: standing still, it should be hip x scale up; much more than that for a while and the lift is off
            const float h = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(me, TRUE);
            g_size.drift = std::isfinite(h) && h > g_size.hip * scale + 1.0f ? g_size.drift + 1 : 0;
            if (g_size.drift > 30) {
                g_size.lift = false;
                char m[140];
                snprintf(m, sizeof m, "chaos: size: the feet lift kept you %.2f m up (want %.2f): switched off", h, g_size.hip * scale);
                logLine(m);
            }
        }
        return;
    }
    if (g_size.lift && steady) {
        const float h = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(me, TRUE);
        g_size.drift = std::isfinite(h) && std::fabs(h - g_size.hip) > 0.5f ? g_size.drift + 1 : 0;
        if (g_size.drift > 3) {
            g_size.lift = false;
            char m[120];
            snprintf(m, sizeof m, "chaos: size: the feet fix moved you (%.2f m above the ground, was %.2f): switched off", h, g_size.hip);
            logLine(m);
        }
    }
    const float lift = g_size.lift && onFoot ? g_size.want * g_size.hip : 0.f;
    float own = 0.f;
    psize::set(ped, g_size.want, g_size.haveOwn ? nullptr : &own, lift);
    if (!g_size.haveOwn) {
        g_size.own = std::fabs(own) <= 0.3f ? own : 0.f;  // the character's own (Lucia's is 0.942 - 1)
        g_size.haveOwn = true;
    }
}
void sizeBackLater(const Ped& p);
void sizeStop() {
    if (g_size.on && exists(g_size.ped)) {
        const uint64_t ped = looks::guardedResolve(g_size.ped.a, g_size.ped.b);
        if (ped && g_sizeMenyoo && !pscale::clear(ped)) psize::menyoo(ped, 1.f);
        else if (ped && !g_sizeMenyoo) psize::set(ped, g_size.own);
        if (ped && g_sizeMenyoo && pscale::ok()) {
            g_size.on = false;
            sizeBackLater(g_size.ped);
        }
    }
    g_size.on = false;
}

struct Sized { Ped p; float own = 0.f; bool haveOwn = false; float hip = -1.f; bool lift = true; int drift = 0; };
struct Crowd { bool on = false; float want = 0.f; std::vector<Sized> peds; double next = 0; } g_crowd;
void crowdStart(float scale) {
    g_crowd = Crowd{};
    g_crowd.on = true;
    g_crowd.want = scale - 1.f;
}
void crowdTick(double) {
    if (!g_crowd.on) return;
    if (g_now >= g_crowd.next) {
        g_crowd.next = g_now + 0.5;
        g_crowd.peds.erase(std::remove_if(g_crowd.peds.begin(), g_crowd.peds.end(), [](const Sized& x) { return !exists(x.p); }),
                           g_crowd.peds.end());
        const Vector3 here = coords(self());
        g_crowd.peds.erase(std::remove_if(g_crowd.peds.begin(), g_crowd.peds.end(), [&here](const Sized& x) {
                               if (x.p == self() || dist(coords(x.p), here) <= 90.f) return false;
                               const uint64_t ped = looks::guardedResolve(x.p.a, x.p.b);
                               if (ped && x.haveOwn) {
                                   if (g_sizeMenyoo && pscale::ok()) sizeBackLater(x.p);
                                   else if (g_sizeMenyoo) psize::menyoo(ped, 1.f);
                                   else psize::set(ped, x.own);
                               }
                               return true;
                           }),
                           g_crowd.peds.end());
        std::vector<Ped> list{self()};
        for (const Ped& p : nearbyPeds(70.f, 40)) list.push_back(p);
        for (const Ped& p : list) {
            if (g_crowd.peds.size() >= 41) break;
            if (!exists(p)) continue;
            if (std::none_of(g_crowd.peds.begin(), g_crowd.peds.end(), [&p](const Sized& x) { return x.p == p; })) g_crowd.peds.push_back({p});
        }
    }
    for (Sized& x : g_crowd.peds) {
        if (!exists(x.p)) continue;
        const uint64_t ped = looks::guardedResolve(x.p.a, x.p.b);
        if (!ped) continue;
        // v0.14.8: the game's scale routine first: the steady checks below are only for the old way, and asked for up to
        // 41 people they were about 250 game calls a frame for nothing.
        if (g_sizeMenyoo) {
            if (!pscale::set(ped, 1.f + g_crowd.want)) psize::menyoo(ped, 1.f + g_crowd.want);
            x.haveOwn = true;
            continue;
        }
        const bool onFoot = !PED::IS_PED_IN_ANY_VEHICLE(x.p, FALSE, FALSE, FALSE);
        const bool steady = onFoot && !PED::IS_PED_JUMPING(x.p) && !PED::IS_PED_FALLING(x.p) && !PED::IS_PED_CLIMBING(x.p) &&
                            !PED::IS_PED_RAGDOLL(x.p) && ENTITY::GET_ENTITY_HEALTH(x.p) > 20;
        if (false) {
            if (x.hip < 0.f) {
                if (!steady) continue;  // its hip height read standing, before anything is written
                const float h = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(x.p, TRUE);
                x.hip = std::isfinite(h) && h > 0.3f && h < 1.6f ? h : 1.0f;
            }
            psize::scaleRows(ped, 1.f + g_crowd.want);
            if (x.lift && steady) psize::anchor(ped, x.p, x.hip, 1.f + g_crowd.want);
            x.haveOwn = true;
            continue;
        }
        if (x.hip < 0.f) {
            if (!steady) continue;  // read standing, before anything is written
            const float h = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(x.p, TRUE);
            x.hip = std::isfinite(h) && h > 0.3f && h < 1.6f ? h : 1.0f;
        } else if (x.lift && steady) {
            const float h = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(x.p, TRUE);
            x.drift = std::isfinite(h) && std::fabs(h - x.hip) > 0.5f ? x.drift + 1 : 0;
            if (x.drift > 3) x.lift = false;
        }
        float own = 0.f;
        psize::set(ped, g_crowd.want, x.haveOwn ? nullptr : &own, x.lift && onFoot ? g_crowd.want * x.hip : 0.f);
        if (!x.haveOwn) {
            x.own = std::fabs(own) <= 0.3f ? own : 0.f;
            x.haveOwn = true;
        }
    }
}
void crowdStop() {
    int back = 0;
    for (const Sized& x : g_crowd.peds) {
        if (!x.haveOwn || !exists(x.p)) continue;
        const uint64_t ped = looks::guardedResolve(x.p.a, x.p.b);
        if (ped && (g_sizeMenyoo ? pscale::clear(ped) || psize::menyoo(ped, 1.f) || true : psize::set(ped, x.own))) ++back;
    }
    char m[120];
    snprintf(m, sizeof m, "chaos: crowd size: %d peds sized, %d put back", int(g_crowd.peds.size()), back);
    logLine(m);
    std::vector<Ped> sized;
    for (const Sized& x : g_crowd.peds)
        if (x.haveOwn && exists(x.p)) sized.push_back(x.p);
    g_crowd = Crowd{};
    if (g_sizeMenyoo && pscale::ok())  // v0.13.0: held at 1 for 2 s, as for you (a head left small)
        for (const Ped& q : sized) sizeBackLater(q);
}

struct SizeBack { Ped p; double until; };
std::vector<SizeBack> g_sizeBack;
void sizeBackLater(const Ped& p) {
    for (SizeBack& b : g_sizeBack)
        if (b.p == p) { b.until = g_now + 2.0; return; }
    g_sizeBack.push_back({p, g_now + 2.0});
}
void sizeAfterTick() {
    for (size_t i = 0; i < g_sizeBack.size();) {
        SizeBack& b = g_sizeBack[i];
        const bool sizing = (g_size.on && g_size.ped == b.p) ||
                            (g_crowd.on && std::any_of(g_crowd.peds.begin(), g_crowd.peds.end(), [&b](const Sized& x) { return x.p == b.p; }));
        const uint64_t ped = exists(b.p) && !sizing ? looks::guardedResolve(b.p.a, b.p.b) : 0;
        if (ped && g_now < b.until) {
            pscale::set(ped, 1.f);
            ++i;
            continue;
        }
        if (ped) pscale::clear(ped);
        g_sizeBack[i] = g_sizeBack.back();
        g_sizeBack.pop_back();
    }
}
// ---- Teleports: the landing job behind chaos.teleport (v0.14.2; the places and the fakes are Lua files now, in
// effects\Chaos VI\). Kerosene's way to land (teleport.cpp findGround): you (and the vehicle you're in) held frozen at
// 40, 140, 8, 280, 450, 650 and 850 m over the spot in turn (a height hint 30 m over it first), collision asked for
// there and at 20 m, and the game's ground height (GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD from 1000 m) asked every
// frame, 10 s at most; then held just over it until the answer stays put 0.2 s and collision around you is loaded
// (0.6 s at least, 1.5 s at most). A ped's origin goes 1 m over the ground, a vehicle's its model's base height + 0.3 m.
// A given height that's trusted (a saved spot: z where you stood, feet 1 m lower) wins over found ground more than 3 m
// off it, or none (a roof, the top of a dam). No ground in 10 s and no trusted height: back where you were.
// Exact: put at the spot as given (the way back of a fake), held until collision there is loaded (1.5 s at most).
// Worker fiber.
enum TpMode { TP_GROUND = 0, TP_HINT = 1, TP_EXACT = 2 };
struct TpTarget { std::string name; float x = 0, y = 0, z = 0, heading = -1.f; int mode = TP_GROUND; };
TpTarget g_tpTarget;
bool g_tpBusy = false;
bool groundBelow(Vector3 at, float* z) {
    alignas(16) float found[4] = {}, normal[4] = {};
    if (!MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(at, reinterpret_cast<Any>(found), reinterpret_cast<Any>(normal))) return false;
    *z = found[0];
    return std::isfinite(*z) != 0;
}
float groundLift(const Entity& e) {
    return ENTITY::IS_ENTITY_A_VEHICLE(e) ? modelBase(vh::invoke<uint64_t>(kGetEntityModel, e)) + 0.3f : 1.0f;
}
void tpExact(const Entity& e, Vector3 at, float heading) {
    ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
    const double t = g_now;
    while (exists(e) && g_now - t < 1.5) {
        STREAMING::REQUEST_COLLISION_AT_COORD(at);
        ENTITY::SET_ENTITY_COORDS(e, at, FALSE, FALSE, FALSE, FALSE, -1.0f);
        if (heading >= 0.f) ENTITY::SET_ENTITY_HEADING(e, heading);
        if (g_now - t > 0.2 && ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(e)) break;
        WAIT(0);
    }
}
void KEROSENE_CALL tpJob(void*) {
    struct Done { ~Done() { g_tpBusy = false; } } done;
    const TpTarget t = g_tpTarget;
    const char* name = t.name.empty() ? "a spot" : t.name.c_str();
    const Entity e = inVehicle() ? Entity(myVehicle()) : Entity(self());
    if (!exists(e)) return;
    char m[200];
    if (t.mode == TP_EXACT) {
        tpExact(e, vec(t.x, t.y, t.z), t.heading);
        if (exists(e)) {
            ENTITY::FREEZE_ENTITY_POSITION(e, FALSE);
            ENTITY::SET_ENTITY_VELOCITY(e, vec(0.f, 0.f, 0.f));
        }
        snprintf(m, sizeof m, "chaos: Teleport: %s, exactly (%.1f, %.1f, %.1f)", name, t.x, t.y, t.z);
        logLine(m);
        return;
    }
    const float x = t.x, y = t.y;
    const float lift = groundLift(e);
    const Vector3 from = coords(e);
    struct Step { float h; double secs; };
    std::vector<Step> steps = {{40.f, 1.4}, {140.f, 0.7}, {8.f, 0.7}, {280.f, 0.6}, {450.f, 0.6}, {650.f, 0.6}, {850.f, 0.6}};
    const bool hint = t.z > 1.f;
    const bool trusted = hint && t.mode == TP_GROUND;
    if (hint) steps.insert(steps.begin(), Step{t.z + 30.f, 0.7});
    auto groundAt = [x, y](float* z) { return groundBelow(vec(x, y, 1000.f), z); };
    ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
    float ground = 0.f;
    bool found = false;
    const double start = g_now;
    while (!found && g_now - start < 10.0) {
        for (const Step& st : steps) {
            const double stepStart = g_now;
            while (g_now - stepStart < st.secs && g_now - start < 10.0) {
                if (!exists(e)) return;
                STREAMING::REQUEST_COLLISION_AT_COORD(vec(x, y, st.h));
                if (st.h > 60.f) STREAMING::REQUEST_COLLISION_AT_COORD(vec(x, y, 20.f));
                ENTITY::SET_ENTITY_COORDS(e, vec(x, y, st.h), FALSE, FALSE, FALSE, FALSE, -1.0f);
                if (groundAt(&ground)) { found = true; break; }
                WAIT(0);
            }
            if (found || g_now - start >= 10.0) break;
        }
    }
    if (found) {  // settle: more detail can stream in (a hilltop, a roof)
        double sameSince = g_now;
        const double settle = g_now;
        while (exists(e)) {
            ENTITY::SET_ENTITY_COORDS(e, vec(x, y, ground + lift), FALSE, FALSE, FALSE, FALSE, -1.0f);
            STREAMING::REQUEST_COLLISION_AT_COORD(vec(x, y, ground));
            float again;
            if (groundAt(&again) && std::fabs(again - ground) > 0.3f) { ground = again; sameSince = g_now; }
            const bool loaded = ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(e) != FALSE;
            if (g_now - sameSince >= 0.2 && (loaded || g_now - settle >= 0.6)) break;
            if (g_now - settle >= 1.5) break;
            WAIT(0);
        }
    }
    if (!exists(e)) return;
    if (trusted && (!found || std::fabs(ground - (t.z - 1.f)) > 3.f)) {  // a roof or the dam's top: where you stood
        ground = t.z - 1.f;
        found = true;
    }
    if (found) {
        const float z = ground + lift;
        ENTITY::SET_ENTITY_COORDS(e, vec(x, y, z), FALSE, FALSE, FALSE, FALSE, -1.0f);
        if (t.heading >= 0.f) ENTITY::SET_ENTITY_HEADING(e, t.heading);
        snprintf(m, sizeof m, "chaos: Teleport: %s (%.1f, %.1f, %.1f)", name, x, y, z);
        if (!t.name.empty()) notify(t.name.c_str());
    } else {
        ENTITY::SET_ENTITY_COORDS(e, from, FALSE, FALSE, FALSE, FALSE, -1.0f);
        snprintf(m, sizeof m, "chaos: Teleport: no ground found at %s (%.1f, %.1f) in 10 s: back where you were", name, x, y);
    }
    logLine(m);
    WAIT(0);
    ENTITY::FREEZE_ENTITY_POSITION(e, FALSE);
    ENTITY::SET_ENTITY_VELOCITY(e, vec(0.f, 0.f, 0.f));
}
int g_luaScriptCam = 0;  // handle of active Lua script camera so inCutscene() won't confuse it with a cutscene
bool inCutscene() {
    if (CAM::IS_INTERPOLATING_TO_SCRIPT_CAMS() || CAM::IS_INTERPOLATING_FROM_SCRIPT_CAMS()) return true;
    if (STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS()) return true;
    if (g_luaScriptCam != 0) {
        return !CAM::IS_CAM_RENDERING(g_luaScriptCam) && !CAM::IS_GAMEPLAY_CAM_RENDERING() && !CAM::IS_CINEMATIC_CAM_RENDERING();
    }
    if (!CAM::IS_GAMEPLAY_CAM_RENDERING() && !CAM::IS_CINEMATIC_CAM_RENDERING()) return true;
    return false;
}
bool tpOk() { return !g_tpBusy && exists(self()) && !PED::IS_PED_DEAD_OR_DYING(self(), TRUE) && !inCutscene(); }
bool tpBegin(const TpTarget& t) {
    if (!tpOk()) return false;
    g_tpTarget = t;
    g_tpBusy = true;
    if (!postJob(tpJob, nullptr)) { g_tpBusy = false; return false; }
    return true;
}
int effectIndex(const char* name);
std::vector<std::pair<int, int>> g_reveal;  // {effect to show, the effect whose line it replaces}: chaos.reveal (onTick)
extern int g_cleanGen;
bool g_crashBusy = false;
void crashSlow(double secs, DWORD frameMs) {  // the game runs at about 1000 / frameMs fps for secs (real time)
    const ULONGLONG end = GetTickCount64() + ULONGLONG(secs * 1000.0);
    while (GetTickCount64() < end) {
        Sleep(frameMs);
        WAIT(0);
    }
}
void crashPlay(double secs) {  // the game runs freely for secs
    const ULONGLONG end = GetTickCount64() + ULONGLONG(secs * 1000.0);
    while (GetTickCount64() < end) WAIT(0);
}
void KEROSENE_CALL crashJob(void*) {
    struct Done { ~Done() { g_crashBusy = false; } } done;
    const int mode = rnd() % 9;
    static const char* const kModes[] = {"one freeze", "freeze, play, freeze", "10 fps, then a freeze", "a stutter, then a freeze",
                                         "slower and slower", "one long freeze", "three strikes", "a slideshow", "a freeze, then it limps back"};
    char m[80];
    snprintf(m, sizeof m, "chaos: Fake Crash: %s", kModes[mode]);
    logLine(m);
    switch (mode) {
    case 0: Sleep(2000 + DWORD(rnd() % 2000)); break;
    case 1:
        Sleep(900 + DWORD(rnd() % 600));
        crashPlay(0.3 + frand(0.f, 0.5f));
        Sleep(1800 + DWORD(rnd() % 1500));
        break;
    case 2:
        crashSlow(1.5 + frand(0.f, 1.f), 100);
        Sleep(4000 + DWORD(rnd() % 2000));
        break;
    case 3:
        for (int i = 6 + rnd() % 5; i > 0; --i) {
            Sleep(150 + DWORD(rnd() % 300));
            crashPlay(0.1 + frand(0.f, 0.25f));
        }
        Sleep(1500 + DWORD(rnd() % 1000));
        break;
    case 4:
        crashSlow(1.0, 100);
        crashSlow(1.0, 200);
        crashSlow(1.0, 500);
        Sleep(1500 + DWORD(rnd() % 1500));
        break;
    case 5: Sleep(5000 + DWORD(rnd() % 3000)); break;
    case 6:
        for (int i = 0; i < 2; ++i) {
            Sleep(700 + DWORD(rnd() % 500));
            crashPlay(0.4 + frand(0.f, 0.6f));
        }
        Sleep(3000 + DWORD(rnd() % 1500));
        break;
    case 7: crashSlow(3.0 + frand(0.f, 1.f), 330); break;
    default:
        Sleep(2000 + DWORD(rnd() % 1500));
        crashSlow(1.5 + frand(0.f, 1.f), 100);
        break;
    }
}
void fakeCrash() {
    if (g_crashBusy) return;  // v0.14.7: it's still going: this one is the same one
    g_crashBusy = true;
    if (!postJob(crashJob, nullptr)) g_crashBusy = false;
}

bool giveRandomGun(const Ped& p);  // below, with the inventory give
constexpr int kHostileHealthMul = 10;
Hash copSide() { static const Hash h = joaat("COP"); return h; }
constexpr int kRagdollBlock = 0x3FFFF & ~(1 << 12);
constexpr int kToughProofs = 4 | 8;
void toughApply(const Ped& p) {
    PED::SET_PED_CAN_RAGDOLL(p, FALSE);
    PED::SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT(p, FALSE);
    PED::SET_RAGDOLL_BLOCKING_FLAGS(p, kRagdollBlock);
    ENTITY::SET_ENTITY_PROOFS(p, kToughProofs, FALSE);
    PED::_SET_PED_HEADSHOT_DAMAGE_MULTIPLIER(p, 1.0f);
}
void toughTick() {}
bool isGuard(const Entity&) { return false; }
void guardTick() {}
void drawGuardTags() {}
void dismissGuards() {}

// ---- A beep (v0.10.11): the NativeDB names no frontend sound natives, so a short tone is played through Windows
// (PlaySound from memory, async). OBS's desktop audio picks it up like the game's. The tones are made once.
struct Tone { std::vector<uint8_t> wav; };
const uint8_t* toneWav(int hz) {
    static std::unordered_map<int, Tone> made;
    Tone& t = made[hz];
    if (t.wav.empty()) {
        constexpr int kRate = 22050, kMs = 110;
        const int n = kRate * kMs / 1000;
        auto put32 = [&t](uint32_t v) { for (int i = 0; i < 4; ++i) t.wav.push_back(uint8_t(v >> (8 * i))); };
        auto put16 = [&t](uint16_t v) { t.wav.push_back(uint8_t(v)); t.wav.push_back(uint8_t(v >> 8)); };
        const char* riff = "RIFF";
        t.wav.insert(t.wav.end(), riff, riff + 4);
        put32(uint32_t(36 + n));
        const char* hdr = "WAVEfmt ";
        t.wav.insert(t.wav.end(), hdr, hdr + 8);
        put32(16); put16(1); put16(1); put32(kRate); put32(kRate); put16(1); put16(8);
        const char* data = "data";
        t.wav.insert(t.wav.end(), data, data + 4);
        put32(uint32_t(n));
        for (int i = 0; i < n; ++i) {
            const float env = std::min(1.f, std::min(i, n - i) / 200.f);  // no clicks at the ends
            const float s = (std::fmod(float(i) * float(hz) / float(kRate), 1.f) < 0.5f ? 1.f : -1.f) * 0.35f * env;
            t.wav.push_back(uint8_t(128 + int(s * 127.f)));
        }
    }
    return t.wav.data();
}
void beep(int hz) {
    const uint8_t* wav = toneWav(hz);
    uint32_t riffSize = 0;
    memcpy(&riffSize, wav + 4, 4);
    cvi_audio_play_wav_mem(wav, size_t(riffSize) + 8, 0.7f);
}

// ---- Detonate Current Vehicle (v0.10.11, was the timed Vehicle Bomb): 5 s, beeping faster and faster, hazard lights
// on, a countdown on screen, then it blows. Instant in the list; the fuse runs on its own (Clean Up Chaos defuses it).
struct Bomb { Vehicle v; double at = 0, nextBeep = 0; bool on = false; } g_bomb;
void bombStart() {
    if (inCutscene()) return;
    const Vehicle v = myVehicle();
    if (!exists(v)) return;
    const bool owned = ENTITY::IS_ENTITY_A_MISSION_ENTITY(v) && std::find(g_swapMade.begin(), g_swapMade.end(), v) == g_swapMade.end();
    if (owned && seatIn(self(), v) != -1) return;
    g_bomb.v = v;
    g_bomb.at = g_now + 5.0;
    g_bomb.nextBeep = g_now;
    g_bomb.on = true;
    VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(v, FALSE, TRUE);
    VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(v, TRUE, TRUE);
}
void bombTick() {
    if (!g_bomb.on) return;
    const Vehicle v = g_bomb.v;
    if (!exists(v) || ENTITY::IS_ENTITY_DEAD(v)) { g_bomb.on = false; return; }
    const double left = g_bomb.at - g_now;
    if (left <= 0) {
        VEHICLE::EXPLODE_VEHICLE(v, TRUE, FALSE, Entity{});
        g_bomb.on = false;
        logLine("chaos: Detonate Current Vehicle: boom");
        return;
    }
    if (g_now >= g_bomb.nextBeep) {
        beep(left < 1.5 ? 1760 : 1320);
        g_bomb.nextBeep = g_now + (left > 3.0 ? 1.0 : left > 1.5 ? 0.5 : 0.18);
    }
    char t[48];
    snprintf(t, sizeof t, "DETONATING IN %d", int(std::ceil(left)));
    drawText(t, 0.5f, 0.12f, 0.045f, std::fmod(left, 0.5) < 0.25 ? 0xFF3030FFu : 0xFFFFFFFFu, 1);
}

// ---- Random Upgrades (v0.10.11): every vehicle near you, yours too, gets a random version from its model's own kits
// (Kerosene's vehicle presets: tuned, lifted, police, taxi, liveries... what the game's shops and traffic use), through
// _APPLY_VEHICLE_PRESET_BY_HASH, the same call Replace Vehicle uses. The game's own "fit this part" natives change
// nothing from a plugin (Kerosene vehmods.cpp), so a whole preset is what can be put on.
uint32_t randomPreset(const CarModel& c) {
    int total = 0;
    for (int k = 0; k < c.kits; ++k) total += kCarKits[c.kit + k].presets;
    if (!total) return 0;
    int r = rnd() % total;
    for (int k = 0; k < c.kits; ++k) {
        const CarKit& kit = kCarKits[c.kit + k];
        if (r < kit.presets) return kCarPresets[kit.preset + r];
        r -= kit.presets;
    }
    return 0;
}

constexpr uint64_t kPartSlot = 0xAC7E989CA0303B7Aull, kFitPart = 0xF8D9720AB9633C40ull;
namespace vparts {
constexpr uint64_t kVehResolveRva = 0x00D35050, kEntResolveRva = 0x007BA630, kSlotPartsRva = 0x03817190, kListFreeRva = 0x04D9C130;
constexpr uint64_t kModCompRva = 0x04E681D0, kModCompC1ERva = 0x04E68150, kPartGetRva = 0x01244DC0, kAddPartRva = 0x03D1E560;
constexpr uint64_t kCatalogRva = 0x0AB83EB8, kItemDbRva = 0x0AB83EC0;
const uint8_t kAddPartSig[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53,
                               0x48, 0x81, 0xEC, 0x58, 0x04, 0x00, 0x00, 0x48, 0x89, 0xCE};
struct GameList { uint32_t capacity, count; uint64_t data, spare[2]; };
using ResolveFn = uint64_t(MS_ABI*)(const void*);
using CompFn = uint64_t(MS_ABI*)(uint32_t);
using PartGetFn = void(MS_ABI*)(uint32_t*, uint32_t, uint32_t);
using SlotPartsFn = void(MS_ABI*)(uint32_t, uint32_t, GameList*);
using ListFreeFn = void(MS_ABI*)(uint64_t);
using AddPartFn = void(MS_ABI*)(uint64_t, uint64_t, uint32_t, uint8_t);
int g_ok = 0, g_addOk = 0;  // 0 unchecked, 1 usable, -1 not (off build, or a fault: never again this session)
bool ptr(uint64_t p) { return p >= 0x10000ull && (p >> 47) == 0; }
bool executable(uint64_t rva) {
    return chaos_pengvin_is_readable(looks::g_base + rva, 16);
}
bool ok() {
    if (!g_ok) {
        g_ok = looks::check() ? 1 : -1;
        for (uint64_t r : {kVehResolveRva, kEntResolveRva, kSlotPartsRva, kListFreeRva, kModCompRva, kModCompC1ERva, kPartGetRva})
            if (g_ok > 0 && !executable(r)) g_ok = -1;
    }
    return g_ok > 0;
}
bool addOk() {
    if (!g_addOk) g_addOk = ok() && looks::same(kAddPartRva, kAddPartSig, sizeof kAddPartSig) ? 1 : -1;
    return g_addOk > 0;
}
void off(const char* what) {
    g_ok = -1;
    char m[160];
    snprintf(m, sizeof m, "chaos: the game's %s faulted: Lifted Traffic switched off for this session", what);
    logLine(m);
}
uint64_t guardedResolve(uint64_t rva, uint64_t a, uint64_t b) {
    alignas(16) uint64_t guid[2] = {a, b};
    uint64_t r = 0;
    if (!sehGuard([&]() { r = reinterpret_cast<ResolveFn>(looks::g_base + rva)(guid); })) return 0;
    return r;
}
uint64_t guardedComp(uint64_t rva, uint32_t ecs) {
    uint64_t r = 0;
    if (!sehGuard([&]() { r = reinterpret_cast<CompFn>(looks::g_base + rva)(ecs); })) return 0;
    return r;
}
int guardedGet(uint32_t ecs, uint32_t slot, uint32_t* out) {
    *out = 0;
    return sehGuard([&]() { reinterpret_cast<PartGetFn>(looks::g_base + kPartGetRva)(out, ecs, slot); }) ? 1 : -1;
}
int guardedParts(uint32_t ecs, uint32_t slot, uint32_t* out, int cap) {
    GameList l = {};
    int res = -1;
    if (!sehGuard([&]() {
            reinterpret_cast<SlotPartsFn>(looks::g_base + kSlotPartsRva)(ecs, slot, &l);
            int n = 0;
            if (l.count && ptr(l.data)) {
                n = int(l.count < uint32_t(cap) ? l.count : uint32_t(cap));
                for (int i = 0; i < n; ++i) out[i] = reinterpret_cast<const uint32_t*>(l.data)[i];
            }
            if (l.data) reinterpret_cast<ListFreeFn>(looks::g_base + kListFreeRva)(l.data);
            res = n;
        }))
        return -1;
    return res;
}
int guardedAdd(uint64_t comp, uint64_t def) {
    return sehGuard([&]() { reinterpret_cast<AddPartFn>(looks::g_base + kAddPartRva)(comp, def, 0, 1); }) ? 1 : -1;
}
bool guardedFind(const uint32_t* hashes, int n, uint64_t* out) {
    bool res = false;
    if (!sehGuard([&]() {
            const uint64_t cat = *reinterpret_cast<const uint64_t*>(looks::g_base + kCatalogRva);
            const uint64_t db = *reinterpret_cast<const uint64_t*>(looks::g_base + kItemDbRva);
            if (!ptr(cat) || !ptr(db)) return;
            const uint32_t count = *reinterpret_cast<const uint32_t*>(cat + 0x14);
            const uint64_t offsetsAt = *reinterpret_cast<const uint64_t*>(cat + 0x18);
            if (count == 0 || count > 262144 || !ptr(offsetsAt)) return;
            const uint32_t* offsets = reinterpret_cast<const uint32_t*>(offsetsAt);
            for (uint32_t i = 0; i < count; ++i) {
                const uint32_t o = offsets[i];
                if (!o) continue;
                const uint8_t* e = reinterpret_cast<const uint8_t*>(db + o);
                if (e[0x19] != 1) continue;
                const uint32_t h = *reinterpret_cast<const uint32_t*>(e + 0x20);
                for (int k = 0; k < n; ++k)
                    if (h == hashes[k] && !out[k]) out[k] = db + o;
            }
            res = true;
        }))
        return false;
    return res;
}
// The item definition of a part (catalog walk; remembered).
uint64_t defOf(uint32_t item) {
    static std::unordered_map<uint32_t, uint64_t> known;
    const auto it = known.find(item);
    if (it != known.end()) return it->second;
    uint64_t d = 0;
    if (!ok() || !guardedFind(&item, 1, &d)) d = 0;
    known[item] = d;
    return d;
}
struct Car { uint32_t ecs = 0; uint64_t comp = 0, compC1E = 0; };
bool carOf(const Vehicle& v, Car* c) {
    *c = Car{};
    if (!ok() || !exists(v)) return false;
    uint64_t at = guardedResolve(kVehResolveRva, v.a, v.b);
    if (!at) at = guardedResolve(kEntResolveRva, v.a, v.b);
    if (at && looks::readable(at + 0x9C, 4)) memcpy(&c->ecs, reinterpret_cast<const void*>(at + 0x9C), 4);
    if (!c->ecs) return false;
    c->comp = guardedComp(kModCompRva, c->ecs);
    c->compC1E = guardedComp(kModCompC1ERva, c->ecs);
    return c->comp != 0;
}
// The item in a slot now: 0 none, -1 unreadable.
int64_t itemIn(const Car& c, uint32_t slot) {
    uint32_t item = 0;
    if (!c.comp) return -1;
    if (guardedGet(c.ecs, slot, &item) < 0) { off("slot reader"); return -1; }
    return item;
}
bool lists(const Car& c, uint32_t slot, uint32_t item) {
    uint32_t buf[512];
    const int n = guardedParts(c.ecs, slot, buf, 512);
    if (n < 0) { off("part list"); return false; }
    return std::find(buf, buf + n, item) != buf + n;
}
// `item` into `slot` (0: the slot emptied): the old part off, the new one on by the shop's fit if the car lists it, else
// by the game's add. Returns how it went on: "fit", "add", "off", or null.
const char* put(const Vehicle& v, const Car& c, uint32_t slot, uint32_t item, int64_t cur) {
    if (cur > 0) vh::invoke<void>(kRemovePart, v, uint64_t(cur));
    if (!item) return "off";
    if (lists(c, slot, item)) {
        vh::invoke<void>(kFitPart, v, uint64_t(item), uint64_t(0));
        return "fit";
    }
    if (!ok() || !addOk() || !c.compC1E) return nullptr;
    const uint64_t d = defOf(item);
    if (!d) return nullptr;
    if (guardedAdd(c.compC1E, d) < 0) {
        g_addOk = -1;
        logLine("chaos: the game's add-part routine faulted: switched off for this session");
        return nullptr;
    }
    return "add";
}
}  // namespace vparts

struct Upgrade { bool on = false, busy = false; std::vector<Vehicle> done; double next = 0; int cars = 0; } g_upg;
// Applies one of the vehicle's own game-authored shop/traffic presets atomically via _APPLY_VEHICLE_PRESET_BY_HASH
// rather than stripping and refitting dozens of raw mod slots across frames (which can leave null drawables mid-render).
int upgradeCar(const Vehicle& v) {
    if (!exists(v) || ENTITY::IS_ENTITY_DEAD(v) || !nativeExists(kApplyPreset)) return 0;
    const bool owned = ENTITY::IS_ENTITY_A_MISSION_ENTITY(v) && std::find(g_swapMade.begin(), g_swapMade.end(), v) == g_swapMade.end();
    const CarModel* c = carByKey(vh::invoke<uint64_t>(kGetEntityModel, v));
    const uint32_t preset = c ? randomPreset(*c) : 0;
    if (!preset) return 0;
    vh::invoke<void>(kApplyPreset, v, uint64_t(preset));
    if (!owned) swapFixNow(v);
    return 1;
}
void KEROSENE_CALL upgradeJob(void* user) {
    struct Done { ~Done() { g_upg.busy = false; } } done;
    const bool mine = user != nullptr;
    std::vector<Vehicle> list;
    if (mine) {
        if (inVehicle()) list.push_back(myVehicle());
    } else {
        for (const Vehicle& v : vehiclesWide(200.f, 60))
            if (v != myVehicle()) list.push_back(v);
    }
    int cars = 0;
    for (const Vehicle& v : list) {
        if (!mine && (!g_upg.on || std::find(g_upg.done.begin(), g_upg.done.end(), v) != g_upg.done.end())) continue;
        if (!mine) g_upg.done.push_back(v);
        cars += upgradeCar(v);
        WAIT(0);
    }
    g_upg.cars += cars;
    if (mine) {
        char m[120];
        snprintf(m, sizeof m, "chaos: Random Upgrade Current Vehicle: %s", cars ? "applied a random preset" : "skipped");
        logLine(m);
    }
}
bool upgradeOk() { return nativeExists(kApplyPreset) && !g_upg.busy; }
void upgradeMine() {
    if (g_upg.busy) return;  // v0.14.7: it's still going: this one is the same one
    g_upg.busy = true;
    if (!postJob(upgradeJob, reinterpret_cast<void*>(1))) g_upg.busy = false;
}
void upgradeTrafficStart() {
    g_upg.on = true;
    g_upg.done.clear();
    g_upg.cars = 0;
    g_upg.next = 0;
}
void upgradeTrafficTick(double) {
    if (!g_upg.on || g_upg.busy || g_now < g_upg.next) return;
    g_upg.next = g_now + 1.5;
    g_upg.busy = true;
    if (!postJob(upgradeJob, nullptr)) g_upg.busy = false;
}
void upgradeTrafficStop() {
    g_upg.on = false;
    char m[160];
    snprintf(m, sizeof m, "chaos: Random Upgrade Traffic over: %d vehicles got random presets", g_upg.cars);
    logLine(m);
}

const uint32_t kLiftParts[] = {
    0x19751239u,  // Height 50 (one ride height slot)
    0x261A9A58u,  // Height 50 (the other)
    0x93D1AA05u,  // NVSpeed Off-Road Tires
    0x36E8DC99u,  // Race Prep 25
};
struct Lifted { Vehicle v; std::vector<std::pair<uint32_t, int64_t>> was; };  // slot, item before (0 none)
struct Lift {
    bool on = false, busy = false;
    std::vector<std::pair<uint32_t, uint32_t>> targets;  // (slot, item)
    std::vector<Lifted> cars;
    std::vector<Vehicle> tried;
    double next = 0;
    int fit = 0, added = 0, failed = 0;
} g_lift;
bool liftOk() { return vparts::ok() && nativeExists(kPartSlot) && nativeExists(kFitPart) && nativeExists(kRemovePart); }
void KEROSENE_CALL liftJob(void*) {
    struct Done { ~Done() { g_lift.busy = false; } } done;
    if (g_lift.targets.empty()) {
        char m[200];
        int len = snprintf(m, sizeof m, "chaos: Lifted Traffic: slots");
        for (uint32_t item : kLiftParts) {
            const uint32_t s = vh::invoke<uint32_t>(kPartSlot, uint64_t(item));
            len += snprintf(m + len, sizeof m - size_t(len), " %08X->%08X", item, s);
            if (s && s != item) g_lift.targets.push_back({s, item});
        }
        logLine(m);
        if (g_lift.targets.empty()) return;
    }
    std::vector<Vehicle> list = nearbyVehicles(70.f, 20);
    if (inVehicle()) list.insert(list.begin(), myVehicle());
    for (const Vehicle& v : list) {
        if (!g_lift.on || !vparts::ok()) return;
        if (std::find(g_lift.tried.begin(), g_lift.tried.end(), v) != g_lift.tried.end()) continue;
        g_lift.tried.push_back(v);
        vparts::Car c;
        if (!exists(v) || ENTITY::IS_ENTITY_DEAD(v) || !vparts::carOf(v, &c)) continue;
        Lifted l{v, {}};
        for (const auto& t : g_lift.targets) {
            const int64_t cur = vparts::itemIn(c, t.first);
            if (cur < 0) break;
            if (cur == int64_t(t.second)) continue;
            const char* how = vparts::put(v, c, t.first, t.second, cur);
            if (!how) { ++g_lift.failed; continue; }
            l.was.push_back({t.first, cur});
            if (how[0] == 'f') ++g_lift.fit; else ++g_lift.added;
        }
        if (!l.was.empty()) g_lift.cars.push_back(l);
        WAIT(0);
    }
}
void liftStart() {
    g_lift.on = true;
    g_lift.cars.clear();
    g_lift.tried.clear();
    g_lift.fit = g_lift.added = g_lift.failed = 0;
    g_lift.next = 0;
}
void liftTick(double) {
    if (!g_lift.on || g_lift.busy || g_now < g_lift.next || !vparts::ok()) return;
    g_lift.next = g_now + 4.0;
    g_lift.busy = true;
    if (!postJob(liftJob, nullptr)) g_lift.busy = false;
}
void KEROSENE_CALL unliftJob(void* user) {
    std::vector<Lifted>* cars = static_cast<std::vector<Lifted>*>(user);
    int back = 0;
    for (const Lifted& l : *cars) {
        vparts::Car c;
        if (!exists(l.v) || !vparts::carOf(l.v, &c)) continue;
        for (const auto& w : l.was) {
            const int64_t now = vparts::itemIn(c, w.first);
            if (now < 0) break;
            if (now == w.second) continue;
            if (vparts::put(l.v, c, w.first, uint32_t(w.second), now)) ++back;
        }
        WAIT(0);
    }
    char m[120];
    snprintf(m, sizeof m, "chaos: Lifted Traffic: %d parts put back", back);
    logLine(m);
    delete cars;
}
void liftStop() {
    g_lift.on = false;
    char m[200];
    snprintf(m, sizeof m, "chaos: Lifted Traffic over: %d of %d vehicles changed (%d parts by the shop's fit, %d by the game's add, %d not)",
             int(g_lift.cars.size()), int(g_lift.tried.size()), g_lift.fit, g_lift.added, g_lift.failed);
    logLine(m);
    g_lift.cars.clear();
}

// ---- Invisible Wall (v0.10.11; instant since v0.10.13): an unseen wall pops up across your way, close in front of you
// (6 m on foot, further the faster you go: about a second ahead), to stop you and the traffic. Plaster wall props from
// Kerosene's object list, made by ViceHook's object create and never shown (the game's async create leaves them hidden),
// frozen, solid. It stays 25 s, then it's deleted (Clean Up Chaos deletes it at once).
constexpr const char* kWallModel = "prop_am_wall_plaster_clean_tall_mid_01b";
constexpr int kWallAcross = 13, kWallHigh = 2, kWallDeep = 2, kWallParts = kWallAcross * kWallHigh * kWallDeep;
struct Wall { bool busy = false; std::vector<Entity> parts; float width = 4.f, height = 3.f, bottom = 0.f; double until = 0; } g_wall;
void wallHarden(const Entity& e) {
    ENTITY::SET_ENTITY_CAN_BE_DAMAGED(e, FALSE);
    ENTITY::SET_ENTITY_INVINCIBLE(e, TRUE);
    PHYSICS::SET_DISABLE_FRAG_DAMAGE(e, TRUE);
    PHYSICS::SET_DISABLE_BREAKING(e, TRUE);
    ENTITY::SET_ENTITY_COLLISION(e, TRUE, TRUE, TRUE);
    ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
}
void wallPlace() {
    const Ped me = self();
    const Entity base = inVehicle() ? Entity(myVehicle()) : Entity(me);
    if (!exists(base)) return;
    const Vector3 c = coords(base), fw = ENTITY::GET_ENTITY_FORWARD_VECTOR(base);
    const float fl = std::sqrt(fw.x * fw.x + fw.y * fw.y);
    if (fl < 0.1f) return;
    const float fx = fw.x / fl, fy = fw.y / fl, rx = fy, ry = -fx;
    const float d = std::min(45.f, 6.f + ENTITY::GET_ENTITY_SPEED(base) * 0.9f);
    // the wall faces you. v0.13.0: in radians, the game's unit (Kerosene game.cpp); it was given degrees before, so the
    // wall stood at a random angle and you could drive along it or past its end.
    const float heading = std::atan2(-fx, fy);
    Vector3 floor;
    float z = c.z - 1.5f;
    if (probe(vec(c.x + fx * d, c.y + fy * d, c.z + 4.f), vec(c.x + fx * d, c.y + fy * d, c.z - 15.f), base, &floor)) z = floor.z;
    for (int i = 0; i < int(g_wall.parts.size()); ++i) {
        const Entity& e = g_wall.parts[size_t(i)];
        if (!exists(e)) continue;
        const int col = i % kWallAcross, row = (i / kWallAcross) % kWallHigh, layer = i / (kWallAcross * kWallHigh);
        const float o = (float(col) - float(kWallAcross - 1) / 2.f) * g_wall.width;
        const float dd = d + float(layer) * 0.6f;
        const float pz = z - 0.4f - g_wall.bottom + float(row) * g_wall.height * 0.95f;
        ENTITY::SET_ENTITY_COORDS(e, vec(c.x + fx * dd + rx * o, c.y + fy * dd + ry * o, pz), FALSE, FALSE, FALSE, FALSE, -1.0f);
        ENTITY::SET_ENTITY_HEADING(e, heading);
        wallHarden(e);
    }
}
void wallDelete() {
    for (const Entity& e : g_wall.parts) dropEntity(e, true);
    g_wall.parts.clear();
}
void KEROSENE_CALL wallJob(void*) {
    struct Done { ~Done() { g_wall.busy = false; } } done;
    const uint64_t key = modelKey(kWallModel);
    vh::invoke<void>(kRequestModel, key, FALSE);
    for (int i = 0; i < 60 && !bool8(vh::invoke<uint64_t>(kHasModelLoaded, key)); ++i) WAIT(50);
    alignas(16) float mn[8] = {}, mx[8] = {};
    if (nativeExists(kGetModelDimensions)) vh::invoke<void>(kGetModelDimensions, key, reinterpret_cast<Any>(mn), reinterpret_cast<Any>(mx));
    const float w = mx[0] - mn[0], h = mx[2] - mn[2];
    g_wall.width = std::isfinite(w) && w > 0.8f && w < 20.f ? w * 0.98f : 4.f;
    g_wall.height = std::isfinite(h) && h > 0.8f && h < 20.f ? h : 3.f;
    g_wall.bottom = std::isfinite(mn[2]) && mn[2] > -20.f && mn[2] < 5.f ? mn[2] : 0.f;
    const Vector3 c = coords(self());
    for (int i = 0; i < kWallParts; ++i) {
        Object o;
        if (spawnObject(key, vec(c.x, c.y, c.z - 30.f), &o) && o.valid() && exists(o)) {
            ENTITY::SET_ENTITY_AS_MISSION_ENTITY(o, TRUE, TRUE);
            wallHarden(o);
            ENTITY::SET_ENTITY_VISIBLE(o, FALSE);
            g_wall.parts.push_back(o);
        }
    }
    vh::invoke<void>(kModelNoLongerNeeded, key);
    wallPlace();  // where you are now, after the making
    g_wall.until = g_now + 40.0;
    char m[120];
    snprintf(m, sizeof m, "chaos: Invisible Wall: %d of %d pieces up, %.1f m wide, %.1f m high each", int(g_wall.parts.size()), kWallParts,
             g_wall.width, g_wall.height);
    logLine(m);
}
void wallStart() {
    if (g_wall.busy) return;
    wallDelete();  // an earlier wall
    g_wall.busy = true;
    if (!postJob(wallJob, nullptr)) g_wall.busy = false;
}
void wallLeft() {  // UI fiber, every frame: the wall's time is up
    if (!g_wall.busy && !g_wall.parts.empty() && g_now >= g_wall.until) wallDelete();
}

// ---- Flat Tire (v0.10.3; asked for in place of a wheel coming off, which the game has no native for): one tire that
// isn't flat yet goes down to the rim. Wheel ids as in GTA V: 0/1 front left/right, 2/3 middle, 4/5 rear (a bike's
// are 0 and 4). Tried in random order until one reads as burst. SET_VEHICLE_TYRE_BURST is an inferred-medium name.

// ---- Flip Vehicle (v0.10.3): your vehicle turned upside down, rolled half a turn about its own length, keeping its
// heading and speed. Lifted 1.2 m first so the roof doesn't land inside the road (less under a ceiling). Entity
// rotations are radians on 1.0.2.1 (Kerosene spooner.cpp), order 2: x pitch, y roll, z yaw.

bool wild(const Entity& e) { return exists(e) && e != self() && !ENTITY::IS_ENTITY_A_MISSION_ENTITY(e); }
std::vector<Vehicle> vehiclesWide(float radius, size_t max) {
    bool poolOk = false;
    std::vector<Vehicle> list = poolEntitiesWithin<Vehicle>(VH_WORLD_VEHICLES, radius, int(max), false, &poolOk);
    if (poolOk) return list;
    list = nearbyVehicles(radius, int(max));
    const Ped me = self();
    const Vector3 c = coords(me);
    const Vehicle mine = myVehicle();
    auto take = [&](const Entity& e) {
        if (list.size() >= max || e == mine || !ENTITY::DOES_ENTITY_EXIST(e) || !ENTITY::IS_ENTITY_A_VEHICLE(e)) return;
        if (std::find(list.begin(), list.end(), e) != list.end() || dist(coords(e), c) > radius) return;
        list.push_back(e);
    };
    const std::vector<Ped> people = nearbyPeds(radius, 48);
    for (size_t k = 0; k < people.size() && k < 48; ++k) {
        const Ped p = people[k];
        if (PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) take(PED::GET_VEHICLE_PED_IS_USING(p, FALSE));
        if (k % 6 == 0) scanManaged([&](Any buf) { PED::GET_PED_NEARBY_VEHICLES(p, buf); }, take);
    }
    return list;
}
// v0.12.4: people well beyond your own list (it only holds the closest few): pool-backed when available, else nearbyPeds.
std::vector<Ped> pedsWide(float radius, size_t max) {
    bool poolOk = false;
    std::vector<Ped> list = poolEntitiesWithin<Ped>(VH_WORLD_PEDS, radius, int(max), true, &poolOk);
    if (poolOk) return list;
    list = nearbyPeds(radius, int(max));
    const Vector3 c = coords(self());
    const size_t firstLot = list.size();
    for (size_t k = 0; k < firstLot && k < 64 && list.size() < max; k += 4) pedsKnownTo(list[k], c, radius, int(max), list);
    return list;
}
#include "diag.inc"
constexpr uint32_t kHeadCtl = 0x0B8484E2;
constexpr float kBigHead = 2.2f, kSmallHead = -0.5f;
enum HeadKind { HEAD_BIG, HEAD_SMALL, HEAD_WEIRD };
struct HeadTarget {
    Ped ped;
    uint64_t addr = 0;
    uint64_t store = 0;
    int slot = -1;
    float old = 0.f;
    bool applied = false;
    bool noCtl = false;
};
struct BigHead {
    bool on = false;
    bool all = false;
    int kind = HEAD_BIG;
    double t0 = 0, next = 0, nextScan = 0;
    std::vector<HeadTarget> targets;
} g_bigHead;
int headSlot(uint64_t s) {
    uint64_t list = 0;
    uint32_t n = 0;
    if (!s || !diag::rdv(s + 0x20, list) || !diag::rdv(s + 0x50, n) || n == 0 || n > 50000) return -1;
    std::vector<uint8_t> buf(size_t(n) * 12);
    if (!diag::rd(list, buf.data(), buf.size())) return -1;
    for (uint32_t k = 0; k < n; ++k) {
        uint32_t id = 0;
        uint16_t slot = 0;
        memcpy(&id, &buf[size_t(k) * 12], 4);
        if (id == kHeadCtl) {
            memcpy(&slot, &buf[size_t(k) * 12 + 0xA], 2);
            return int(slot);
        }
    }
    return -1;
}
bool headValue(uint64_t s, int slot, float* v) {
    uint64_t frame = 0;
    return slot >= 0 && diag::rdv(s + 0x68, frame) && frame && diag::rdv(frame + uint64_t(slot) * 4, *v) && std::isfinite(*v);
}
float ctlValue(uint64_t store, uint32_t id, float dflt) {
    for (const diag::Ctl& c : diag::controls(store))
        if (c.id == id && c.has) return c.value;
    return dflt;
}
bool bigHeadOk() {
    if (!diag::bodyOk()) return false;
    const uint64_t s = diag::storeOf(diag::myPed());
    if (!s) return false;
    for (const diag::Ctl& c : diag::controls(s))
        if (c.id == kHeadCtl) return true;
    return false;
}
bool headApplyTarget(HeadTarget& t, float want, bool forceWrite) {
    if (!exists(t.ped) || !diag::bodyOk()) return false;
    const uint64_t ped = looks::guardedResolve(t.ped.a, t.ped.b);
    if (!ped) return false;
    const uint64_t curStore = diag::storeOf(ped);
    if (!curStore) return false;
    if (ped != t.addr || curStore != t.store || t.slot < 0) {
        const int slot = headSlot(curStore);
        if (slot < 0) {
            t.addr = ped;
            t.store = 0;
            t.slot = -1;
            t.noCtl = true;
            return false;
        }
        t.addr = ped;
        t.store = curStore;
        t.slot = slot;
        t.noCtl = false;
        if (!headValue(curStore, slot, &t.old)) t.old = 0.f;
        forceWrite = true;
    }
    float cur = want;
    const bool read = headValue(t.store, t.slot, &cur);
    if (forceWrite || !read || std::fabs(cur - want) > 0.01f) {
        if (!diag::guardedSet(t.store, kHeadCtl, want)) return false;
        t.applied = true;
    }
    return true;
}
void headRestoreTarget(HeadTarget& t) {
    if (!t.applied || !exists(t.ped) || !diag::bodyOk()) return;
    const uint64_t ped = looks::guardedResolve(t.ped.a, t.ped.b);
    if (!ped) return;
    const uint64_t curStore = diag::storeOf(ped);
    if (curStore && curStore == t.store && t.slot >= 0) diag::guardedSet(curStore, kHeadCtl, t.old);
    t.applied = false;
}
void headScanTargets(float want, bool logSummary) {
    const Vector3 here = coords(self());
    // Evict dead or distant creatures (restoring their head size before dropping them).
    g_bigHead.targets.erase(std::remove_if(g_bigHead.targets.begin(), g_bigHead.targets.end(),
                                           [&](HeadTarget& t) {
                                               if (!exists(t.ped)) return true;
                                               if (!(t.ped == self()) && dist(coords(t.ped), here) > 210.f) {
                                                   headRestoreTarget(t);
                                                   return true;
                                               }
                                               return false;
                                           }),
                            g_bigHead.targets.end());

    auto addPed = [&](const Ped& p) {
        if (!exists(p)) return;
        for (const HeadTarget& t : g_bigHead.targets)
            if (t.ped == p) return;
        if (g_bigHead.targets.size() >= 150) return;
        HeadTarget t;
        t.ped = p;
        headApplyTarget(t, want, true);
        g_bigHead.targets.push_back(t);
    };

    addPed(self());
    if (g_bigHead.all) {
        for (const Ped& p : pedsWide(180.f, 140)) addPed(p);
    }

    if (logSummary) {
        int applied = 0, noCtl = 0;
        for (const HeadTarget& t : g_bigHead.targets) {
            if (t.applied) ++applied;
            else if (t.noCtl) ++noCtl;
        }
        char m[180];
        snprintf(m, sizeof m, "chaos: head: %s (%d/%zu creatures applied, %d without kHeadCtl)",
                 g_bigHead.all ? "all creatures" : "player", applied, g_bigHead.targets.size(), noCtl);
        logLine(m);
    }
}
void headStart(int kind, bool all = false) {
    g_bigHead = BigHead{};
    g_bigHead.on = diag::bodyOk();
    g_bigHead.all = all;
    g_bigHead.kind = kind;
    g_bigHead.t0 = g_now;
    g_bigHead.next = g_now + 0.05;
    g_bigHead.nextScan = g_now + 0.4;
    if (!g_bigHead.on) return;
    const float want = kind == HEAD_WEIRD ? 0.5f : (kind == HEAD_SMALL ? kSmallHead : kBigHead);
    headScanTargets(want, true);
}
void bigHeadStart() { headStart(HEAD_BIG, true); }
void bigHeadTick(double) {
    if (!g_bigHead.on || !diag::bodyOk()) return;
    const bool weird = g_bigHead.kind == HEAD_WEIRD;
    const float want = weird ? (0.5f + 1.0f * float(std::sin((g_now - g_bigHead.t0) * 2.5)))
                             : (g_bigHead.kind == HEAD_SMALL ? kSmallHead : kBigHead);
    if (g_bigHead.all && g_now >= g_bigHead.nextScan) {
        g_bigHead.nextScan = g_now + 0.4;
        headScanTargets(want, false);
    }
    if (g_now < g_bigHead.next) return;
    g_bigHead.next = g_now + (weird ? 0.1 : 0.05);
    for (HeadTarget& t : g_bigHead.targets) {
        if (!t.noCtl) headApplyTarget(t, want, weird);
    }
}
void bigHeadStop() {
    if (g_bigHead.on) {
        for (HeadTarget& t : g_bigHead.targets) headRestoreTarget(t);
    }
    g_bigHead = BigHead{};
}
constexpr uint64_t kNearPoint = 0xF9ACE1E1A64A83B4ull, kItemAt = 0xF05489EDD8A5D1D3ull;
std::vector<Entity> propsNear(float radius, size_t max) {
    std::vector<Entity> out;
    const Ped me = self();
    if (!exists(me)) return out;
    const int set = ITEMSET::CREATE_ITEMSET(TRUE);
    if (!ITEMSET::IS_ITEMSET_VALID(set)) return out;
    static int flag = -1000;
    if (flag == -1000) flag = atoi(diag::labValue("props flag").c_str());
    vh::invoke<int>(kNearPoint, coords(me), radius, set, flag);
    const int size = ITEMSET::GET_ITEMSET_SIZE(set);
    for (int i = 0; i < size && i < 400 && out.size() < max; ++i) {
        const Entity e = vh::invoke<Entity>(kItemAt, set, i);
        if (e.valid() && ENTITY::DOES_ENTITY_EXIST(e) && ENTITY::IS_ENTITY_AN_OBJECT(e) && !ENTITY::IS_ENTITY_ATTACHED(e)) out.push_back(e);
    }
    ITEMSET::DESTROY_ITEMSET(set);
    return out;
}
int g_propsOk = -1;  // -1 not read yet
double g_propsReadAt = -100;
bool propsOk() {
    if (g_now - g_propsReadAt > 10) {
        g_propsReadAt = g_now;
        g_propsOk = diag::labValue("props ok") == "1" ? 1 : 0;
    }
    return g_propsOk > 0;
}
std::vector<Entity> g_propList;
double g_propNext = 0;
void spinPropsTick(double) {
    if (g_now >= g_propNext) {
        g_propNext = g_now + 0.5;
        g_propList = propsNear(40.f, 60);
    }
    for (const Entity& e : g_propList)
        if (exists(e)) ENTITY::SET_ENTITY_ANGULAR_VELOCITY(e, vec(0.f, 0.f, 6.f));
}
void jumpyPropsTick(double) {
    if (g_now < g_propNext) return;
    g_propNext = g_now + 1.2;
    for (const Entity& e : propsNear(40.f, 60))
        if (exists(e) && !ENTITY::IS_ENTITY_IN_AIR(e)) push(e, 0.f, 0.f, 6.f);
}
// Player: Pacifist (V: PlayerPacifist) and No Sprint or Jump (PlayerNoSprintJump), by disabling those controls every
// frame as Take a Piss does; Ragdoll (PlayerRagdoll); Never Wanted / Most Wanted (PlayerWantedController); Superhot
// (TimeSuperhot: the game crawls while you stand still); Drunk (PlayerDrunk: the game's own drunkenness);
// Teleport Into Closest Vehicle (PlayerSetIntoClosestVeh); Musical Chairs (PlayerRandomVehSeat).
void blockControls(const char* const* names, size_t n, std::vector<Hash>& cache) {
    if (cache.empty())
        for (size_t i = 0; i < n; ++i) cache.push_back(joaat(names[i]));
    for (Hash h : cache) PAD::DISABLE_CONTROL_ACTION(0, h, TRUE);
}

constexpr double kKickSpin = 1.1;
struct Kick { bool on = false, car = false; Entity e; Vector3 fwd{}, rot0{}; double t0 = 0; } g_kick;
bool kickOk() { return !g_kick.on && exists(self()) && !PED::IS_PED_DEAD_OR_DYING(self(), TRUE) && !g_ko.on && (!inVehicle() || !ENTITY::IS_ENTITY_IN_AIR(myVehicle())); }
void kickStart() {
    if (g_kick.on) return;  // v0.14.7: it's still going: this one is the same one
    Kick k;
    k.car = inVehicle();
    k.e = k.car ? Entity(myVehicle()) : Entity(self());
    if (!exists(k.e)) return;
    Vector3 f = ENTITY::GET_ENTITY_FORWARD_VECTOR(k.e);
    const float len = std::sqrt(f.x * f.x + f.y * f.y);
    k.fwd = len > 0.01f ? vec(f.x / len, f.y / len, 0.f) : vec(0.f, 1.f, 0.f);
    if (k.car) {
        k.rot0 = ENTITY::GET_ENTITY_ROTATION(k.e, 2);
        push(k.e, 0.f, 0.f, 10.f);
        k.t0 = g_now + 0.25;  // v0.13.0: up first, the roll starts a moment later
    } else {
        const float speed = ENTITY::GET_ENTITY_SPEED(k.e);
        throwMe(vec(k.fwd.x * speed, k.fwd.y * speed, 8.5f));
    }
    k.on = true;
    if (!k.car) k.t0 = g_now;
    g_kick = k;
}
void kickTick() {
    if (!g_kick.on) return;
    if (!exists(g_kick.e)) { g_kick.on = false; return; }
    const double p = (g_now - g_kick.t0) / kKickSpin;
    if (g_kick.car) {
        if (p < 0) return;  // still going up
        if (p >= 1.0) {
            ENTITY::SET_ENTITY_ANGULAR_VELOCITY(g_kick.e, vec(0.f, 0.f, 0.f));
            const Vector3 cur = ENTITY::GET_ENTITY_ROTATION(g_kick.e, 2);
            float off = std::fmod(std::fabs(cur.y - g_kick.rot0.y), 360.f);
            if (off > 180.f) off = 360.f - off;
            if (off > 20.f) ENTITY::SET_ENTITY_ROTATION(g_kick.e, vec(g_kick.rot0.x, g_kick.rot0.y, cur.z), 2, TRUE);
            g_kick.on = false;
            return;
        }
        const float w = float(6.2831853 / kKickSpin);
        ENTITY::SET_ENTITY_ANGULAR_VELOCITY(g_kick.e, vec(g_kick.fwd.x * w, g_kick.fwd.y * w, 0.f));
        return;
    }
    if (p >= 1.0) { g_kick.on = false; return; }
    const float w = float(6.2831853 / kKickSpin);
    ENTITY::SET_ENTITY_ANGULAR_VELOCITY(g_kick.e, vec(g_kick.fwd.x * w, g_kick.fwd.y * w, 0.f));
}

constexpr uint64_t kTcTransition = 0x0B7E27F3006D85F6ull;  // SET_TRANSITION_TIMECYCLE_MODIFIER(hash, seconds)
struct Filter { const char* label; std::vector<const char*> names; int found = -1; bool dead = false; };
Filter g_nightVision{"Night Vision", {"nightvision", "NightVision", "NG_nightvision", "nightvision_mod", "heliGunCam", "secret_camera", "CAMERA_secuirity"}};
Filter g_blackWhite{"Black and White", {"CAMERA_BW", "NG_filmnoir_BW01", "NG_filmnoir_BW02", "hud_def_desat_Neutral", "BlackAndWhite", "blackandwhite"}};
Filter* g_filterOn = nullptr;
int g_filterIndex = -1;
double g_filterCheck = 0;
bool filterApply(const char* name) {
    vh::invoke<void>(kTcTransition, joaat(name), 0.5f);
    GRAPHICS::SET_TIMECYCLE_MODIFIER_STRENGTH(1.0f);
    g_filterIndex = GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX();
    return g_filterIndex >= 0;
}
void KEROSENE_CALL filterJob(void* user) {
    Filter* f = static_cast<Filter*>(user);
    char m[200];
    if (f->found >= 0) {
        if (g_filterOn == f) filterApply(f->names[size_t(f->found)]);
        return;
    }
    for (size_t k = 0; k < f->names.size(); ++k) {
        if (g_filterOn != f) return;  // ended while trying
        if (filterApply(f->names[k])) {
            WAIT(100);
            if (GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX() >= 0) {
                f->found = int(k);
                snprintf(m, sizeof m, "chaos: %s: the game knows \"%s\" (index %d)", f->label, f->names[k], g_filterIndex);
                logLine(m);
                return;
            }
        }
        WAIT(50);
    }
    f->dead = true;
    snprintf(m, sizeof m, "chaos: %s: none of the %d filter names worked in this game; it won't come up again this session", f->label,
             int(f->names.size()));
    logLine(m);
    snprintf(m, sizeof m, "%s isn't available in this game", f->label);
    notify(m);
    if (g_filterOn == f) g_filterOn = nullptr;
}
bool filterOk(const Filter& f) { return !f.dead && nativeExists(kTcTransition); }
void filterStart(Filter* f) {
    g_filterOn = f;
    g_filterCheck = g_now + 2.0;
    postJob(filterJob, f);
}
void filterTick() {
    if (!g_filterOn || g_filterOn->found < 0 || g_now < g_filterCheck) return;
    g_filterCheck = g_now + 2.0;
    if (GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX() != g_filterIndex) filterApply(g_filterOn->names[size_t(g_filterOn->found)]);
}
void filterStop() {
    if (g_filterIndex >= 0 && GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX() == g_filterIndex) GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
    g_filterOn = nullptr;
    g_filterIndex = -1;
}

// ---- Give items through the game's inventory (v0.10.29): Kerosene spawn.cpp giveItemRaw, VI_GIVE_ITEM_TO_PED_ASYNC
// (ped, 48-byte item block, cancel token, type token) -> a task, pinned with the engine's strong-handle helper and
// watched until it reports (status 5: done). Weapons are items for Jason and Lucia (their inventory is persistent: the
// game's weapon collections don't reach it). Build 1.0.2.1 only. Worker fiber.
namespace inv {
constexpr uint32_t kBuild = 1794606036u;
constexpr uint64_t kPinRva = 0x381A110, kUnpinRva = 0x205D410, kVehicleTask = 0xB160382E3F59FF92ull;
uint64_t g_lo = 0, g_hi = 0;
int g_slot = -1;
bool readable(uint64_t p, size_t n) {
    return chaos_pengvin_is_readable(p, n);
}
uint64_t rd64(uint64_t p) { uint64_t v = 0; return chaos_pengvin_read(p, &v, 8) ? v : 0; }
uint32_t rd32(uint64_t p) { uint32_t v = 0; return chaos_pengvin_read(p, &v, 4) ? v : 0; }
bool image() {
    if (g_hi) return true;
    const uint64_t base = reinterpret_cast<uint64_t>(getGameBase());
    if (!readable(base, 0x400)) return false;
    const uint32_t pe = rd32(base + 0x3C), size = rd32(base + pe + 0x18 + 0x38);
    if (!size) return false;
    g_lo = base;
    g_hi = base + size;
    return true;
}
bool inImage(uint64_t p) { return p >= g_lo && p < g_hi; }
uint64_t program() {
    if (!image()) return 0;
    const uint64_t blk = chaos_pengvin_title_tls_block();
    const uint64_t ctx = blk ? rd64(blk + 0x1478) : 0;
    const uint64_t vt = ctx && readable(ctx, 8) ? rd64(ctx) : 0, f4 = vt && inImage(vt) ? rd64(vt + 0x20) : 0;
    if (!f4 || !inImage(f4)) return 0;
    uint64_t prog = 0;
    if (!sehGuard([&]() { prog = reinterpret_cast<uint64_t(MS_ABI*)(uint64_t)>(f4)(ctx); })) return 0;
    const uint32_t count = prog ? rd32(prog + 0x144) : 0;
    return count > 0 && count <= 64 && readable(rd64(prog + 0x148), 24) ? prog : 0;
}
uint32_t tokenFor(uint64_t prog, uint64_t typeHash) {
    const uint64_t tab = rd64(prog + 0x148);
    const uint32_t count = rd32(prog + 0x144);
    for (uint32_t i = 0; i < count && i < 64; ++i) {
        const uint64_t e = tab + i * 24ull;
        if (!readable(e, 24)) break;
        const uint64_t recs = rd64(rd64(e) + 0x30);
        const uint32_t base = rd32(e + 0x10), end = rd32(e + 0x14);
        if (!recs || end <= base || end - base > 200000) continue;
        for (uint32_t first = base; first < end; first += 1024) {
            const uint32_t n = std::min<uint32_t>(1024, end - first);
            const uint64_t blk = recs + uint64_t(first - base) * 136;
            if (!readable(blk, size_t(n) * 136)) break;
            for (uint32_t t = 0; t < n; ++t)
                if (*reinterpret_cast<uint64_t*>(blk + uint64_t(t) * 136 + 0x10) == typeHash) return first + t;
        }
    }
    return 0;
}
uint64_t resolveStrong(uint32_t handle) {
    const uint64_t blk = chaos_pengvin_title_tls_block(), heap = blk ? rd64(blk + 0x1470) : 0;
    if (!heap) return 0;
    const uint64_t slots = rd64(heap + 0x1610);
    const uint32_t stride = rd32(heap + 0x161C);
    if (!slots || !stride) return 0;
    return rd64(slots + uint64_t((handle >> 4) & 0xFFFFFF) * stride) & 0x00FFFFFFFFFFFFFFull;
}
// c3: count | -1 << 32; c4: reason (joaat "default" << 32); c5: how it lands (0 equip if there's room, 1 swap, 2 store).
bool give(const Ped& p, uint32_t item, uint64_t c3, uint64_t c4, uint64_t c5, std::string* why) {
    if (getGameVersion() != kBuild) { *why = "only build 1.0.2.1 is known"; return false; }
    const uint64_t prog = program();
    if (!prog) { *why = "no script program found"; return false; }
    const uint32_t token = tokenFor(prog, kVehicleTask);
    if (!token) { *why = "no task type"; return false; }
    const uint64_t b[6] = {0, 0, item, c3, c4, c5};
    nativeInit(0xF6B90B9A3B4F8493ull);
    nativePush64(p.a);
    nativePush64(p.b);
    for (uint64_t c : b) nativePush64(c);
    nativePush64(0);
    nativePush64(token);
    const uint64_t task = nativeCall()[0];
    if (!readable(task, 0x40)) { *why = "no task came back"; return false; }
    uint64_t holder[4] = {};
    if (!sehGuard([&]() { reinterpret_cast<void(MS_ABI*)(void*, void*)>(g_lo + kPinRva)(holder, reinterpret_cast<void*>(task)); })) {
        *why = "pin faulted";
        return false;
    }
    if (!uint32_t(holder[0])) return true;
    for (int frame = 0; frame < 90; ++frame) {
        const uint64_t at = resolveStrong(uint32_t(holder[0]));
        const uint32_t st = at && readable(at, 0x40) ? uint32_t((reinterpret_cast<const uint64_t*>(at)[2] >> 16) & 0xFF) : 0;
        if (st >= 5) {
            sehGuard([&]() { reinterpret_cast<void(MS_ABI*)(void*, void*)>(g_lo + kUnpinRva)(holder, nullptr); });
            if (st != 5) {
                char t[32];
                snprintf(t, sizeof t, "status %u", st);
                *why = t;
            }
            return st == 5;
        }
        WAIT(0);
    }
    *why = "still running";  // a running task must not be released (Kerosene): left pinned
    return true;
}
int countOf(const Ped& p, uint32_t item) {
    const int id = INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(p);
    if (id == 0 || id == -1) return -1;
    return INVENTORY::_INVENTORY_GET_INVENTORY_ITEM_COUNT_WITH_ITEMID(id, item, FALSE);
}
}  // namespace inv

#include "weapons_all.inc"
enum WKind { WK_LONG, WK_HAND, WK_MELEE, WK_NONE };
std::vector<uint32_t> g_wByKind[3];
bool g_wReady = false;
void weaponKinds() {
    if (g_wReady) return;
    g_wReady = true;
    for (const WeaponRow& w : kWeaponRows) {
        if (!WEAPON::IS_WEAPON_VALID(w.hash)) continue;
        const Hash g = WEAPON::GET_WEAPONTYPE_GROUP(w.hash);
        if (!g) continue;
        WKind k = WK_LONG;
        if (g == joaat("GROUP_MELEE")) k = WK_MELEE;
        else if (g == joaat("GROUP_THROWN") || g == joaat("GROUP_UNARMED") || g == joaat("GROUP_PETROLCAN") || g == joaat("GROUP_FIREEXTINGUISHER") ||
                 g == joaat("GROUP_PARACHUTE") || g == joaat("GROUP_STUNGUN") || g == joaat("GROUP_DIGISCANNER") || g == joaat("GROUP_NIGHTVISION"))
            k = WK_NONE;
        else if (g == joaat("GROUP_PISTOL") || g == joaat("GROUP_REVOLVER")) k = WK_HAND;
        if (k != WK_NONE) g_wByKind[k].push_back(w.hash);
    }
    char m[120];
    snprintf(m, sizeof m, "chaos: Randomize Loadout: %zu long guns, %zu handguns, %zu melee weapons in this game", g_wByKind[0].size(),
             g_wByKind[1].size(), g_wByKind[2].size());
    logLine(m);
}
const char* weaponName(uint32_t h) {
    for (const WeaponRow& w : kWeaponRows)
        if (w.hash == h) return w.name;
    if (h == 0x7115D13Au) return "Deever Tech GLR40";
    return "?";
}
bool g_loadoutBusy = false;
void KEROSENE_CALL loadoutJob(void*) {
    struct Done { ~Done() { g_loadoutBusy = false; } } done;
    weaponKinds();
    const Ped me = self();
    if (!exists(me)) return;
    const WKind places[5] = {WK_LONG, WK_LONG, WK_HAND, WK_HAND, WK_MELEE};
    bool fill[5];
    int filled = 0;
    for (int i = 0; i < 5; ++i) {
        fill[i] = !g_wByKind[places[i]].empty() && rnd() % 100 < 55;
        filled += fill[i];
    }
    for (int tries = 0; tries < 20 && !filled; ++tries) {
        const int i = rnd() % 5;
        if (!g_wByKind[places[i]].empty()) { fill[i] = true; filled = 1; }
    }
    if (!filled) { logLine("chaos: Randomize Loadout: no weapons known in this game"); return; }
    for (int cls : {3, 3, 2, 2, 1}) {  // everything off first
        vh::invoke<uint64_t>(0xEA2BB98924C11E6Cull, me, cls);  // _REMOVE_PED_WEAPONS_OF_TYPE(ped, carry class)
        for (int f = 0; f < 8; ++f) WAIT(0);
    }
    std::string got;
    uint32_t first = 0;
    std::vector<uint32_t> used;
    for (int i = 0; i < 5; ++i) {
        if (!fill[i]) continue;
        const std::vector<uint32_t>& pool = g_wByKind[places[i]];
        uint32_t w = 0;
        for (int tries = 0; tries < 8 && !w; ++tries) {
            const uint32_t c = pool[size_t(rnd()) % pool.size()];
            if (std::find(used.begin(), used.end(), c) == used.end()) w = c;
        }
        if (!w) continue;
        used.push_back(w);
        std::string why;
        inv::give(me, w, 1ull | (0xFFFFFFFFull << 32), 0xE4DF46D5ull << 32, 0, &why);
        for (int f = 0; f < 30 && !WEAPON::IS_PED_CARRYING_WEAPON(me, w); ++f) WAIT(0);
        if (!WEAPON::IS_PED_CARRYING_WEAPON(me, w)) {
            got += std::string(got.empty() ? "" : ", ") + weaponName(w) + " (not carried" + (why.empty() ? "" : ": " + why) + ")";
            continue;
        }
        const Hash ammo = WEAPON::GET_PED_AMMO_TYPE_FROM_WEAPON(me, w);
        if (ammo) {
            int mx = 0;
            vh::invoke<uint64_t>(0x85DF36CC23E9EDD3ull, me, &mx, w);  // GET_MAX_AMMO(ped, int*, weapon)
            WEAPON::SET_PED_AMMO_BY_TYPE(me, ammo, mx > 0 ? mx : 9999, 0);
        }
        if (!first && places[i] != WK_MELEE) first = w;
        got += std::string(got.empty() ? "" : ", ") + weaponName(w);
    }
    if (first) WEAPON::SET_CURRENT_PED_WEAPON(me, first, TRUE, 0, FALSE, FALSE, 0);
    const std::string line = "chaos: Randomize Loadout: " + (got.empty() ? std::string("nothing went on") : got);
    logLine(line.c_str());
}
void fullAmmo(const Ped& p, uint32_t w) {
    const Hash ammo = WEAPON::GET_PED_AMMO_TYPE_FROM_WEAPON(p, w);
    if (!ammo) return;
    int mx = 0;
    vh::invoke<uint64_t>(0x85DF36CC23E9EDD3ull, p, &mx, w);  // GET_MAX_AMMO(ped, int*, weapon)
    WEAPON::SET_PED_AMMO_BY_TYPE(p, ammo, mx > 0 ? mx : 9999, 0);
}
// v0.14.8: was giveWeapon; ViceHook has its own giveWeapon, which this now uses for the give. Ours adds the swap when
// they have no room, full ammo, and the gun in their hands.
bool armPed(const Ped& p, uint32_t w) {
    if (!exists(p) || !w) return false;
    // v0.14.8: the give itself is ViceHook's own giveWeapon (0.6+; it waits for the game). Looked up by name, so an older
    // ViceHook without it still loads Chaos VI, which then gives the way it always did.
    using VhGiveWeapon = decltype(&::giveWeapon);
    static const VhGiveWeapon vhGive = &::giveWeapon;
    std::string why;
    if (!WEAPON::IS_PED_CARRYING_WEAPON(p, w)) {
        if (vhGive) vhGive(p, w);
        else inv::give(p, w, 1ull | (0xFFFFFFFFull << 32), 0xE4DF46D5ull << 32, 0, &why);
        for (int f = 0; f < 30 && exists(p) && !WEAPON::IS_PED_CARRYING_WEAPON(p, w); ++f) WAIT(0);
        if (exists(p) && !WEAPON::IS_PED_CARRYING_WEAPON(p, w)) {  // no room: replace one of that kind (removed, not dropped)
            inv::give(p, w, 1ull | (0xFFFFFFFFull << 32), 0xE4DF46D5ull << 32, 1ull | (2ull << 32), &why);
            for (int f = 0; f < 30 && exists(p) && !WEAPON::IS_PED_CARRYING_WEAPON(p, w); ++f) WAIT(0);
        }
    }
    if (!exists(p) || !WEAPON::IS_PED_CARRYING_WEAPON(p, w)) return false;
    fullAmmo(p, w);
    WEAPON::SET_CURRENT_PED_WEAPON(p, w, TRUE, 0, TRUE, FALSE, 0);
    return true;
}
bool giveRandomGun(const Ped& p) {
    weaponKinds();
    const std::vector<uint32_t>& pool = (rnd() % 10 < 7 && !g_wByKind[WK_LONG].empty()) ? g_wByKind[WK_LONG] : g_wByKind[WK_HAND];
    if (pool.empty() || getGameVersion() != inv::kBuild) return false;
    return armPed(p, pool[size_t(rnd()) % pool.size()]);
}

// ---- Grenade Launchers For Everyone (v0.10.31): you and nearby peds (on-foot prioritized, no forced aggression) get
// a grenade launcher with ammo; peds only use them if they choose to fight on their own.
bool g_glBusy = false;
void KEROSENE_CALL launchersJob(void*) {
    struct Done { ~Done() { g_glBusy = false; } } done;
    uint32_t w = 0;
    std::string tried;
    for (uint32_t c : {0x7115D13Au, 0xBC1A27DBu, 0xC92DC245u, 0xBCE93FE3u, 0x9232EFABu, 0x901E5FDCu, 0xFFE8A461u, 0x86F4CC1Du}) {
        const bool ok = WEAPON::IS_WEAPON_VALID(c) != FALSE;
        char b[64];
        snprintf(b, sizeof b, "%s%s %s", tried.empty() ? "" : ", ", weaponName(c), ok ? "ok" : "no");
        tried += b;
        if (ok) { w = c; break; }
    }
    if (!w) {
        // none counts as a weapon to the game's check: the GLR40 is given anyway (the inventory takes items by hash)
        w = 0x7115D13Au;
        logLine(("chaos: Grenade Launchers: the game's weapon check took none (" + tried + "): trying the GLR40 anyway").c_str());
    }
    std::vector<Ped> who{self()}, inVeh;
    for (const Ped& p : pedsWide(150.f, 80)) {
        if (p == self() || !PED::IS_PED_HUMAN(p) || ENTITY::IS_ENTITY_DEAD(p) || PED::IS_PED_DEAD_OR_DYING(p, TRUE) ||
            ENTITY::GET_ENTITY_HEALTH(p) <= 20)
            continue;
        if (PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) inVeh.push_back(p);
        else who.push_back(p);
    }
    for (const Ped& p : inVeh) {
        if (who.size() >= 81) break;
        who.push_back(p);
    }
    int got = 0;
    bool mine = false;
    for (size_t i = 0; i < who.size(); ++i)
        if (armPed(who[i], w)) {
            ++got;
            if (i == 0) mine = true;
        }
    char m[140];
    snprintf(m, sizeof m, "chaos: Grenade Launchers: %s %08X to %d of %d (you: %s)", weaponName(w), w, got, int(who.size()), mine ? "yes" : "no");
    logLine(m);
}
bool launchersOk() { return !g_glBusy && exists(self()) && getGameVersion() == inv::kBuild; }
void launchersStart() {
    if (g_glBusy) return;  // v0.14.7: it's still going: this one is the same one
    g_glBusy = true;
    if (!postJob(launchersJob, nullptr)) g_glBusy = false;
}
bool loadoutOk() { return !g_loadoutBusy && exists(self()) && !PED::IS_PED_DEAD_OR_DYING(self(), TRUE) && getGameVersion() == inv::kBuild; }
void loadoutStart() {
    if (g_loadoutBusy) return;  // v0.14.7: it's still going: this one is the same one
    g_loadoutBusy = true;
    if (!postJob(loadoutJob, nullptr)) g_loadoutBusy = false;
}

const char* const kAppleNames[] = {"consumable_apple", "apple", "food_apple", "item_apple", "consumable_fruit_apple", "fruit_apple",
                                   "snack_apple", "consumable_food_apple", "provision_apple", "consumable_apple_01", "apple_01", "red_apple"};
int g_appleFound = -1;
bool g_appleDead = false, g_appleBusy = false;
void KEROSENE_CALL appleJob(void*) {
    struct Done { ~Done() { g_appleBusy = false; } } done;
    const Ped me = self();
    if (!exists(me)) return;
    char m[200];
    const int all = int(sizeof kAppleNames / sizeof *kAppleNames);
    const int from = g_appleFound >= 0 ? g_appleFound : 0, to = g_appleFound >= 0 ? g_appleFound + 1 : all;
    unsigned type = 0, variant = 0;
    const std::string found = diag::labValue("apple item");
    if (sscanf(found.c_str(), "%x,%x", &type, &variant) >= 1 && type) {
        for (int pass = 0; pass < (variant ? 2 : 1); ++pass) {
            const int before = inv::countOf(me, type);
            std::string why;
            const uint64_t c4 = (0xE4DF46D5ull << 32) | (pass ? variant : 0);
            const bool ok = inv::give(me, type, 2ull | (0xFFFFFFFFull << 32), c4, 1, &why);
            WAIT(100);
            const int after = inv::countOf(me, type);
            snprintf(m, sizeof m, "chaos: Got Two Apples: item %08X%s: %d -> %d%s%s", type, pass ? " with its variant" : "", before, after,
                     why.empty() ? "" : ", ", why.c_str());
            logLine(m);
            if (ok && after > std::max(0, before)) { notify("You got two apples"); return; }
        }
    }
    for (int i = from; i < to; ++i) {
        const uint32_t item = joaat(kAppleNames[i]);
        const int before = inv::countOf(me, item);
        std::string why;
        const bool ok = inv::give(me, item, 2ull | (0xFFFFFFFFull << 32), 0xE4DF46D5ull << 32, 1, &why);
        WAIT(100);
        const int after = inv::countOf(me, item);
        if (ok && after > std::max(0, before)) {
            g_appleFound = i;
            snprintf(m, sizeof m, "chaos: Got Two Apples: \"%s\" (%08X): %d in the inventory now", kAppleNames[i], item, after);
            logLine(m);
            notify("You got two apples");
            return;
        }
    }
    g_appleDead = true;
    logLine("chaos: Got Two Apples: none of the apple names is an item the game gives; off for this session");
    notify("Got Two Apples isn't available in this game yet");
}
bool appleOk() { return !g_appleDead && !g_appleBusy && exists(self()) && getGameVersion() == inv::kBuild; }
void appleStart() {
    g_appleBusy = true;
    if (!postJob(appleJob, nullptr)) g_appleBusy = false;
}

// ---- Spawn Police (v0.10.29: "puts a cop or two right on the player") and Spawn Tanks ("spawns hostile tanks").
// Police: 1-2 officers of the game's ambient police models 2-3 m from you, armed (Basic loadout), at least one star, and
// told to fight you. Tanks: 2 Rhino tanks 45-60 m away, each with a tactical-unit driver told to fight you from it. Both
// go to Clean Up Chaos's leftovers. Worker fiber.
const char* const kCopModels[] = {"s_m_x_bv_policeambient_00", "s_m_x_ca_policeambient_00", "ie_copsc_m_00", "ie_copsc_m_02"};
const char* const kSoldierModels[] = {"s_m_x_ca_tacticalheavy_00", "s_m_x_ca_tacticallight_00", "s_m_x_bv_tacticallight_00",
                                      "s_m_x_bv_policeambient_00"};
constexpr uint64_t kRhino = 0x833F7939ECB6A4E3ull;
bool g_hostileBusy = false;
uint64_t firstPedModel(const char* const* names, int n) {
    for (int i = 0; i < n; ++i) {
        const uint64_t k = modelKey(names[i]);
        if (bool8(vh::invoke<uint64_t>(kIsModelAPed, k)) && loadPedModel(k)) return k;
    }
    return 0;
}
Ped makeHostile(uint64_t key, Vector3 at, float heading, int loadout, bool arm = true) {
    Ped p;
    if (!spawnPed(key, at, heading, &p) || !p.valid() || !exists(p)) return Ped{};
    ENTITY::SET_ENTITY_VISIBLE(p, TRUE);
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(p, TRUE, TRUE);
    fightHard(p);
    if (arm) {  // v0.13.4: tank crews skip this (each gun hand-out waits frames: the tanks came slowly)
        giveLoadout(p, loadout < 0 ? rnd() % 4 : loadout);
        giveRandomGun(p);
    }
    ENTITY::SET_ENTITY_VISIBLE(p, TRUE);
    PED::REGISTER_TARGET(p, self(), TRUE);
    TASK::TASK_COMBAT_PED(p, self(), 0, 0, 0, 0);
    g_leftovers.push_back(p);
    return p;
}
void KEROSENE_CALL policeJob(void*) {
    struct Done { ~Done() { g_hostileBusy = false; } } done;
    const uint64_t key = firstPedModel(kCopModels, int(sizeof kCopModels / sizeof *kCopModels));
    if (!key) { logLine("chaos: Spawn Police: no police model would load"); return; }
    const Ped me = self();
    const int n = 1 + rnd() % 2;
    int made = 0;
    for (int i = 0; i < n; ++i) {
        const Vector3 at = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, vec(i ? 2.5f : -2.5f, 2.f, 0.f));
        if (makeHostile(key, at, ENTITY::GET_ENTITY_HEADING(me) + 180.f, -1).valid()) ++made;
    }
    vh::invoke<void>(kModelNoLongerNeeded, key);
    if (made && PLAYER::GET_PLAYER_WANTED_LEVEL(me) < 1) raiseWanted(1);
    char m[100];
    snprintf(m, sizeof m, "chaos: Spawn Police: %d officer%s (%016llX)", made, made == 1 ? "" : "s", (unsigned long long)key);
    logLine(m);
}
struct TankCrew { Ped d; Vehicle v; double born; };
std::vector<TankCrew> g_tankCrews;
double g_tankNext = 0;
void clearTanks() {
    for (const TankCrew& t : g_tankCrews) {
        if (exists(t.d)) dropEntity(t.d, true);
        if (exists(t.v)) dropEntity(t.v, true);
    }
    g_tankCrews.clear();
}
void tanksTick() {
    if (g_tankCrews.empty() || g_now < g_tankNext) return;
    g_tankNext = g_now + 2.0;
    const Ped me = self();
    if (!exists(me)) return;
    const Vector3 mine = coords(me);
    for (size_t i = 0; i < g_tankCrews.size();) {
        const TankCrew& t = g_tankCrews[i];
        const bool expired = g_now - t.born > 75.0;
        const bool dead = !exists(t.d) || PED::IS_PED_DEAD_OR_DYING(t.d, TRUE) || !exists(t.v) || ENTITY::IS_ENTITY_DEAD(t.v);
        if (expired || dead) {
            if (expired) {
                if (exists(t.d)) dropEntity(t.d, false);
                if (exists(t.v)) dropEntity(t.v, false);
            }
            g_tankCrews[i] = g_tankCrews.back();
            g_tankCrews.pop_back();
        } else {
            ++i;
        }
    }
    for (const TankCrew& t : g_tankCrews) {
        if (g_now - t.born < 3.0) continue;  // 3 s spawn grace before firing
        if (!PED::IS_PED_IN_VEHICLE(t.d, t.v, FALSE, FALSE, FALSE)) continue;
        if (dist(coords(t.v), mine) < 120.f) TASK::TASK_VEHICLE_SHOOT_AT_PED(t.d, me, 20.f);
        else if (!PED::IS_PED_IN_COMBAT(t.d, me)) TASK::TASK_COMBAT_PED(t.d, me, 0, 0, 0, 0);
    }
}
void KEROSENE_CALL tanksJob(void*) {
    struct Done { ~Done() { g_hostileBusy = false; } } done;
    vh::invoke<void>(kRequestModel, kRhino, FALSE);  // v0.13.4: asked for first, so it loads while the crew does
    const uint64_t crew = firstPedModel(kSoldierModels, int(sizeof kSoldierModels / sizeof *kSoldierModels));
    for (int i = 0; i < 160 && !bool8(vh::invoke<uint64_t>(kHasModelLoaded, kRhino)); ++i) WAIT(50);
    if (!bool8(vh::invoke<uint64_t>(kHasModelLoaded, kRhino))) {
        logLine("chaos: Spawn Tanks: the Rhino wouldn't load");
        if (crew) vh::invoke<void>(kModelNoLongerNeeded, crew);
        return;
    }
    const Ped me = self();
    const Vector3 c = coords(me);
    int made = 0;
    const float a0 = frand(0.f, 6.2832f);
    for (int i = 0; i < 4; ++i) {
        const float a = a0 + 1.5708f * float(i) + frand(-0.25f, 0.25f), r = frand(55.f, 75.f);
        const Vector3 probeAt = vec(c.x + std::cos(a) * r, c.y + std::sin(a) * r, c.z + 40.f);
        float z = c.z;
        alignas(16) float found[4] = {}, normal[4] = {};
        if (MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(probeAt, reinterpret_cast<Any>(found), reinterpret_cast<Any>(normal)) && std::isfinite(found[0]))
            z = found[0];
        const Vector3 at = vec(probeAt.x, probeAt.y, z + 1.0f);
        const float heading = std::atan2(-(c.x - at.x), c.y - at.y);  // facing you (radians, v0.13.0)
        Vehicle v;
        if (!spawnVehicle(kRhino, at, heading, &v) || !v.valid() || !exists(v)) continue;
        ENTITY::SET_ENTITY_VISIBLE(v, TRUE);
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(v, TRUE, TRUE);
        VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(v, FALSE, 0, FALSE);
        g_leftovers.push_back(v);
        if (crew) {
            const Ped d = makeHostile(crew, vec(at.x, at.y, at.z + 3.f), heading, -1, false);
            if (d.valid()) {
                PED::SET_PED_INTO_VEHICLE(d, v, -1);
                PED::SET_PED_COMBAT_ATTRIBUTES(d, CB_USE_VEHICLE, TRUE);
                PED::SET_PED_COMBAT_ATTRIBUTES(d, CB_LEAVE_VEHICLES, FALSE);
                PED::SET_PED_COMBAT_ATTRIBUTES(d, CB_DRIVEBYS, TRUE);
                TASK::TASK_COMBAT_PED(d, me, 0, 0, 0, 0);
                g_tankCrews.push_back({d, v, g_now});
            }
        }
        ++made;
    }
    vh::invoke<void>(kModelNoLongerNeeded, kRhino);
    if (crew) vh::invoke<void>(kModelNoLongerNeeded, crew);
    char m[100];
    snprintf(m, sizeof m, "chaos: Spawn Tanks: %d tank%s%s", made, made == 1 ? "" : "s", crew ? "" : " (no crew model loaded: empty)");
    logLine(m);
}
bool hostileOk() { return !g_hostileBusy && exists(self()); }
void hostileStart(bool tanks) {
    if (g_hostileBusy) return;  // v0.14.7: it's still going: this one is the same one
    g_hostileBusy = true;
    if (!postJob(tanks ? tanksJob : policeJob, nullptr)) g_hostileBusy = false;
}

void reinvokeStart();
void noChaosStart();
void voteCancel();  // Re-Invoke Recent Effects, below startEffect
const Effect* const kBuiltIn = nullptr;
const int kBuiltInCount = 0;
std::vector<Effect> kEffects(kBuiltIn, kBuiltIn + kBuiltInCount);
int kCount = int(kEffects.size());
constexpr const char* kUncategorizedMeta = "Uncategorized";
std::vector<char> g_enabled;  // its weight isn't 0
std::vector<char> g_fxOn;     // individual enable toggle in Enable / Disable Effects
std::vector<int> g_weight;
std::vector<std::string> g_metaCatNames;
std::vector<char> g_metaCatOn;  // 1 = Master ON, 0 = Master OFF
std::vector<std::string> g_catNames;
std::vector<int> g_catWeight;
int catIndex(const char* cat) {
    for (size_t k = 0; k < g_catNames.size(); ++k)
        if (g_catNames[k] == cat) return int(k);
    g_catNames.emplace_back(cat);
    g_catWeight.push_back(5);
    return int(g_catNames.size() - 1);
}
std::string lowerAscii(const char* s) {
    std::string r = s ? s : "";
    for (char& ch : r) ch = char(tolower(static_cast<unsigned char>(ch)));
    return r;
}
std::string normalizeMetaCatName(const char* raw) {
    std::string s = raw ? raw : "";
    while (!s.empty() && isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while (!s.empty() && isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    if (s.empty()) return kUncategorizedMeta;
    const std::string low = lowerAscii(s.c_str());
    if (low == "certainly_deadly" || low == "certainly deadly") return "Certainly Deadly";
    if (low == "probably_deadly" || low == "probably deadly" || low == "probly deadly") return "Probably Deadly";
    if (low == "difficult" || low == "hard") return "Difficult";
    if (low == "annoying" || low == "troll") return "Annoying";
    if (low == "harmless") return "Harmless";
    if (low == "screen" || low == "screen_effects" || low == "screen effects") return "Screen Effects";
    if (low == "uncategorized" || low == "none") return kUncategorizedMeta;
    return s;
}
int metaCatIndex(const char* raw) {
    const std::string name = normalizeMetaCatName(raw);
    for (size_t k = 0; k < g_metaCatNames.size(); ++k)
        if (g_metaCatNames[k] == name) return int(k);
    g_metaCatNames.push_back(name);
    g_metaCatOn.push_back(1);
    return int(g_metaCatNames.size() - 1);
}
int findMetaCat(const char* name) {
    const std::string norm = normalizeMetaCatName(name);
    for (size_t k = 0; k < g_metaCatNames.size(); ++k)
        if (g_metaCatNames[k] == norm) return int(k);
    return -1;
}
const char* metaCatDesc(const std::string& name) {
    if (name == "Certainly Deadly")
        return "Effects built to kill you fast or pose near-certain lethal danger (launcher squads, tanks, OHKO, bombs, burning alive).";
    if (name == "Probably Deadly")
        return "High-risk effects that frequently cause deaths, explosions, heavy damage, or hostile chases, though survival is possible.";
    if (name == "Difficult")
        return "Effects that aren't directly lethal on their own, but handicap controls, weapons, movement, driving, or visibility.";
    if (name == "Annoying")
        return "Basically harmless effects that pose little to no real danger, but are plain annoying or interrupt your flow (e.g. Walk Off, Freeze Car).";
    if (name == "Harmless")
        return "Non-lethal chaos: funny visuals, NPC quirks, safe launches, weather, time, vehicle tweaks, and meta modifiers.";
    if (name == "Screen Effects")
        return "Vulkan post-processing screen shaders, camera/display distortions, and full-screen overlays.";
    if (name == kUncategorizedMeta)
        return "Effects that do not set a metaCategory in their .lua file. Toggle them here or add metaCategory = \"...\" in Lua.";
    return "Custom meta-category defined by an effect pack's .lua files.";
}
bool isEffectEnabled(int i) {
    if (i < 0 || i >= kCount || !g_enabled[size_t(i)]) return false;
    if (i < int(g_fxOn.size()) && !g_fxOn[size_t(i)]) return false;
    const int mc = kEffects[size_t(i)].metaCat;
    if (mc >= 0 && mc < int(g_metaCatOn.size()) && !g_metaCatOn[size_t(mc)]) return false;
    return true;
}
int weightOf(int i) {
    if (!isEffectEnabled(i)) return 0;
    return g_weight[size_t(i)] * g_catWeight[size_t(catIndex(kEffects[size_t(i)].category))];
}
// One of pool, each as likely as its weight; -1 if none weighs anything.
int weightedPick(const std::vector<int>& pool) {
    long total = 0;
    for (int i : pool) total += weightOf(i);
    if (total <= 0) return -1;
    long r = long((unsigned(rnd()) << 15 | unsigned(rnd())) % unsigned(total));
    for (int i : pool) {
        r -= weightOf(i);
        if (r < 0) return i;
    }
    return pool.back();
}

// ---- Effect packs ----
// Each pack effect gets a numbered slot; the slot's start / tick / stop / usable (thunks, below) call the pack's own
// inside a fault guard: a pack that faults has that effect switched off for the session, and the game goes on.
struct PackFx {
    ChaosEffect def;
    std::string pack;
    int idx = -1;  // in kEffects
    bool dead = false;
    int lua = -1;  // v0.12.0: an effect from a Lua file (lua_packs.inc): its functions in luapk::g_fx
    std::wstring sound;  // v0.14.6: its sound's full path: the sound file named like its .lua file (luapk::matchSounds)
    std::wstring stem, folder;  // the .lua file it came from (without .lua) and its pack's folder
    bool tickOff = false;       // v0.14.7: its tick errored: no more ticks until it next starts
    int errors = 0;             // v0.14.7: its Lua errors so far (the first 3 are logged)
};
std::vector<PackFx> g_packFx;
void luaStart(int n);
void luaTick(int n, double dt);
void luaStop(int n);
int luaUsable(int n);
constexpr int kPackSlots = 512;  // v0.14.0: was 256 (the built-in effects are a pack now)
std::string g_loadingPack;  // the pack whose ChaosVI_RegisterPack runs now
std::map<std::string, int> g_packGroups;  // conflict names -> groups (1000 up)
int g_packFaults = 0;
// pack.json (v0.13.6): a pack folder may hold pack.json with the pack's name, author, description, version and link,
// shown on Effects by Pack and used by the workshop. Without one the pack is named after its folder. Only these five
// keys are read, each a string; anything else in the file is ignored.
struct PackInfo { std::string folder, name, author, description, version, link, raw; };  // raw: the name before any (folder)
std::vector<PackInfo> g_packInfo;
std::string jsonStr(const std::string& s, const char* key, size_t maxLen) {
    const std::string k = std::string("\"") + key + "\"";
    size_t p = 0;
    while ((p = s.find(k, p)) != std::string::npos) {
        size_t q = p + k.size();
        while (q < s.size() && isspace(uint8_t(s[q]))) ++q;
        if (q >= s.size() || s[q] != ':') { p = q; continue; }
        ++q;
        while (q < s.size() && isspace(uint8_t(s[q]))) ++q;
        if (q >= s.size() || s[q] != '"') return "";
        std::string out;
        for (++q; q < s.size() && s[q] != '"' && out.size() < maxLen; ++q) {
            char c = s[q];
            if (c == '\\' && q + 1 < s.size()) {
                c = s[++q];
                if (c == 'n' || c == 't' || c == 'r') c = ' ';
                else if (c == 'u' && q + 4 < s.size()) {
                    const unsigned v = unsigned(strtoul(s.substr(q + 1, 4).c_str(), nullptr, 16));
                    q += 4;
                    if (v < 0x80) c = char(v);
                    else if (v < 0x800) { out += char(0xC0 | (v >> 6)); c = char(0x80 | (v & 0x3F)); }
                    else { out += char(0xE0 | (v >> 12)); out += char(0x80 | ((v >> 6) & 0x3F)); c = char(0x80 | (v & 0x3F)); }
                }
            }
            if (uint8_t(c) < 0x20) c = ' ';
            out += c;
        }
        return out;
    }
    return "";
}
// The pack's name for a folder: pack.json's "name", or the folder's; made unique (a second pack with the same name gets
// its folder name after it, and no pack may call itself "Chaos VI").
std::string packNameFor(const std::wstring& folder, const char* folderName) {
    for (const PackInfo& pi : g_packInfo)
        if (pi.folder == folderName) return pi.name;
    PackInfo pi;
    pi.folder = folderName;
    std::string js;
    if (FILE* fp = _wfopen((folder + L"pack.json").c_str(), L"rb")) {
        char buf[4096];
        for (size_t got; (got = fread(buf, 1, sizeof buf, fp)) > 0 && js.size() < (64u << 10);) js.append(buf, got);
        fclose(fp);
    }
    if (js.size() >= 3 && js.compare(0, 3, "\xEF\xBB\xBF") == 0) js.erase(0, 3);
    pi.name = jsonStr(js, "name", 48);
    pi.author = jsonStr(js, "author", 48);
    pi.description = jsonStr(js, "description", 400);
    pi.version = jsonStr(js, "version", 16);
    pi.link = jsonStr(js, "link", 200);
    while (!pi.name.empty() && pi.name.back() == ' ') pi.name.pop_back();
    if (pi.name.empty()) pi.name = folderName;
    pi.raw = pi.name;
    // v0.14.0: reserve the built-in pack name "ChaosVI Originals" for its own folder
    bool clash = _stricmp(pi.name.c_str(), "ChaosVI Originals") == 0 && _stricmp(folderName, "ChaosVI Originals") != 0;
    for (const PackInfo& o : g_packInfo) clash = clash || _stricmp(o.name.c_str(), pi.name.c_str()) == 0;
    if (clash) pi.name += std::string(" (") + folderName + ")";
    if (!js.empty()) {
        char m[300];
        snprintf(m, sizeof m, "chaos: pack %s: pack.json: \"%s\"%s%s%s%s", folderName, pi.name.c_str(), pi.author.empty() ? "" : " by ",
                 pi.author.c_str(), pi.version.empty() ? "" : " v", pi.version.c_str());
        logLine(m);
    }
    g_packInfo.push_back(pi);
    return pi.name;
}
const PackInfo* packInfoNamed(const std::string& name) {
    for (const PackInfo& pi : g_packInfo)
        if (pi.name == name) return &pi;
    return nullptr;
}
void KEROSENE_CALL onPackVersion(void* u, char* out, uint32_t n) {
    const size_t k = size_t(reinterpret_cast<intptr_t>(u));
    snprintf(out, n, "%s", k < g_packInfo.size() && !g_packInfo[k].version.empty() ? ("v" + g_packInfo[k].version).c_str() : "");
}
int guardedVoid(void (*f)()) {
    return sehGuard([&]() { f(); }) ? 1 : 0;
}
int guardedTickCall(void (*f)(double), double dt) {
    return sehGuard([&]() { f(dt); }) ? 1 : 0;
}
int guardedUsable(int (*f)()) {
    int r = 0;
    return sehGuard([&]() { r = f() ? 1 : 0; }) ? r : -1;
}
void packFault(int n, const char* where) {
    PackFx& p = g_packFx[size_t(n)];
    if (p.dead) return;
    p.dead = true;
    ++g_packFaults;
    if (p.idx >= 0) g_enabled[size_t(p.idx)] = 0;
    char m[240];
    snprintf(m, sizeof m, "chaos: pack %s: %s faulted in %s: switched off until the game restarts", p.pack.c_str(), p.def.name, where);
    logLine(m);
}
template <int N> struct PackThunk {
    static void start() {
        if (N < int(g_packFx.size()) && !g_packFx[N].dead && g_packFx[N].lua >= 0) return luaStart(N);
        if (N < int(g_packFx.size()) && !g_packFx[N].dead && g_packFx[N].def.start && !guardedVoid(g_packFx[N].def.start)) packFault(N, "start");
    }
    static void tick(double dt) {
        if (N < int(g_packFx.size()) && !g_packFx[N].dead && g_packFx[N].lua >= 0) return luaTick(N, dt);
        if (N < int(g_packFx.size()) && !g_packFx[N].dead && g_packFx[N].def.tick && !guardedTickCall(g_packFx[N].def.tick, dt)) packFault(N, "tick");
    }
    static void stop() {
        if (N < int(g_packFx.size()) && !g_packFx[N].dead && g_packFx[N].lua >= 0) return luaStop(N);
        if (N < int(g_packFx.size()) && !g_packFx[N].dead && g_packFx[N].def.stop && !guardedVoid(g_packFx[N].def.stop)) packFault(N, "stop");
    }
    static bool usable() {
        if (N >= int(g_packFx.size()) || g_packFx[N].dead) return false;
        if (g_packFx[N].lua >= 0) return luaUsable(N) > 0;  // an error switches it off (luapk::fault)
        if (!g_packFx[N].def.usable) return true;
        const int r = guardedUsable(g_packFx[N].def.usable);
        if (r < 0) packFault(N, "usable");
        return r > 0;
    }
};
struct ThunkSet { void (*start)(); void (*tick)(double); void (*stop)(); bool (*usable)(); };
template <int... I> constexpr std::array<ThunkSet, sizeof...(I)> makeThunks(std::integer_sequence<int, I...>) {
    return {{ThunkSet{&PackThunk<I>::start, &PackThunk<I>::tick, &PackThunk<I>::stop, &PackThunk<I>::usable}...}};
}
const std::array<ThunkSet, kPackSlots> kThunks = makeThunks(std::make_integer_sequence<int, kPackSlots>{});

const char* keep(const std::string& text) { return _strdup(text.c_str()); }  // for as long as the plugin is loaded
int packAdd(const ChaosEffect* d) {
    char m[240];
    const char* why = nullptr;
    if (!d || !d->name || !*d->name || !d->category || !*d->category) why = "no name or category";
    else if (d->length < CHAOS_INSTANT || d->length > CHAOS_META) why = "length isn't instant, short, long or meta";
    else if (!d->start && !d->tick) why = "no start or tick";
    else if (effectIndexByName(d->name) >= 0) why = "an effect of that name is already there";
    else if (int(g_packFx.size()) >= kPackSlots) why = "too many pack effects (512 in all)";
    if (why) {
        snprintf(m, sizeof m, "chaos: pack %s: effect %s refused: %s", g_loadingPack.c_str(), d && d->name ? d->name : "(no name)", why);
        logLine(m);
        return 0;
    }
    const int n = int(g_packFx.size());
    PackFx p;
    p.def = *d;
    p.pack = g_loadingPack;
    p.idx = kCount;
    g_packFx.push_back(p);
    int group = 0;  // G_NONE
    // v0.14.1: conflict names shared with Chaos VI's own groups, so a pack effect and a built-in one that clash never run together.
    static const struct { const char* name; int group; } kNamed[] = {
        {"player size", G_SIZE}, {"game speed", G_SPEED}, {"gravity", G_GRAVITY}, {"weather", G_WEATHER}, {"clock", G_CLOCK},
        {"peds", G_PEDS}, {"float", G_FLOAT}, {"player visibility", G_PLAYER_VIS}, {"god mode", G_PLAYER_GOD},
        {"vehicle exit", G_EJECT}, {"body swap", G_MORPH}, {"camera", G_CAMERA}, {"crowd size", G_CROWD_SIZE},
        {"screen", G_FILTER}, {"head", G_HEAD}, {"chaos speed", G_META_SPEED}, {"effect duration", G_META_LEN},
        {"effect count", G_META_MULTI}};
    bool named = false;
    if (d->conflict) for (const auto& k : kNamed) if (_stricmp(d->conflict, k.name) == 0) { group = k.group; named = true; break; }
    if (named) {
    } else if (d->conflict && *d->conflict) {
        auto it = g_packGroups.find(d->conflict);
        if (it == g_packGroups.end()) it = g_packGroups.emplace(d->conflict, 1000 + int(g_packGroups.size())).first;
        group = it->second;
    }
    static const int lens[] = {L_INSTANT, L_SHORT, L_LONG, L_META};
    std::string desc = d->desc && *d->desc ? d->desc : "An effect from a pack.";
    if (g_loadingPack != "Chaos VI") desc += " (Pack: " + g_loadingPack + ")";
    Effect e{keep(d->name), keep(desc), keep(d->category), lens[d->length], group, kThunks[size_t(n)].usable,
             kThunks[size_t(n)].start, kThunks[size_t(n)].tick, kThunks[size_t(n)].stop,
             d->duration > 0.f ? d->duration : 0.f, metaCatIndex(d->metaCat)};
    kEffects.push_back(e);
    kCount = int(kEffects.size());
    return 1;
}
// v0.14.0: C++ pack DLLs (0.11.1-0.13.6) are no longer loaded; every effect comes from the Lua packs in
// mods\ChaosVI\effects\<pack>\, the built-in ones from effects\Chaos VI\ (lua_packs.inc).
void loadPacks() {
    const std::wstring modRoot = menu::pluginDir() + L"ChaosVI/effects/";
    const std::wstring dataRoot = menu::dataDir() + L"ChaosVI/effects/";
    createDirW(menu::dataDir() + L"ChaosVI");
    createDirW(dataRoot);
    createDirW(menu::dataDir() + L"ChaosVI/sounds");  // v0.14.5: where your activate.mp3 goes
    if (!pathExistsW(modRoot + L"ChaosVI Originals") && !pathExistsW(dataRoot + L"ChaosVI Originals") &&
        !pathExistsW(modRoot + L"Chaos VI") && !pathExistsW(dataRoot + L"Chaos VI"))
        logLine("chaos: effects/ChaosVI Originals is missing: Chaos VI's original effects won't be there");
}
#include "lua_packs.inc"  // v0.12.0: effect packs written in Lua

bool g_paused = false;
struct Active {
    int idx;
    double end, length;
};
std::vector<Active> g_active;
struct Recent {
    int idx;
    double at;
    int owner = -1;  // v0.14.3: the effect that really ran (a fake shows as another): chaos.reveal replaces its line
};
std::vector<Recent> g_recent;  // instant effects, shown for 90 s (v0.13.5; was 5 s), the newest 12
int g_lastIdx = -1;

bool isMeta(int i) { return strcmp(kEffects[i].category, "Meta") == 0; }
int effectIndex(const char* name) {
    for (int i = 0; i < kCount; ++i)
        if (strcmp(kEffects[i].name, name) == 0) return i;
    return -1;
}
int effectIndexByName(const char* name) { return effectIndex(name); }
bool isActive(int i) {
    for (const Active& a : g_active)
        if (a.idx == i) return true;
    return false;
}
bool groupBusy(int g) {
    if (g == G_NONE) return false;
    for (const Active& a : g_active)
        if (kEffects[a.idx].group == g) return true;
    return false;
}
bool isTeleportEffect(const Effect& e) {
    if (e.category && strcmp(e.category, "Teleport") == 0) return true;
    if (e.name && strstr(e.name, "Teleport") != nullptr) return true;
    return false;
}
bool isCutsceneDisruptive(const Effect& e) {
    if (isTeleportEffect(e) || !e.name) return true;
    static const char* const kBlocked[] = {
        "Boomazoom", "Random Vehicle", "Remove Current Vehicle", "Detonate Current Vehicle",
        "Ejector Seat", "Teleport Into Nearby Vehicle", "Musical Chairs", "Locked In",
        "Yeet", "Sideways Yeet", "Ragdoll", "Take a Piss", "Animal Planet",
        "1HP", "Take Damage", "1% Chance of Death", "Ignite Player",
        "Stop", "Invert Current Velocity", "Wrong Way", "Freeze Car",
        "Public Transport", "YELLOW CAR", "Euro Truck Simulator", "Attach to Nearest Car",
        "There Aren't Cougars in Missions",
        "Slow Motion", "Bullet Time", "Superhot", "Random Game Speed",
        "San Andreas Car Camera", "GTA 2", "Spin Cam", "Quake Pro", "Sick Cam",
        "Goodbye", "Zoom Zoom Cam", "Forced Look Behind", "First Person",
        "Zero Gravity", "Low Gravity", "Anti-Gravity Zone",
        "Ped Rain", "Vehicle Rain", "Animal Rain",
        "Fake Crash", "Autorun", "Forced Walk", "Forced Aim", "Lag",
        "Spawn Police", "Spawn Tanks", "Spawn Tug", "Spawn Jet", "Spawn Dumptruck", "Need a Taxi"
    };
    for (const char* n : kBlocked)
        if (strcmp(e.name, n) == 0) return true;
    return false;
}
bool canStart(int i) {
    const Effect& e = kEffects[i];
    if (g_noChaos && !isMeta(i)) return false;  // No Chaos: nothing at all
    if (inCutscene() && isCutsceneDisruptive(e)) return false;
    return true;
}

void stopOne(size_t k) {
    const int idx = g_active[k].idx;
    const Effect& e = kEffects[idx];
    const double t0 = perf::ms();
    if (e.stop && !g_paused) e.stop();  // paused: it was stopped already
    perf::slow("stopping", e.name, perf::ms() - t0);
    perf::end(idx, e.name);
    g_active.erase(g_active.begin() + long(k));
}

void setPaused(bool on) {
    if (on == g_paused) return;
    for (const Active& a : g_active) {  // pausing stops each running effect; resuming starts it again
        const Effect& e = kEffects[a.idx];
        if (on && e.stop) e.stop();
        if (!on && e.start) e.start();
    }
    g_paused = on;
    notify(on ? "Chaos paused" : "Chaos resumed");
    logLine(on ? "chaos: paused (running effects stopped, timers hold)" : "chaos: resumed (running effects started again)");
}

void stopAll() {
    g_cancelling = true;
    while (!g_active.empty()) stopOne(g_active.size() - 1);
    g_paused = false;  // v0.14.7: a pause ends with them (they were stopped when it began)
    if (g_gravOn) gravHelper(1.f);        // v0.14.0: in case a Lua effect's stop didn't get to it
    if (g_weatherBefore) weatherRelease();
    g_noPause = false;
    peeStop();  // Take a Piss is instant now (v0.10.22): one still waiting for its turn ends here
    zooStop();
    chaos_water_mode(0, nullptr);
    chaos_textureless_mode(false);
    chaos_fps_limit(0);
    luapk::runStopAll();  // v0.14.5: rains, sizes, Locked In... still on
    g_cancelling = false;
    g_recent.clear();
}

void noChaosStart() {
    g_noChaos = true;
    g_cancelling = true;
    for (size_t k = g_active.size(); k-- > 0;)
        if (!isMeta(g_active[k].idx)) stopOne(k);
    peeStop();
    g_cancelling = false;
    voteCancel();
    logLine("chaos: No Chaos: effects stopped, timer paused");
}

bool g_actSound = true;
int g_soundVol = 80;            // percent
std::vector<char> g_fxSound;    // each effect's own sound on (1) or off; only effects with one have a row
std::vector<KeroItem> g_soundRow;
std::wstring defaultSound() {
    static const wchar_t* const kExt[] = {L"mp3", L"ogg", L"wav", L"flac"};
    for (const wchar_t* x : kExt) {
        const std::wstring dp = menu::dataDir() + L"ChaosVI/sounds/activate." + x;
        if (pathExistsW(dp) && !isDirW(dp)) return dp;
        const std::wstring mp = menu::pluginDir() + L"ChaosVI/sounds/activate." + x;
        if (pathExistsW(mp) && !isDirW(mp)) return mp;
    }
    return L"";
}
void playActivation(int i) {
    if (!g_actSound || g_soundVol <= 0) return;
    std::wstring path;
    for (const PackFx& p : g_packFx)
        if (p.idx == i && !p.sound.empty() && (size_t(i) >= g_fxSound.size() || g_fxSound[size_t(i)])) path = p.sound;
    if (path.empty()) path = defaultSound();
    if (path.empty()) return;
    soundSafe();
    const int r = cvi_audio_play(path.c_str(), float(g_soundVol) / 100.f);
    static int logged = 0;
    if (r != 0 && logged < 5) {
        ++logged;
        char m[MAX_PATH + 120];
        const std::string f = normPathW(path);
        snprintf(m, sizeof m, "chaos: sound: %s (%s)", r == -1 ? "no sound device" : r == -2 ? "16 already playing" : "couldn't play the file", f.c_str());
        logLine(m);
    }
}
void previewSound(const std::wstring& path) {
    if (menu::g_open && !path.empty() && g_soundVol > 0 && soundSafe()) cvi_audio_play(path.c_str(), float(g_soundVol) / 100.f);
}
void KEROSENE_CALL onActSound(void*, int32_t v) {
    g_actSound = v != 0;
    if (g_actSound) previewSound(defaultSound());
}
void KEROSENE_CALL onSoundVol(void*, int32_t v) {
    g_soundVol = std::max(0, std::min(100, int(v)));
    if (g_actSound) previewSound(defaultSound());
}
void KEROSENE_CALL onFxSound(void* user, int32_t v) {
    const size_t i = size_t(reinterpret_cast<intptr_t>(user));
    if (i < g_fxSound.size()) g_fxSound[i] = v != 0;
    if (v)
        for (const PackFx& p : g_packFx)
            if (p.idx == int(i) && !p.sound.empty()) previewSound(p.sound);
}
void startEffect(int i) {
    if (i < 0 || i >= kCount) return;
    const Effect& e = kEffects[i];
    if (!canStart(i)) return;  // No Chaos
    if (g_paused) setPaused(false);  // v0.14.7: an effect started by hand (list, hotkey, vote) ends a pause first
    for (Active& a : g_active)
        if (a.idx == i) {  // v0.14.7: already running: its timer starts over (as in Chaos Mod V)
            a.end = g_now + a.length;
            playActivation(i);
            char msg[160];
            snprintf(msg, sizeof msg, "Chaos: %s (again: its timer starts over)", e.name);
            logLine(msg);
            return;
        }
    g_shownAs = -1;
    const double t0 = perf::ms();
    if (e.start) e.start();
    perf::slow("starting", e.name, perf::ms() - t0);
    playActivation(i);
    g_lastIdx = i;
    const int shown = g_shownAs >= 0 ? g_shownAs : i;  // a fake shows as the effect it pretends to be
    g_shownAs = -1;
    char msg[160];
    snprintf(msg, sizeof msg, "Chaos: %s", kEffects[shown].name);
    if (!g_overlay) notify(msg);
    if (shown != i) snprintf(msg, sizeof msg, "Chaos: %s (shown as %s)", e.name, kEffects[shown].name);
    logLine(msg);
    if (!isMeta(i)) {
        g_history.push_back(i);
        if (g_history.size() > 10) g_history.erase(g_history.begin());
    }
    if (e.len != L_INSTANT) {
        double len = e.duration > 0.f
            ? double(e.duration)
            : (e.len == L_SHORT ? g_shortSecs : e.len == L_LONG ? g_longSecs : g_metaSecs > 0 ? g_metaSecs : g_longSecs);
        if (e.len != L_META) len *= g_lenMul;
        len = std::max(1.0, len);
        g_active.push_back({i, g_now + len, len});
        perf::begin(i, e.name);
    } else {
        g_recent.push_back({shown, g_now, i});
    }
}

// A random enabled effect that can start now (not the last one, not a meta), or -1.
int pickRandom() {
    struct T { double t0 = perf::ms(); ~T() { perf::slow("picking an effect", nullptr, perf::ms() - t0); } } timing;
    std::vector<int> pool;
    for (int i = 0; i < kCount; ++i)
        if (isEffectEnabled(i) && i != g_lastIdx && !isMeta(i) && canStart(i)) pool.push_back(i);
    return pool.empty() ? -1 : weightedPick(pool);
}
// Re-Invoke Recent Effects: the last three (not this one) started again, those that can start now.
void reinvokeStart() {
    std::vector<int> last;
    for (auto it = g_history.rbegin(); it != g_history.rend() && last.size() < 3; ++it)
        if (std::find(last.begin(), last.end(), *it) == last.end()) last.push_back(*it);
    for (int i : last)
        if (isEffectEnabled(i) && canStart(i)) startEffect(i);
}
// Meta timer: a random enabled meta that can start now.
void triggerMeta() {
    std::vector<int> pool;
    for (int i = 0; i < kCount; ++i)
        if (isEffectEnabled(i) && isMeta(i) && canStart(i)) pool.push_back(i);
    const int pick = pool.empty() ? -1 : weightedPick(pool);
    if (pick >= 0) startEffect(pick);
}

void triggerRandom() {
    const int i = pickRandom();
    if (i < 0) {
        notify("Chaos: no effects to pick from (give some a weight)");
        return;
    }
    startEffect(i);
}

// ---------------------------------------------------------------------------------------------------------------
// Twitch voting: chat picks the next effect by typing 1, 2, 3 or 4 (4: a random one), as GTA V's Chaos Mod does.
// Chat is read anonymously over Twitch's IRC gateway: no login and no token. The only things sent are a made-up guest
// name (justinfanNNNNN, Twitch's read-only guest login) and the channel to join. Plain IRC on port 6667, so the chat
// itself isn't encrypted on the way in; it's public chat anyway.
//
// The reader is a thread of its own. It holds a reference to this DLL while it runs, and stops (freeing it) within
// a quarter of a second once the tick stops beating, so an unload or reload can't pull the code out from under it.
// ---------------------------------------------------------------------------------------------------------------
std::atomic<bool> g_chatWanted{false};   // voting on and a channel set
std::atomic<bool> g_chatStop{false};     // shutdown
std::atomic<bool> g_chatRunning{false};  // the thread is alive
std::atomic<int> g_chatState{0};         // 0 idle, 1 connecting, 2 connected, 3 failed (trying again shortly)
std::atomic<int> g_chatGen{0};           // bumped when the channel changes: reconnect
std::atomic<uint32_t> g_heartbeat{0};    // GetTickCount of the last tick
std::mutex g_chatMx;
std::string g_channel;                              // guarded by g_chatMx
std::vector<std::pair<std::string, int>> g_chatIn;  // guarded: (viewer, number typed)

bool chatAlive() { return !g_chatStop && GetTickCount() - g_heartbeat.load() < 2000; }

bool sendAll(SOCKET s, const char* p, int n) {
    while (n > 0) {
        const int k = send(s, p, n, MSG_NOSIGNAL);
        if (k <= 0) return false;
        p += k;
        n -= k;
    }
    return true;
}

void chatLine(const std::string& line, SOCKET s) {
    if (line.compare(0, 4, "PING") == 0) {
        const std::string pong = "PONG" + line.substr(4) + "\r\n";
        sendAll(s, pong.c_str(), int(pong.size()));
        return;
    }
    if (line.find(" 001 ") != std::string::npos) g_chatState = 2;
    // :viewer!viewer@viewer.tmi.twitch.tv PRIVMSG #channel :message
    if (line.empty() || line[0] != ':') return;
    const size_t bang = line.find('!'), cmd = line.find(" PRIVMSG #");
    if (bang == std::string::npos || cmd == std::string::npos || bang > cmd) return;
    const size_t colon = line.find(" :", cmd + 10);
    if (colon == std::string::npos) return;
    std::string text = line.substr(colon + 2);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.pop_back();
    size_t i = 0;
    while (i < text.size() && (text[i] == ' ' || text[i] == '#')) ++i;
    if (text.size() - i != 1 || text[i] < '1' || text[i] > '8') return;  // 1-4 or 5-8, by round
    std::lock_guard<std::mutex> lock(g_chatMx);
    if (g_chatIn.size() < 5000) g_chatIn.emplace_back("tw:" + line.substr(1, bang - 1), text[i] - '0');
}

// One connection, until it drops, the channel changes, voting is switched off or we're told to stop.
void syncBridgeConfig();

void chatSession() {
    syncBridgeConfig();
    std::string chan;
    {
        std::lock_guard<std::mutex> lock(g_chatMx);
        chan = g_channel;
    }
    const int gen = g_chatGen;
    auto keepGoing = [&] { return chatAlive() && g_chatWanted && gen == g_chatGen; };
    g_chatState = 1;
    SOCKET s = INVALID_SOCKET;
    {
        int bridged = chaos_bridge_connect_twitch();
        if (bridged >= 0) {
            s = bridged;
        }
    }
    if (s == INVALID_SOCKET) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    if (getaddrinfo("irc.chat.twitch.tv", "6667", &hints, &res) != 0 || !res) {
        g_chatState = 3;
        return;
    }
    for (addrinfo* a = res; a && s == INVALID_SOCKET && keepGoing(); a = a->ai_next) {
        SOCKET t = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (t == INVALID_SOCKET) continue;
        u_long nb = 1;
        ioctlsocket(t, FIONBIO, &nb);
        connect(t, a->ai_addr, int(a->ai_addrlen));
        bool ok = false;
        for (int i = 0; i < 40 && keepGoing(); ++i) {  // up to 10 s, a quarter second at a time
            pollfd pfd{t, POLLOUT, 0};
            const int r = poll(&pfd, 1, 250);
            if (r > 0) {
                int soErr = 0;
                socklen_t soLen = sizeof soErr;
                ok = (pfd.revents & POLLOUT) != 0 && !(pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) &&
                     getsockopt(t, SOL_SOCKET, SO_ERROR, &soErr, &soLen) == 0 && soErr == 0;
                break;
            }
            if (r < 0 && errno != EINTR) break;
        }
        if (ok) {
            nb = 0;
            ioctlsocket(t, FIONBIO, &nb);
            s = t;
        } else {
            closesocket(t);
        }
    }
    freeaddrinfo(res);
    }
    if (s == INVALID_SOCKET) {
        g_chatState = keepGoing() ? 3 : 0;
        return;
    }
    char hello[160];
    snprintf(hello, sizeof hello, "NICK justinfan%u\r\nJOIN #%s\r\n", 10000u + GetTickCount() % 89999u, chan.c_str());
    bool fine = sendAll(s, hello, int(strlen(hello)));
    std::string buf;
    char tmp[4096];
    while (fine && keepGoing()) {
        pollfd pfd{s, POLLIN, 0};
        const int n = poll(&pfd, 1, 250);
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (n == 0) continue;
        const int k = recv(s, tmp, sizeof tmp, 0);
        if (k <= 0) break;
        buf.append(tmp, size_t(k));
        if (buf.size() > 65536) buf.clear();
        size_t p;
        while ((p = buf.find("\r\n")) != std::string::npos) {
            chatLine(buf.substr(0, p), s);
            buf.erase(0, p + 2);
        }
    }
    closesocket(s);
    g_chatState = keepGoing() ? 3 : 0;
}

void chatThread() {
    while (chatAlive()) {
        if (!g_chatWanted) {
            g_chatState = 0;
            Sleep(250);
            continue;
        }
        const int gen = g_chatGen;
        chatSession();
        for (int i = 0; i < 20 && g_chatState == 3 && chatAlive() && gen == g_chatGen; ++i) Sleep(250);  // 5 s
    }
    g_chatState = 0;
    g_chatRunning = false;
}

std::mutex g_thrMx;
std::thread g_chatThread, g_owncastThread, g_srvThread;

void ensureThread(std::atomic<bool>& running, std::thread& slot, void (*fn)()) {
    std::lock_guard<std::mutex> lk(g_thrMx);
    if (running || g_chatStop) return;
    if (slot.joinable()) slot.join();
    running = true;
    slot = std::thread(fn);
}

// ---------------------------------------------------------------------------------------------------------------
// Stream server: 127.0.0.1:9091, the port GTA V Chaos Mod's voting overlay uses, so the OBS browser sources made for
// V work here unchanged. Only this PC can reach it (bound to 127.0.0.1).
//   ws://127.0.0.1:9091         overlays: {"request":"CREATE"}, then "UPDATE" with voteOptions / totalVotes, then "END"
//                               (Chaos Mod V's messages; END also carries "winner", which V's overlays ignore)
//   http://127.0.0.1:9091/      Chaos VI's own overlay page, for an OBS browser source
// ---------------------------------------------------------------------------------------------------------------
std::atomic<bool> g_srvWanted{false}, g_srvRunning{false};
std::atomic<int> g_srvState{0};  // 0 off, 1 listening, 3 port in use (another program has it)
std::atomic<int> g_srvPort{9091};  // Overlay Port: 9091 (Chaos Mod V's) or 1024-65535
std::atomic<bool> g_owncastOn{false}, g_owncastWanted{false}, g_owncastRunning{false};
std::atomic<bool> g_fallbackGithubProxy{false}, g_wantBridgeHttp{false};
std::atomic<int> g_owncastState{0};  // 0 idle, 1 connecting, 2 connected, 3 failed/retrying, 4 needs access token
std::atomic<int> g_owncastGen{0};
std::string g_owncastUrl, g_owncastToken; // guarded by g_chatMx
std::vector<std::string> g_wsOut;         // guarded: messages for every overlay
std::string g_wsCreate, g_wsLast;         // guarded: what an overlay that connects mid-vote is sent first
void owncastThread();

inline bool vkcaptureEnvOn() {
    const char* v = getenv("OBS_VKCAPTURE");
    return v && v[0] && strcmp(v, "0") != 0 && _stricmp(v, "false") != 0;
}

inline void parseUrlHostPort(const std::string& url, std::string& hostOut, int& portOut) {
    hostOut.clear();
    portOut = 0;
    if (url.empty()) return;
    bool isHttps = true;
    size_t pos = 0;
    if (_strnicmp(url.c_str(), "https://", 8) == 0) {
        pos = 8;
        isHttps = true;
    } else if (_strnicmp(url.c_str(), "http://", 7) == 0) {
        pos = 7;
        isHttps = false;
    } else {
        const size_t sep = url.find("://");
        if (sep != std::string::npos) return;
    }
    const size_t end = url.find_first_of("/?#", pos);
    std::string auth = (end == std::string::npos) ? url.substr(pos) : url.substr(pos, end - pos);
    if (auth.find('@') != std::string::npos) return;
    if (auth.empty()) return;
    if (auth.front() == '[') {
        const size_t rb = auth.find(']');
        if (rb == std::string::npos || rb <= 1) return;
        hostOut = auth.substr(1, rb - 1);
        if (rb + 1 < auth.size()) {
            if (auth[rb + 1] != ':') { hostOut.clear(); return; }
            portOut = atoi(auth.substr(rb + 2).c_str());
        } else {
            portOut = isHttps ? 443 : 80;
        }
    } else {
        const size_t colon = auth.rfind(':');
        if (colon != std::string::npos) {
            if (auth.find(':') != colon) return;
            hostOut = auth.substr(0, colon);
            portOut = atoi(auth.substr(colon + 1).c_str());
        } else {
            hostOut = auth;
            portOut = isHttps ? 443 : 80;
        }
    }
    if (hostOut.empty() || portOut < 1 || portOut > 65535) {
        hostOut.clear();
        portOut = 0;
    }
}

void syncBridgeConfig() {
    std::string ocUrl;
    {
        std::lock_guard<std::mutex> lock(g_chatMx);
        ocUrl = g_owncastUrl;
    }
    std::string ocHost;
    int ocPort = 0;
    if (g_owncastWanted) {
        parseUrlHostPort(ocUrl, ocHost, ocPort);
    }
    const int httpPort = (g_srvWanted && g_wantBridgeHttp) ? g_srvPort.load() : 0;
    chaos_bridge_set_state(vkcaptureEnvOn() ? 1 : 0, g_chatWanted ? 1 : 0, httpPort,
                           g_fallbackGithubProxy ? 1 : 0, ocHost.empty() ? nullptr : ocHost.c_str(), ocPort);
}

void sha1(const uint8_t* data, size_t len, uint8_t out[20]) {
    uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    std::vector<uint8_t> m(data, data + len);
    m.push_back(0x80);
    while (m.size() % 64 != 56) m.push_back(0);
    const uint64_t bits = uint64_t(len) * 8;
    for (int i = 7; i >= 0; --i) m.push_back(uint8_t(bits >> (i * 8)));
    for (size_t off = 0; off < m.size(); off += 64) {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i)
            w[i] = uint32_t(m[off + 4 * i]) << 24 | uint32_t(m[off + 4 * i + 1]) << 16 | uint32_t(m[off + 4 * i + 2]) << 8 |
                   uint32_t(m[off + 4 * i + 3]);
        for (int i = 16; i < 80; ++i) {
            const uint32_t x = w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16];
            w[i] = (x << 1) | (x >> 31);
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999u; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
            const uint32_t t = ((a << 5) | (a >> 27)) + f + e + k + w[i];
            e = d; d = c; c = (b << 30) | (b >> 2); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    for (int i = 0; i < 5; ++i)
        for (int j = 0; j < 4; ++j) out[4 * i + j] = uint8_t(h[i] >> (24 - 8 * j));
}

std::string base64(const uint8_t* p, size_t n) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string o;
    for (size_t i = 0; i < n; i += 3) {
        const uint32_t v = uint32_t(p[i]) << 16 | (i + 1 < n ? uint32_t(p[i + 1]) << 8 : 0u) | (i + 2 < n ? p[i + 2] : 0u);
        o += t[(v >> 18) & 63];
        o += t[(v >> 12) & 63];
        o += i + 1 < n ? t[(v >> 6) & 63] : '=';
        o += i + 2 < n ? t[v & 63] : '=';
    }
    return o;
}

std::string wsAccept(const std::string& key) {
    const std::string s = key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    uint8_t d[20];
    sha1(reinterpret_cast<const uint8_t*>(s.data()), s.size(), d);
    return base64(d, 20);
}

std::string cleanText(const std::string& s, size_t max) {
    std::string o;
    for (char c : s)
        if (c >= 32 && c < 127 && c != '"' && c != '\\' && o.size() < max) o += c;
    return o;
}

// The overlay page: Chaos VI's look (pink and blue) on Chaos Mod V's messages. A browser source in OBS:
// http://127.0.0.1:9091/ (width 520, height 400).
const char* const kOverlayHtml = R"HTML(<!DOCTYPE html>
<html><head><meta charset="utf-8"><title>Chaos VI Vote</title>
<style>
body{margin:0;overflow:hidden;background:transparent;font-family:'Segoe UI',Arial,sans-serif}
#box{width:480px;padding:16px;color:#fff;opacity:0;transition:opacity .4s}
#box.on{opacity:1}
#title{font-size:30px;font-weight:900;color:#ff4fa3;text-shadow:3px 3px 0 #000;letter-spacing:1px}
#title span{color:#3da5ff;font-size:16px;font-weight:700;margin-left:8px}
.opt{position:relative;margin-top:10px;height:44px;background:rgba(20,20,30,.85);border:2px solid #3da5ff;border-radius:10px;overflow:hidden}
.bar{position:absolute;left:0;top:0;bottom:0;width:0;background:linear-gradient(90deg,#ff4fa3,#3da5ff);transition:width .3s ease-out}
.txt{position:absolute;inset:0;display:flex;align-items:center;justify-content:space-between;padding:0 14px;font-size:20px;font-weight:700;text-shadow:2px 2px 3px #000}
.num{color:#ff4fa3;margin-right:10px}
.win{border-color:#ff4fa3;box-shadow:0 0 18px #ff4fa3}
#total{margin-top:8px;font-size:15px;color:#ccc;text-shadow:1px 1px 2px #000}
</style></head><body>
<div id="box"><div id="title">CHAOS VI <span>vote in chat</span></div><div id="opts"></div><div id="total"></div></div>
<script>
const box=document.getElementById('box'),opts=document.getElementById('opts'),total=document.getElementById('total');
let last=null,hideTimer=null;
function draw(d,winner){
  if(opts.children.length!==d.voteOptions.length){opts.innerHTML='';
    d.voteOptions.forEach(()=>{const e=document.createElement('div');e.className='opt';
      e.innerHTML='<div class="bar"></div><div class="txt"><span><span class="num"></span><span class="lbl"></span></span><span class="cnt"></span></div>';
      opts.appendChild(e);});}
  d.voteOptions.forEach((o,i)=>{const e=opts.children[i];
    e.querySelector('.num').textContent=o.matches[0];e.querySelector('.lbl').textContent=o.label;
    const pct=d.totalVotes>0?Math.round(o.value/d.totalVotes*100):0;
    e.querySelector('.cnt').textContent=pct+'%';e.querySelector('.bar').style.width=pct+'%';
    e.classList.toggle('win',winner===i);});
  total.textContent='Total votes: '+d.totalVotes;
}
function connect(){
  const ws=new WebSocket('ws://'+(location.host||'127.0.0.1:9091'));
  ws.onmessage=ev=>{const d=JSON.parse(ev.data);
    if(d.request==='CREATE'){clearTimeout(hideTimer);opts.innerHTML='';box.classList.add('on');}
    else if(d.request==='UPDATE'){clearTimeout(hideTimer);last=d;draw(d,-1);box.classList.add('on');}
    else if(d.request==='END'){if(last&&d.winner!==undefined)draw(last,d.winner);
      hideTimer=setTimeout(()=>box.classList.remove('on'),2500);}};
  ws.onclose=()=>{box.classList.remove('on');setTimeout(connect,2000);};
}
connect();
</script></body></html>)HTML";

struct Conn {
    SOCKET s;
    bool ws;
    std::string in;
    uint64_t openedAt = 0;
};

void httpReply(SOCKET s, const char* status, const char* type, const std::string& body) {
    char head[256];
    snprintf(head, sizeof head,
             "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %d\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n",
             status, type, int(body.size()));
    sendAll(s, head, int(strlen(head)));
    sendAll(s, body.data(), int(body.size()));
}

bool wsSend(SOCKET s, const std::string& msg) {
    std::string f;
    f += char(0x81);  // a whole text frame
    if (msg.size() < 126) {
        f += char(msg.size());
    } else if (msg.size() < 65536) {
        f += char(126);
        f += char(msg.size() >> 8);
        f += char(msg.size() & 0xFF);
    } else {
        return true;  // never this big
    }
    f += msg;
    return sendAll(s, f.data(), int(f.size()));
}

bool getHttpHeader(const std::string& headers, const char* nameLower, std::string& out) {
    out.clear();
    const size_t nlen = strlen(nameLower);
    size_t pos = 0;
    while (pos < headers.size()) {
        size_t eol = headers.find("\r\n", pos);
        if (eol == std::string::npos) eol = headers.size();
        const size_t len = eol - pos;
        if (len > nlen && headers[pos + nlen] == ':' && _strnicmp(headers.c_str() + pos, nameLower, nlen) == 0) {
            size_t b = pos + nlen + 1;
            while (b < eol && (headers[b] == ' ' || headers[b] == '\t')) ++b;
            size_t e = eol;
            while (e > b && (headers[e - 1] == ' ' || headers[e - 1] == '\t')) --e;
            out.assign(headers, b, e - b);
            return true;
        }
        pos = (eol < headers.size()) ? eol + 2 : headers.size();
    }
    return false;
}

bool isAllowedLocalHost(const std::string& hostHdr, int expectedPort) {
    if (hostHdr.empty()) return false;
    std::string host = hostHdr;
    int port = expectedPort;
    if (host.front() == '[') {
        const size_t rb = host.find(']');
        if (rb == std::string::npos) return false;
        const std::string ip = host.substr(0, rb + 1);
        if (rb + 1 < host.size()) {
            if (host[rb + 1] != ':') return false;
            port = atoi(host.substr(rb + 2).c_str());
            if (port != expectedPort) return false;
        }
        return _stricmp(ip.c_str(), "[::1]") == 0;
    }
    const size_t colon = host.find(':');
    if (colon != std::string::npos) {
        if (host.find(':', colon + 1) != std::string::npos) return false;
        const char* pstr = host.c_str() + colon + 1;
        if (!*pstr) return false;
        for (const char* p = pstr; *p; ++p)
            if (*p < '0' || *p > '9') return false;
        port = atoi(pstr);
        if (port != expectedPort) return false;
        host.resize(colon);
    }
    return _stricmp(host.c_str(), "127.0.0.1") == 0 || _stricmp(host.c_str(), "localhost") == 0;
}

bool isLocalHttpUrl(const std::string& val, int expectedPort, bool exactOrigin) {
    if (_strnicmp(val.c_str(), "http://", 7) != 0) return false;
    const size_t end = val.find_first_of("/?#", 7);
    const std::string auth = (end == std::string::npos) ? val.substr(7) : val.substr(7, end - 7);
    if (auth.find(':') == std::string::npos) return false;  // require explicit expected port
    if (!isAllowedLocalHost(auth, expectedPort)) return false;
    return exactOrigin ? (end == std::string::npos) : true;
}

// One request, headers sliced cleanly at \r\n\r\n. False: close the connection.
bool srvRequest(Conn& c, size_t hdrEnd, int boundPort) {
    const std::string hdrSlice = c.in.substr(0, hdrEnd);
    const size_t firstEol = hdrSlice.find("\r\n");
    const std::string reqLine = (firstEol == std::string::npos) ? hdrSlice : hdrSlice.substr(0, firstEol);
    const std::string headers = (firstEol == std::string::npos) ? std::string() : hdrSlice.substr(firstEol + 2);

    const size_t sp1 = reqLine.find(' '), sp2 = (sp1 == std::string::npos) ? std::string::npos : reqLine.find(' ', sp1 + 1);
    if (sp1 == std::string::npos || sp2 == std::string::npos || reqLine.compare(0, 4, "GET ") != 0) {
        httpReply(c.s, "405 Method Not Allowed", "text/plain", "GET only");
        return false;
    }
    std::string hostHdr;
    if (!getHttpHeader(headers, "host", hostHdr) || !isAllowedLocalHost(hostHdr, boundPort)) {
        httpReply(c.s, "403 Forbidden", "text/plain", "forbidden");
        return false;
    }

    const std::string target = reqLine.substr(sp1 + 1, sp2 - sp1 - 1);
    const size_t q = target.find('?');
    const std::string path = target.substr(0, q), query = q == std::string::npos ? "" : target.substr(q + 1);

    std::string upgradeHdr;
    if (getHttpHeader(headers, "upgrade", upgradeHdr) && _stricmp(upgradeHdr.c_str(), "websocket") == 0) {
        std::string originHdr;
        if (getHttpHeader(headers, "origin", originHdr)) {
            const bool localHttp = isLocalHttpUrl(originHdr, boundPort, true);
            const bool localFile = _strnicmp(originHdr.c_str(), "file://", 7) == 0 || originHdr == "null";
            if (!localHttp && !localFile) {
                httpReply(c.s, "403 Forbidden", "text/plain", "forbidden");
                return false;
            }
        }
        std::string wsKey;
        if (!getHttpHeader(headers, "sec-websocket-key", wsKey) || wsKey.empty()) return false;
        const std::string reply = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                                  "Sec-WebSocket-Accept: " + wsAccept(wsKey) + "\r\n\r\n";
        if (!sendAll(c.s, reply.data(), int(reply.size()))) return false;
        c.ws = true;
        c.in.clear();
        std::string create, last;
        {
            std::lock_guard<std::mutex> lock(g_chatMx);
            create = g_wsCreate;
            last = g_wsLast;
        }
        if (!create.empty() && !wsSend(c.s, create)) return false;
        if (!last.empty() && !wsSend(c.s, last)) return false;
        return true;
    }
    if (path == "/" || path == "/overlay") {
        httpReply(c.s, "200 OK", "text/html; charset=utf-8", kOverlayHtml);
    } else {
        httpReply(c.s, "404 Not Found", "text/plain", "not here");
    }
    return false;
}

void srvLoop() {
    SOCKET ls = INVALID_SOCKET;
    int boundPort = 0;
    int lastLoggedState = -1;
    int lastLoggedPort = 0;
    std::vector<Conn> conns;
    uint32_t nextBind = 0;
    auto closeAll = [&] {
        for (Conn& c : conns) closesocket(c.s);
        conns.clear();
        if (ls != INVALID_SOCKET) closesocket(ls);
        ls = INVALID_SOCKET;
        if (g_wantBridgeHttp.exchange(false)) syncBridgeConfig();
    };
    while (chatAlive()) {
        if (!g_srvWanted) {
            closeAll();
            g_srvState = 0;
            lastLoggedState = 0;
            Sleep(250);
            continue;
        }
        if (ls != INVALID_SOCKET && boundPort != g_srvPort) {  // the port was changed in the menu
            closeAll();
            nextBind = 0;
        }
        if (ls == INVALID_SOCKET) {
            if (nextBind == 0 || int32_t(GetTickCount() - nextBind) >= 0) {
                boundPort = g_srvPort;
                if (g_wantBridgeHttp.exchange(false)) syncBridgeConfig();
                const int hostFd = vh_host_listen_loopback(uint16_t(boundPort), 8, nullptr);
                if (hostFd >= 0) {
                    ls = hostFd;
                    g_srvState = 1;
                    if (lastLoggedState != 1 || lastLoggedPort != boundPort) {
                        char msg[128];
                        snprintf(msg, sizeof msg, "chaos: overlay listening on http://127.0.0.1:%d (host loopback)", boundPort);
                        logLine(msg);
                        lastLoggedState = 1;
                        lastLoggedPort = boundPort;
                    }
                } else if (hostFd != -38 /* -ENOSYS */) {
                    ls = INVALID_SOCKET;
                    g_srvState = 3;
                    nextBind = GetTickCount() + 3000;
                    if (lastLoggedState != 3 || lastLoggedPort != boundPort) {
                        char msg[128];
                        snprintf(msg, sizeof msg, "chaos: overlay port %d unavailable (host_net err=%d)", boundPort, hostFd);
                        logLine(msg);
                        lastLoggedState = 3;
                        lastLoggedPort = boundPort;
                    }
                } else {
                    ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
                    int reuse = 1;
                    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof reuse);
                    sockaddr_in a{};
                    a.sin_family = AF_INET;
                    a.sin_port = htons(uint16_t(boundPort));
                    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                    if (ls == INVALID_SOCKET || bind(ls, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0 || listen(ls, 8) != 0) {
                        if (ls != INVALID_SOCKET) closesocket(ls);
                        ls = INVALID_SOCKET;
                        g_srvState = 3;
                        nextBind = GetTickCount() + 3000;  // try again shortly (the other program may close)
                        if (lastLoggedState != 3 || lastLoggedPort != boundPort) {
                            char msg[128];
                            snprintf(msg, sizeof msg, "chaos: overlay port %d in use (fallback bind failed)", boundPort);
                            logLine(msg);
                            lastLoggedState = 3;
                            lastLoggedPort = boundPort;
                        }
                    } else {
                        g_srvState = 1;
                        g_wantBridgeHttp = true;
                        syncBridgeConfig();
                        if (lastLoggedState != 2 || lastLoggedPort != boundPort) {
                            char msg[128];
                            snprintf(msg, sizeof msg, "chaos: overlay listening on http://127.0.0.1:%d (bridge relay)", boundPort);
                            logLine(msg);
                            lastLoggedState = 2;
                            lastLoggedPort = boundPort;
                        }
                    }
                }
            }
            if (ls == INVALID_SOCKET) {
                Sleep(250);
                continue;
            }
        }
        std::vector<pollfd> pfds;
        pfds.reserve(1 + conns.size());
        pfds.push_back(pollfd{ls, POLLIN, 0});
        for (const Conn& c : conns) {
            pfds.push_back(pollfd{c.s, POLLIN, 0});
        }
        const int pr = poll(pfds.data(), nfds_t(pfds.size()), 100);
        if (pr < 0) {
            if (errno == EINTR) continue;
            closeAll();
            continue;
        }
        const uint64_t nowMs = GetTickCount64();
        for (size_t i = 0; i < conns.size();) {
            Conn& c = conns[i];
            bool keep = true;
            if (!c.ws && (nowMs - c.openedAt) >= 5000ull) {
                keep = false;
            } else if (pfds[1 + i].revents & (POLLIN | POLLERR | POLLHUP | POLLNVAL)) {
                char buf[2048];
                const int k = recv(c.s, buf, sizeof buf, 0);
                if (k <= 0) keep = false;
                else if (c.ws) keep = (uint8_t(buf[0]) & 0x0F) != 0x8;  // an overlay's frames are ignored; close ends it
                else {
                    c.in.append(buf, size_t(k));
                    const size_t hdrEnd = c.in.find("\r\n\r\n");
                    if (hdrEnd != std::string::npos) {
                        if (hdrEnd > 8192) keep = false;
                        else keep = srvRequest(c, hdrEnd, boundPort);
                    } else if (c.in.size() > 8192) {
                        keep = false;
                    }
                }
            }
            if (!keep) {
                closesocket(c.s);
                conns[i] = conns.back();
                conns.pop_back();
                pfds[1 + i] = pfds.back();
                pfds.pop_back();
            } else {
                ++i;
            }
        }
        if (pfds[0].revents & POLLIN) {
            const SOCKET s = accept(ls, nullptr, nullptr);
            if (s != INVALID_SOCKET) {
                u_long blocking = 0;
                ioctlsocket(s, FIONBIO, &blocking);
                if (conns.size() >= 16) {
                    closesocket(s);
                } else {
                    timeval sndTv{0, 500000};  // a stalled overlay can't hold the server up for long
                    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &sndTv, sizeof sndTv);
                    conns.push_back({s, false, {}, GetTickCount64()});
                }
            }
        }
        std::vector<std::string> out;
        {
            std::lock_guard<std::mutex> lock(g_chatMx);
            out.swap(g_wsOut);
        }
        for (const std::string& m : out)
            for (size_t i = 0; i < conns.size();) {
                if (conns[i].ws && !wsSend(conns[i].s, m)) {
                    closesocket(conns[i].s);
                    conns[i] = conns.back();
                    conns.pop_back();
                } else {
                    ++i;
                }
            }
    }
    closeAll();
}

void srvThread() {
    srvLoop();
    g_srvState = 0;
    g_srvRunning = false;
}

// ---- The vote on the UI side
// Numbers alternate 1-4 one round and 5-8 the next (matching Chaos Mod V), so late chat messages for the last
// ballot can't accidentally count toward the next one.
bool g_twitchOn = false;
KeroItem g_channelItem = 0, g_owncastUrlItem = 0, g_owncastTokenItem = 0;
int g_options[3];
int g_optCount = 0;  // effects on the ballot; option g_optCount + 1 is "Random Effect"
int g_round = 0, g_numBase = 0;
double g_voteAfter = 0;
std::unordered_map<std::string, int> g_votes;  // viewer ("tw:name" / "oc:id") -> option (1-based)
bool g_voteChange = true;
int g_sentCounts[5] = {-1};
double g_sentAt = 0;

bool g_votingOn = true;
int g_voteMode = 0;  // 0 Majority, 1 Proportional
bool voting() { return g_votingOn && ((g_twitchOn && g_chatWanted) || (g_owncastOn && g_owncastWanted)); }

void updateChatWanted() {
    bool anyTw, anyOc;
    {
        std::lock_guard<std::mutex> lock(g_chatMx);
        anyTw = !g_channel.empty();
        anyOc = !g_owncastUrl.empty();
    }
    g_chatWanted = g_twitchOn && anyTw;
    g_owncastWanted = g_owncastOn && anyOc;
    g_srvWanted = g_twitchOn || g_owncastOn;
    syncBridgeConfig();
}

void drainVotes() {
    std::lock_guard<std::mutex> lock(g_chatMx);
    for (const auto& v : g_chatIn) {
        if (!g_twitchOn && v.first.rfind("tw:", 0) == 0) continue;  // Twitch Voting is off: not a vote
        if (!g_owncastOn && v.first.rfind("oc:", 0) == 0) continue; // Owncast Voting is off: not a vote
        const int k = v.second - g_numBase;
        // One vote per viewer a round: more from them never add up. Viewers Can Change Their Vote (Settings, on by
        // default): their last one counts; off: their first.
        if (!g_voteChange && g_votes.count(v.first)) continue;
        if (k >= 1 && k <= g_optCount + 1) g_votes[v.first] = k;
    }
    g_chatIn.clear();
}

void tally(int counts[5]) {
    for (int i = 0; i < 5; ++i) counts[i] = 0;
    for (const auto& v : g_votes) counts[v.second]++;
}

const char* optionName(int k) { return k <= g_optCount ? kEffects[g_options[k - 1]].name : "Random Effect"; }

void wsPush(const std::string& msg, int kind);
// The ballot goes away without a winner (Chaos Mode or voting switched off).
void voteCancel() {
    if (g_optCount > 0) wsPush("{\"request\":\"END\"}", 2);
    g_optCount = 0;
}

// ---- To the overlays (Chaos Mod V's messages)
void wsPush(const std::string& msg, int kind) {  // kind: 0 CREATE, 1 UPDATE, 2 END
    std::lock_guard<std::mutex> lock(g_chatMx);
    if (!g_srvWanted) return;
    if (g_wsOut.size() < 64) g_wsOut.push_back(msg);
    if (kind == 0) { g_wsCreate = msg; g_wsLast.clear(); }
    else if (kind == 1) g_wsLast = msg;
    else if (kind == 2) { g_wsCreate.clear(); g_wsLast.clear(); }
}

void sendUpdate(const int counts[5]) {
    std::string m = std::string("{\"request\":\"UPDATE\",\"retainInitialVotes\":false,\"votingMode\":\"") +
                    (g_voteMode ? "PERCENTAGE" : "MAJORITY") + "\",\"voteOptions\":[";
    int total = 0;
    for (int k = 1; k <= g_optCount + 1; ++k) {
        char item[200];
        snprintf(item, sizeof item, "%s{\"label\":\"%s\",\"matches\":[\"%d\"],\"value\":%d}", k > 1 ? "," : "",
                 cleanText(optionName(k), 90).c_str(), k + g_numBase, counts[k]);
        m += item;
        total += counts[k];
    }
    m += "],\"totalVotes\":" + std::to_string(total) + "}";
    wsPush(m, 1);
    for (int i = 0; i < 5; ++i) g_sentCounts[i] = counts[i];
    g_sentAt = g_now;
}

// Every frame while a ballot is up: overlays get the counts when they change (5 times a second at most).
void voteTick() {
    drainVotes();
    int counts[5];
    tally(counts);
    if (g_now - g_sentAt < 0.2) return;
    for (int i = 0; i < 5; ++i)
        if (counts[i] != g_sentCounts[i]) {
            sendUpdate(counts);
            return;
        }
}

void newVote() {
    struct T { double t0 = perf::ms(); ~T() { perf::slow("a new vote", nullptr, perf::ms() - t0); } } timing;
    std::vector<int> pool;
    for (int i = 0; i < kCount; ++i)
        if (isEffectEnabled(i) && i != g_lastIdx && !isMeta(i) && canStart(i)) pool.push_back(i);
    g_optCount = 0;
    while (!pool.empty() && g_optCount < 3) {  // three different ones, each as likely as its weight
        const int pick = weightedPick(pool);
        if (pick < 0) break;
        g_options[g_optCount++] = pick;
        pool.erase(std::find(pool.begin(), pool.end(), pick));
    }
    ++g_round;
    g_numBase = g_round % 2 ? 0 : 4;
    g_votes.clear();
    {
        std::lock_guard<std::mutex> lock(g_chatMx);
        g_chatIn.clear();
    }
    wsPush("{\"request\":\"CREATE\"}", 0);
    const int zero[5] = {};
    sendUpdate(zero);
}

void voteDecide() {
    drainVotes();
    int counts[5];
    tally(counts);
    sendUpdate(counts);
    int best = 0, total = 0;
    for (int k = 1; k <= g_optCount + 1; ++k) {
        best = std::max(best, counts[k]);
        total += counts[k];
    }
    int pick = 0;
    if (g_voteMode == 1 && total > 0) {  // Proportional: a draw weighted by the votes
        int r = rnd() % total;
        for (int k = 1; k <= g_optCount + 1 && !pick; ++k) {
            if (r < counts[k]) pick = k;
            else r -= counts[k];
        }
    }
    if (!pick) {
        int ties[4], nt = 0;
        for (int k = 1; k <= g_optCount + 1; ++k)
            if (counts[k] == best) ties[nt++] = k;  // no votes at all: any of them
        pick = ties[rnd() % nt];
    }
    wsPush("{\"request\":\"END\",\"winner\":" + std::to_string(pick - 1) + "}", 2);
    char msg[120];
    if (total > 0)
        snprintf(msg, sizeof msg, "chaos: vote %d won (%s, %d/%d votes)", pick + g_numBase,
                 g_voteMode ? "proportional" : "majority", counts[pick], total);
    else
        snprintf(msg, sizeof msg, "chaos: vote %d won (no votes; random pick)", pick + g_numBase);
    logLine(msg);
    if (pick <= g_optCount && canStart(g_options[pick - 1])) startEffect(g_options[pick - 1]);
    else triggerRandom();
}

// ---------------------------------------------------------------------------------------------------------------
// Overlay: a bar across the top that fills up to the next effect; running effects listed on the right
// ---------------------------------------------------------------------------------------------------------------
bool g_votesInGame = false;
void KEROSENE_CALL onVotesInGame(void*, int32_t v) { g_votesInGame = v != 0; }
void KEROSENE_CALL onVotingOn(void*, int32_t v) { g_votingOn = v != 0; }
void KEROSENE_CALL onVoteMode(void*, int32_t v) { g_voteMode = v ? 1 : 0; }
void drawOverlay() {
    if (!g_overlay || (!g_on && g_active.empty() && g_recent.empty())) return;
    if (g_hideUi) {  // What's Happening? (Meta) (v0.12.1, was Hide Chaos UI): that line is all there is
        const float x1 = 0.985f, w = 0.17f;
        drawRect(x1 - w - 0.004f, 0.30f - 0.003f, w + 0.008f, 0.030f, 0x000000A0);
        drawText("What's Happening?", x1, 0.30f, 0.020f, 0xFFFFFFFF, 2);
        return;
    }
    if (g_on) {
        const float frac = float(std::max(0.0, std::min(1.0, 1.0 - (g_next - g_now) / std::max(1, g_interval))));
        drawRect(0.f, 0.f, 1.f, 0.010f, 0x00000099);
        drawRect(0.f, 0.f, frac, 0.010f, g_paused ? 0xFFC04DFF : 0x3DA5FFFF);  // v0.14.7: amber while paused
        if (g_paused) {
            drawRect(0.5f - 0.05f, 0.014f, 0.10f, 0.030f, 0x000000A0);
            drawText("Paused", 0.5f, 0.017f, 0.020f, 0xFFC04DFF, 1);
        }
    }
    const float x1 = 0.985f, w = 0.17f, x0 = x1 - w;
    float y = 0.30f;
    for (const Active& a : g_active) {
        const float frac = float(std::max(0.0, std::min(1.0, (a.end - g_now) / a.length)));
        drawRect(x0 - 0.004f, y - 0.003f, w + 0.008f, 0.034f, 0x000000A0);
        drawText(kEffects[a.idx].name, x1, y, 0.020f, 0xFFFFFFFF, 2);
        drawRect(x0, y + 0.025f, w, 0.004f, 0xFFFFFF40);
        drawRect(x0, y + 0.025f, w * frac, 0.004f, isMeta(a.idx) ? 0xFF4FA3FF : 0x3DA5FFFF);  // metas in pink
        y += 0.040f;
    }
    for (const Recent& r : g_recent) {
        drawRect(x0 - 0.004f, y - 0.003f, w + 0.008f, 0.030f, 0x000000A0);
        drawText(kEffects[r.idx].name, x1, y, 0.020f, 0xFFFFFFFF, 2);
        y += 0.036f;
    }

    if (!g_on || !voting() || g_optCount == 0 || !g_votesInGame) return;
    int counts[5];
    tally(counts);
    const int total = int(g_votes.size());
    const float vx0 = 0.015f, vw = 0.20f;
    float vy = 0.30f;
    // A source that isn't reading chat says so under the heading.
    char problem[96] = "";
    if (g_twitchOn && g_chatWanted && g_chatState != 2)
        snprintf(problem, sizeof problem, "Twitch: %s", g_chatState == 3 ? "can't connect, retrying" : "connecting...");
    else if (g_owncastOn && g_owncastWanted && g_owncastState != 2)
        snprintf(problem, sizeof problem, "Owncast: %s",
                 g_owncastState == 4 ? "needs access token" :
                 g_owncastState == 3 ? "can't connect, retrying" : "connecting...");
    else if (g_srvState == 3)
        snprintf(problem, sizeof problem, "Overlay: port %d in use", g_srvPort.load());
    drawRect(vx0 - 0.004f, vy - 0.003f, vw + 0.008f, 0.030f, 0x000000C0);
    drawText(g_voteMode ? "Vote in chat: type a number (% = its chance)" : "Vote in chat: type a number", vx0, vy, 0.019f, 0x3DA5FFFF, 0);
    vy += 0.036f;
    if (problem[0]) {
        drawRect(vx0 - 0.004f, vy - 0.003f, vw + 0.008f, 0.026f, 0x000000C0);
        drawText(problem, vx0, vy, 0.016f, 0xFFC04DFF, 0);
        vy += 0.032f;
    }
    for (int k = 1; k <= g_optCount + 1; ++k) {
        const char* name = optionName(k);
        const float frac = total ? float(counts[k]) / float(total) : 0.f;
        char line[128], pct[16];
        snprintf(line, sizeof line, "%d   %s", k + g_numBase, name);
        snprintf(pct, sizeof pct, "%d%%", int(frac * 100.f + 0.5f));
        drawRect(vx0 - 0.004f, vy - 0.003f, vw + 0.008f, 0.034f, 0x000000A0);
        drawText(line, vx0, vy, 0.020f, 0xFFFFFFFF, 0);
        drawText(pct, vx0 + vw, vy, 0.020f, 0xFFFFFFFF, 2);
        drawRect(vx0, vy + 0.025f, vw, 0.004f, 0xFFFFFF40);
        drawRect(vx0, vy + 0.025f, vw * frac, 0.004f, 0xFF4FA3FF);
        vy += 0.040f;
    }
}

// ---- The splash when Chaos Mode comes on: "Chaos VI" big and pink, "by Ghostdudes" small and blue under it.
double g_splashAt = -100.0;
constexpr double kSplashLen = 3.5;

uint32_t withAlpha(uint32_t rgb, float a) { return (rgb << 8) | uint32_t(std::max(0.f, std::min(1.f, a)) * 255.f); }

void drawSplash() {
    const double t = g_now - g_splashAt;
    if (!menu::g_splashOn || t < 0.0 || t > kSplashLen) return;
    const float a = float(t < 0.35 ? t / 0.35 : t > kSplashLen - 0.7 ? (kSplashLen - t) / 0.7 : 1.0);
    const float pop = float(t < 0.35 ? 0.85 + 0.15 * t / 0.35 : 1.0);  // grows into place as it fades in
    const float big = 0.12f * pop, sub = 0.040f * pop;
    const float y = 0.30f + (0.12f - big) * 0.5f;
    const float subY = y + big * 1.08f;
    const float sub2Y = subY + sub * 1.15f;
    drawText("Chaos VI", 0.5f + 0.004f, y + 0.006f, big, withAlpha(0x000000, a * 0.6f), 1);  // shadow
    drawText("Chaos VI", 0.5f, y, big, withAlpha(0xFF4FA3, a), 1);
    drawText("by Ghostdudes", 0.5f + 0.002f, subY + 0.003f, sub, withAlpha(0x000000, a * 0.6f), 1);
    drawText("by Ghostdudes", 0.5f, subY, sub, withAlpha(0x3DA5FF, a), 1);
    drawText("Ember", 0.5f + 0.002f, sub2Y + 0.003f, sub, withAlpha(0x000000, a * 0.6f), 1);
    drawText("Ember", 0.5f, sub2Y, sub, withAlpha(0x3DA5FF, a), 1);
}

// ---------------------------------------------------------------------------------------------------------------
// Kerosene callbacks
// ---------------------------------------------------------------------------------------------------------------
void hotkeyTick();  // Ctrl+L, Ctrl+, and Ctrl+. (by default), below
void setChaos(bool on);
struct HotkeyChoice { const char* name; DWORD vk; bool ctrl; };
const std::vector<HotkeyChoice>& hotkeyChoices() {
    static std::vector<HotkeyChoice> v;
    if (!v.empty()) return v;
    static char names[80][12];
    int n = 0;
    auto add = [&](const char* text, DWORD vk, bool ctrl) {
        snprintf(names[n], sizeof names[n], "%s", text);
        v.push_back({names[n++], vk, ctrl});
    };
    char t[12];
    for (char c = 'A'; c <= 'Z'; ++c) { snprintf(t, sizeof t, "Ctrl+%c", c); add(t, DWORD(c), true); }
    for (char c = '0'; c <= '9'; ++c) { snprintf(t, sizeof t, "Ctrl+%c", c); add(t, DWORD(c), true); }
    add("Ctrl+,", VK_OEM_COMMA, true);
    add("Ctrl+.", VK_OEM_PERIOD, true);
    add("Ctrl+;", VK_OEM_1, true);
    add("Ctrl+/", VK_OEM_2, true);
    add("Ctrl+[", VK_OEM_4, true);
    add("Ctrl+]", VK_OEM_6, true);
    for (int f = 1; f <= 12; ++f) { snprintf(t, sizeof t, "F%d", f); add(t, DWORD(VK_F1 + f - 1), false); }
    for (int f = 1; f <= 12; ++f) { snprintf(t, sizeof t, "Ctrl+F%d", f); add(t, DWORD(VK_F1 + f - 1), true); }
    return v;
}
int hotkeyIndex(const char* name) {
    const auto& v = hotkeyChoices();
    for (size_t i = 0; i < v.size(); ++i)
        if (strcmp(v[i].name, name) == 0) return int(i);
    return 0;
}
int g_hkChaos = 'L' | menu::kKeyCtrl, g_hkMenu = VK_OEM_PERIOD | menu::kKeyCtrl, g_hkList = VK_OEM_COMMA | menu::kKeyCtrl;
int g_hkPause = 0, g_hkRandom = 0;
enum HostAction { ACT_CHAOS = 0, ACT_MENU, ACT_LIST, ACT_PAUSE, ACT_RANDOM, ACT_COUNT };
std::atomic<uint32_t> g_actionIds[ACT_COUNT]{};
std::atomic<uint32_t> g_pendingActions{0};
std::string hotkeyName(int code) { return menu::keyLabel(code); }
bool hasHostAction(HostAction a) { return g_actionIds[a].load(std::memory_order_relaxed) != 0; }
std::string actionBindingLabel(HostAction a, int fallbackCode) {
    const uint32_t id = g_actionIds[a].load(std::memory_order_relaxed);
    if (id) {
        char buf[64]{};
        if (chaos_pengvin_format_action(id, buf, sizeof buf) && buf[0]) return buf;
        return "Not set";
    }
    return hotkeyName(fallbackCode);
}
void KEROSENE_CALL onHostActionInfo(void* user, char* out, uint32_t cap) {
    const int a = int(reinterpret_cast<intptr_t>(user));
    static const int* const kFallbacks[] = {&g_hkChaos, &g_hkMenu, &g_hkList, &g_hkPause, &g_hkRandom};
    const int fb = (a >= 0 && a < ACT_COUNT) ? *kFallbacks[a] : 0;
    snprintf(out, cap, "%s", actionBindingLabel(HostAction(a), fb).c_str());
}
int codeOfChoice(int index) {
    const auto& v = hotkeyChoices();
    if (index < 0 || index >= int(v.size())) return 0;
    return int(v[size_t(index)].vk) | (v[size_t(index)].ctrl ? menu::kKeyCtrl : 0);
}
bool g_autoStart = false, g_autoDone = false;
double g_autoSince = -1;
bool g_failSafety = true, g_safetyHold = false;
double g_safetyClearSince = -1.0;
void drawPicker();
namespace ws {
void tick();
void shutdown();
}  // v0.13.6: workshop.inc, below
// v0.14.7: the game routines the effects use are found once, the first time you're in the game. (Until now that
// happened inside the "can it start now?" checks; with those gone, Big Head Mode found no character to change.)
void setupOnce() {
    static bool done = false;
    if (done || !exists(self())) return;
    done = true;
    looks::check();
    looks::piecesOk();
    diag::bodyOk();
    pscale::ok();
    vparts::ok();
    fp::ok();
    char m[240];
    snprintf(m, sizeof m, "chaos: setup: looks %s, pieces %s, body %s, size %s, parts %s", looks::check() ? "ok" : "no",
             looks::piecesOk() ? "ok" : "no", diag::bodyOk() ? "ok" : "no", pscale::ok() ? "ok" : "no", vparts::ok() ? "ok" : "no");
    logLine(m);
    const uint32_t vh = getHookVersion();
    snprintf(m, sizeof m, "chaos: ViceHook %u.%u.%u", (vh >> 16) & 0xFF, (vh >> 8) & 0xFF, vh & 0xFF);
    logLine(m);
    if (vh < 0x000E00) {
        snprintf(m, sizeof m, "Chaos VI: this ViceHook (%u.%u.%u) is older than 0.14.0. Get the latest from github.com/0x000NULL/vicehook",
                 (vh >> 16) & 0xFF, (vh >> 8) & 0xFF, vh & 0xFF);
        notify(m);
        logLine(m);
    }
}
bool g_cutsceneActive = false;
Vehicle g_cutsceneVeh{};
std::vector<Entity> g_cutscenePhased;
double g_cutscenePhaseScan = 0;

void phaseBetween(const Entity& a, const Entity& b, bool noCol) {
    if (!exists(a) || !exists(b) || a == b) return;
    // RAGE third arg is thisFrameOnly: false = persistent no-collision, true = restore normal collision
    ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(a, b, noCol ? FALSE : TRUE);
    ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(b, a, noCol ? FALSE : TRUE);
}

void addPhasedEntity(const Entity& e, const Ped& me, const Vehicle& mine) {
    if (!exists(e) || e == me || e == mine || ENTITY::IS_ENTITY_A_MISSION_ENTITY(e)) return;
    if (std::find(g_cutscenePhased.begin(), g_cutscenePhased.end(), e) == g_cutscenePhased.end())
        g_cutscenePhased.push_back(e);
    phaseBetween(e, me, true);
    if (exists(mine)) phaseBetween(e, mine, true);
}

void resetCutsceneProtect() {
    if (!g_cutsceneActive) return;
    g_cutsceneActive = false;
    g_cutsceneGod = false;
    const Ped me = self();
    if (exists(me)) {
        if (!g_godOn && g_safeFrom < 0) ENTITY::SET_ENTITY_INVINCIBLE(me, FALSE);
        ENTITY::SET_ENTITY_CAN_BE_DAMAGED(me, TRUE);
        PED::SET_PED_CAN_RAGDOLL(me, TRUE);
        PED::SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT(me, TRUE);
    }
    if (exists(g_cutsceneVeh)) {
        ENTITY::SET_ENTITY_INVINCIBLE(g_cutsceneVeh, FALSE);
        ENTITY::SET_ENTITY_CAN_BE_DAMAGED(g_cutsceneVeh, TRUE);
    }
    for (const Entity& e : g_cutscenePhased) {
        if (exists(me)) phaseBetween(e, me, false);
        if (exists(g_cutsceneVeh)) phaseBetween(e, g_cutsceneVeh, false);
    }
    g_cutscenePhased.clear();
    g_cutsceneVeh = Vehicle{};
}

void cutsceneProtectTick(bool pausedOrFading) {
    const Ped me = self();
    const bool cut = !pausedOrFading && exists(me) && inCutscene();
    if (!cut) {
        resetCutsceneProtect();
        return;
    }
    if (!g_cutsceneActive) {
        g_cutsceneActive = true;
        g_cutsceneGod = true;
        g_cutscenePhaseScan = 0;
        g_fly.on = false;
        if (g_ko.on) {
            TASK::CLEAR_PED_TASKS(me, FALSE, FALSE);
            g_ko.on = false;
        }
        g_thrown.erase(std::remove_if(g_thrown.begin(), g_thrown.end(), [](const Thrown& t) { return t.me; }), g_thrown.end());
        g_selfAirborne = false;
        peeStop();
        logLine("chaos: cutscene protection active (god mode + ragdoll/physics isolation)");
    }
    ENTITY::SET_ENTITY_INVINCIBLE(me, TRUE);
    ENTITY::SET_ENTITY_CAN_BE_DAMAGED(me, FALSE);
    ENTITY::SET_ENTITY_HAS_GRAVITY(me, TRUE);
    PED::SET_PED_CAN_RAGDOLL(me, FALSE);
    PED::SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT(me, FALSE);
    if (FIRE::IS_ENTITY_ON_FIRE(me)) FIRE::STOP_ENTITY_FIRE(me, FALSE, FALSE);

    const Vehicle mine = myVehicle();
    if (g_cutsceneVeh != mine) {
        if (exists(g_cutsceneVeh)) {
            ENTITY::SET_ENTITY_INVINCIBLE(g_cutsceneVeh, FALSE);
            ENTITY::SET_ENTITY_CAN_BE_DAMAGED(g_cutsceneVeh, TRUE);
            for (const Entity& e : g_cutscenePhased) phaseBetween(e, g_cutsceneVeh, false);
        }
        g_cutsceneVeh = mine;
    }
    if (exists(mine)) {
        ENTITY::SET_ENTITY_INVINCIBLE(mine, TRUE);
        ENTITY::SET_ENTITY_CAN_BE_DAMAGED(mine, FALSE);
        ENTITY::SET_ENTITY_HAS_GRAVITY(mine, TRUE);
        if (FIRE::IS_ENTITY_ON_FIRE(mine)) FIRE::STOP_ENTITY_FIRE(mine, FALSE, FALSE);
    }

    // Always phase falling rain entities immediately and rescan surrounding non-mission chaos entities periodically.
    for (const Falling& f : g_falling) addPhasedEntity(f.e, me, mine);
    if (g_now >= g_cutscenePhaseScan) {
        g_cutscenePhaseScan = g_now + 0.2;
        g_cutscenePhased.erase(std::remove_if(g_cutscenePhased.begin(), g_cutscenePhased.end(),
                                              [](const Entity& e) { return !exists(e); }),
                               g_cutscenePhased.end());
        for (const Entity& e : g_leftovers) addPhasedEntity(e, me, mine);
        for (const Vehicle& v : nearbyVehicles(75.f, 48)) addPhasedEntity(v, me, mine);
        for (const Ped& p : nearbyPeds(45.f, 32)) addPhasedEntity(p, me, mine);
    }
}

void KEROSENE_CALL onTick(void*, double dt) {
    struct Frame {  // v0.14.7: all of this frame's work, for the timings
        double dt, t0 = perf::ms();
        ~Frame() { perf::frame(dt, perf::ms() - t0); }
    } frameTiming{dt};
    g_now += dt;
    g_heartbeat = GetTickCount();
    setupOnce();
    hotkeyTick();
    if (g_chatWanted) ensureThread(g_chatRunning, g_chatThread, chatThread);
    if (g_owncastWanted) ensureThread(g_owncastRunning, g_owncastThread, owncastThread);
    if (g_srvWanted) ensureThread(g_srvRunning, g_srvThread, srvThread);
    const int gt = MISC::GET_GAME_TIMER();
    static int g_lastGameTimer = -1;
    static double g_gtStallSince = -1.0;
    if (g_lastGameTimer < 0 || gt != g_lastGameTimer) {
        g_lastGameTimer = gt;
        g_gtStallSince = -1.0;
    } else if (dt > 0.0 && g_gtStallSince < 0.0) {
        g_gtStallSince = g_now;
    }
    const bool gameMenuPaused = g_gtStallSince >= 0.0 && (g_now - g_gtStallSince) >= 0.12;
    bool inTransition = false;
    static bool g_safetyStoppedWork = false;
    static bool g_safetyDidHardReset = false;
    if (g_failSafety) {
        const bool noPlayer = !exists(self());
        const bool faded = CAM::IS_SCREEN_FADED_OUT() || CAM::IS_SCREEN_FADING_OUT();
        const bool loading = DLC::GET_IS_LOADING_SCREEN_ACTIVE();
        const bool dead = !noPlayer && (ENTITY::IS_ENTITY_DEAD(self()) || PLAYER::IS_PLAYER_DEAD(0));
        const bool hardReset = noPlayer || dead;
        const bool unsafe = hardReset || faded || loading;
        if (unsafe) {
            g_safetyClearSince = -1.0;
            const bool firstHold = !g_safetyHold;
            if (firstHold || (hardReset && !g_safetyDidHardReset)) {
                g_safetyHold = true;
                const bool wasPaused = g_paused;
                const bool hadWork = !g_active.empty() || g_gravOn || g_fly.on || g_ko.on || !g_tankCrews.empty() ||
                                     g_pee.on || g_peeBody.active || g_swapBusy || g_removeBusy || g_bomb.on;
                g_fly.on = false;
                safeEnd();
                g_ko.on = false;
                g_thrown.clear();
                g_selfAirborne = false;
                g_bomb.on = false;
                MISC::SET_TIME_SCALE(1.0f);
                if (hardReset) {
                    g_safetyDidHardReset = true;
                    g_safetyStoppedWork = hadWork;
                    ++g_cleanGen;
                    luapk::stopAllCos();
                    stopAll();
                    clearTanks();
                    g_paused = wasPaused;
                    if (hadWork) logLine("chaos: safety guard: stopped active effects on death/despawn");
                } else {
                    g_noPause = false;
                    clearTanks();
                    int stoppedDisruptive = 0;
                    for (size_t k = g_active.size(); k-- > 0;) {
                        const int idx = g_active[k].idx;
                        if (isCutsceneDisruptive(kEffects[idx])) {
                            luapk::stopCosForFx(idx);
                            stopOne(k);
                            ++stoppedDisruptive;
                        }
                    }
                    g_safetyStoppedWork = stoppedDisruptive > 0 || !g_active.empty();
                    if (stoppedDisruptive > 0 || !g_active.empty()) {
                        char m[160];
                        snprintf(m, sizeof m, "chaos: safety guard: fade/loading (%d disruptive stopped, %zu harmless kept)",
                                 stoppedDisruptive, g_active.size());
                        logLine(m);
                    }
                }
            }
            inTransition = true;
        } else if (g_safetyHold) {
            if (gameMenuPaused) {
                inTransition = true;
            } else {
                if (g_safetyClearSince < 0.0) g_safetyClearSince = g_now;
                if (g_now - g_safetyClearSince < 2.0) {
                    inTransition = true;
                } else {
                    g_safetyHold = false;
                    g_safetyDidHardReset = false;
                    g_safetyClearSince = -1.0;
                    if (g_safetyStoppedWork) {
                        g_safetyStoppedWork = false;
                        logLine("chaos: safety guard: gameplay resumed after transition");
                    }
                }
            }
        }
    } else {
        g_safetyHold = false;
        g_safetyDidHardReset = false;
        g_safetyStoppedWork = false;
        g_safetyClearSince = -1.0;
    }
    const bool holdTimers = g_paused || inTransition || gameMenuPaused;
    chaos_fps_hold(holdTimers);
    if (inTransition) resetCutsceneProtect();
    else cutsceneProtectTick(holdTimers);
    if (holdTimers) {  // Pause Chaos / game pause menu or map / safety hold: every timer holds still
        for (Active& a : g_active) a.end += dt;
        if (g_on) {
            g_next += dt;
            g_metaNext += dt;
            g_voteAfter += dt;
        }
        if (g_bomb.on) {
            g_bomb.at += dt;
            g_bomb.nextBeep += dt;
        }
        if (g_ko.on) {
            g_ko.from += dt;
            if (g_ko.getUp > 0) g_ko.getUp += dt;
            if (g_ko.still > 0) g_ko.still += dt;
            if (g_ko.minUntil > 0) g_ko.minUntil += dt;
            if (g_ko.sent > 0) g_ko.sent += dt;
        }
    }
    // Run timed effects; stop the ones whose time is up.
    for (size_t k = 0; k < g_active.size() && !holdTimers;) {
        if (g_now >= g_active[k].end) {
            stopOne(k);
            continue;
        }
        const Effect& e = kEffects[g_active[k].idx];
        if (e.tick) {
            const double t0 = perf::ms();
            e.tick(dt);
            perf::tick(g_active[k].idx, perf::ms() - t0);
        }
        ++k;
    }
    if (g_gravOn && !holdTimers) gravTick(dt);  // chaos.gravity (v0.14.0)
    if (!holdTimers) {
        luapk::runTicks(dt);       // v0.14.5: the helpers' machinery that runs every frame
        luapk::metaTick();
    }
    if (g_autoStart && !g_autoDone) {  // Start Chaos Mode on Game Load: 5 s after you're in the game and the screen is up
        if (exists(self()) && !CAM::IS_SCREEN_FADED_OUT()) {
            if (g_autoSince < 0) g_autoSince = g_now;
            if (g_now - g_autoSince > 5.0) {
                g_autoDone = true;
                if (!g_on) setChaos(true);
                logLine("chaos: Chaos Mode started on game load (Settings)");
            }
        } else {
            g_autoSince = -1;
        }
    }
    {
        const double t0 = perf::ms();
        if (!holdTimers) {
            luapk::propTick();  // v0.14.8: chaos.objects' ray sweep, only while an effect asked in the last 2 s
            luapk::tick();  // v0.12.0: Lua effects waiting (chaos.wait, spawns) go on
        } else {
            luapk::holdCos(dt);
        }
        perf::g_luaMs = perf::ms() - t0;
    }
    ws::tick();     // v0.13.6: a Workshop download that finished
    reloadTick();  // v0.12.6: Reload Effects, once nothing of a pack is still running
    if (g_fly.on) flyTick(dt);
    if (!g_falling.empty()) fallTick();
    morphTick();
    suitTick();
    zooTick();
    peeTick();
    whoTick();
    bombTick();
    kickTick();
    for (const auto& r : g_reveal) {  // v0.14.3: the line the fake started as is replaced, not added to
        if (r.first < 0) continue;
        auto it = std::find_if(g_recent.rbegin(), g_recent.rend(), [&](const Recent& x) { return r.second >= 0 && x.owner == r.second; });
        if (it != g_recent.rend()) { it->idx = r.first; it->at = g_now; }
        else g_recent.push_back({r.first, g_now, r.second});
    }
    g_reveal.clear();
    toughTick();
    guardTick();
    softTick();
    wallLeft();
    if (g_ejectFrom >= 0) ejectTick();
    safeTick();
    throwTick();
    if (g_ko.on && !holdTimers) koTick();
    furryStarsTick();
    sizeAfterTick();
    tanksTick();
    if (!g_swapFix.empty()) swapFixTick();
    g_recent.erase(std::remove_if(g_recent.begin(), g_recent.end(), [](const Recent& r) { return g_now - r.at > 90.0; }),
                   g_recent.end());
    if (g_recent.size() > 12) g_recent.erase(g_recent.begin(), g_recent.end() - 12);
    if (!holdTimers && g_on && g_noChaos) g_next += dt;  // No Chaos: the timer holds still
    else if (!holdTimers && g_on && g_chaosSpeed != 1.f) g_next -= dt * double(g_chaosSpeed - 1.f);  // meta: the timer runs faster or slower
    if (g_on && !holdTimers && g_metaOn && g_now >= g_metaNext) {
        g_metaNext = g_now + g_metaEvery;
        triggerMeta();
    }
    if (g_on && !holdTimers && g_now >= g_next) {
        g_next = g_now + g_interval;
        if (g_noChaos) {
            voteCancel();
            logLine("chaos: No Chaos: nothing this time");
        } else {
            if (voting() && g_optCount > 0) voteDecide();
            else triggerRandom();
            for (int k = 1; k < g_multi; ++k) {  // Combo Time
                const int extra = pickRandom();
                if (extra >= 0) startEffect(extra);
            }
        }
        g_optCount = 0;  // a new ballot below, once overlays have shown the winner
        g_voteAfter = g_now + 3.0;
    }
    if (g_on && voting() && g_optCount == 0 && g_now >= g_voteAfter && !g_noChaos) newVote();
    if (!voting()) voteCancel();
    if (g_optCount > 0) voteTick();
    drawGuardTags();
    drawOverlay();
    drawSplash();
    drawPicker();
    menu::draw();
    menu::saveTick();
}

void KEROSENE_CALL onMaster(void*, int32_t v) {
    const bool was = g_on;
    g_on = v != 0;
    g_next = g_now + g_interval;
    g_metaNext = g_now + g_metaEvery;
    voteCancel();
    if (g_on && !was) g_splashAt = g_now;
    if (!g_on) stopAll();
}
void KEROSENE_CALL onVote(void*, int32_t v) {
    g_twitchOn = v != 0;
    voteCancel();
    updateChatWanted();
}
void KEROSENE_CALL onOverlayStatus(void*, char* out, uint32_t cap) {
    const int s = g_srvState, port = g_srvPort;
    if (s == 1) snprintf(out, cap, "http://127.0.0.1:%d", port);
    else if (s == 3) snprintf(out, cap, "port %d in use: pick another", port);
    else snprintf(out, cap, "off (turn on a vote)");
}
void KEROSENE_CALL onPortText(void*, const char* text) {
    char* end = nullptr;
    const long v = (text && text[0]) ? strtol(text, &end, 10) : 0;
    if (text && text[0] && end && *end == '\0' && v >= 1024 && v <= 65535) {
        g_srvPort = int(v);
        syncBridgeConfig();
    } else {
        notify("Overlay Port Number: type a number from 1024 to 65535");
    }
}
// Twitch channel names are 4-25 letters, digits and underscores; a pasted URL or @name is cut down to that.
void KEROSENE_CALL onChannel(void*, const char* text) {
    std::string in = text ? text : "";
    const size_t slash = in.find_last_of('/');
    if (slash != std::string::npos) in = in.substr(slash + 1);
    std::string clean;
    for (char c : in) {
        if (c >= 'A' && c <= 'Z') c = char(c + 32);
        if (c == '-') c = '_';  // no "-" in Twitch names either
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_') clean += c;
        if (clean.size() >= 25) break;
    }
    {
        std::lock_guard<std::mutex> lock(g_chatMx);
        g_channel = clean;
    }
    ++g_chatGen;
    updateChatWanted();
    if (g_channelItem) menu::item_set_text(g_channelItem, clean.c_str());
}
void KEROSENE_CALL onChatStatus(void*, char* out, uint32_t cap) {
    std::string chan;
    {
        std::lock_guard<std::mutex> lock(g_chatMx);
        chan = g_channel;
    }
    if (!g_twitchOn) snprintf(out, cap, "off");
    else if (chan.empty()) snprintf(out, cap, "set a channel");
    else if (g_chatState == 2) snprintf(out, cap, "reading #%s (%d votes)", chan.c_str(), int(g_votes.size()));
    else if (g_chatState == 3) snprintf(out, cap, "can't connect, retrying");
    else snprintf(out, cap, "connecting");
}
void KEROSENE_CALL onInterval(void*, int32_t v) {
    g_interval = v;
    if (g_on) g_next = std::min(g_next, g_now + v);
}
void KEROSENE_CALL onShort(void*, int32_t v) { g_shortSecs = v; }
void KEROSENE_CALL onLong(void*, int32_t v) { g_longSecs = v; }
void KEROSENE_CALL onMetaOn(void*, int32_t v) { g_metaOn = v != 0; }
void KEROSENE_CALL onMetaEvery(void*, int32_t v) {
    g_metaEvery = v;
    if (g_on) g_metaNext = std::min(g_metaNext, g_now + v);
}
void KEROSENE_CALL onMetaSecs(void*, int32_t v) { g_metaSecs = v; }
void KEROSENE_CALL onOverlay(void*, int32_t v) { g_overlay = v != 0; }
void KEROSENE_CALL onEnabled(void* user, int32_t v) { g_enabled[size_t(reinterpret_cast<intptr_t>(user))] = v != 0; }
std::vector<KeroItem> g_weightRow, g_packRow, g_fxOnRow;  // each effect's rows across Choose Effects, Effects by Pack, and Meta submenus
KeroMenu g_managePage = 0;
std::map<std::string, KeroMenu> g_metaPageMap;  // meta-category name -> submenu page
KeroItem g_manageMainLink = 0;
std::vector<KeroItem> g_metaMasterItems, g_metaSubMasterItems, g_metaSubLinks, g_metaSubListHdr;

std::vector<int> orderedMetaCats() {
    static const char* const kPreferred[] = {"Certainly Deadly", "Probably Deadly", "Difficult", "Annoying", "Harmless", "Screen Effects"};
    std::vector<int> order;
    for (const char* name : kPreferred) {
        const int mc = findMetaCat(name);
        if (mc >= 0) order.push_back(mc);
    }
    std::vector<int> extra;
    for (int mc = 0; mc < int(g_metaCatNames.size()); ++mc) {
        if (g_metaCatNames[size_t(mc)] == kUncategorizedMeta) continue;
        if (std::find(order.begin(), order.end(), mc) == order.end()) extra.push_back(mc);
    }
    std::stable_sort(extra.begin(), extra.end(), [](int a, int b) {
        return lowerAscii(g_metaCatNames[size_t(a)].c_str()) < lowerAscii(g_metaCatNames[size_t(b)].c_str());
    });
    order.insert(order.end(), extra.begin(), extra.end());
    const int uncat = findMetaCat(kUncategorizedMeta);
    if (uncat >= 0) order.push_back(uncat);
    return order;
}

void refreshManageHints() {
    int totalPool = 0;
    for (int i = 0; i < kCount; ++i)
        if (weightOf(i) > 0) ++totalPool;
    const int nMc = int(g_metaCatNames.size());
    for (int mc = 0; mc < nMc; ++mc) {
        int totalMc = 0, indOnMc = 0;
        for (int i = 0; i < kCount; ++i) {
            if (kEffects[size_t(i)].metaCat != mc) continue;
            ++totalMc;
            const bool indOn = i < int(g_fxOn.size()) ? g_fxOn[size_t(i)] != 0 : true;
            if (indOn && g_enabled[size_t(i)] && g_weight[size_t(i)] > 0) ++indOnMc;
        }
        const bool mcOn = mc < int(g_metaCatOn.size()) && g_metaCatOn[size_t(mc)] != 0;
        char buf[64];
        if (mcOn) snprintf(buf, sizeof buf, "%d/%d ON", indOnMc, totalMc);
        else snprintf(buf, sizeof buf, "OFF (%d)", totalMc);
        if (mc < int(g_metaSubLinks.size()) && g_metaSubLinks[size_t(mc)]) menu::item_set_hint(g_metaSubLinks[size_t(mc)], buf);

        if (mc < int(g_metaSubListHdr.size()) && g_metaSubListHdr[size_t(mc)]) {
            if (mcOn) snprintf(buf, sizeof buf, "%d/%d ON", indOnMc, totalMc);
            else snprintf(buf, sizeof buf, "Master OFF (%d paused)", totalMc);
            menu::item_set_hint(g_metaSubListHdr[size_t(mc)], buf);
        }
    }
    if (g_manageMainLink) {
        char buf[64];
        snprintf(buf, sizeof buf, "%d/%d ON", totalPool, kCount);
        menu::item_set_hint(g_manageMainLink, buf);
    }
}

void setMetaCatMaster(int mc, bool on) {
    if (mc < 0 || mc >= int(g_metaCatNames.size())) return;
    g_metaCatOn[size_t(mc)] = on ? 1 : 0;
    if (mc < int(g_metaMasterItems.size()) && g_metaMasterItems[size_t(mc)])
        menu::item_set_toggle(g_metaMasterItems[size_t(mc)], on ? 1 : 0);
    if (mc < int(g_metaSubMasterItems.size()) && g_metaSubMasterItems[size_t(mc)])
        menu::item_set_toggle(g_metaSubMasterItems[size_t(mc)], on ? 1 : 0);
    refreshManageHints();
}

void setFxEnabled(size_t i, bool on) {
    if (i >= size_t(kCount)) return;
    if (i < g_fxOn.size()) g_fxOn[i] = on ? 1 : 0;
    if (i < g_fxOnRow.size() && g_fxOnRow[i]) menu::item_set_toggle(g_fxOnRow[i], on ? 1 : 0);
    if (on && i < g_weight.size() && g_weight[i] == 0) {
        bool dead = false;
        for (const PackFx& p : g_packFx)
            if (p.idx == int(i)) dead = p.dead;
        g_weight[i] = 5;
        if (i < g_enabled.size()) g_enabled[i] = !dead;
        if (i < g_weightRow.size() && g_weightRow[i]) menu::item_set_int(g_weightRow[i], 5);
        if (i < g_packRow.size() && g_packRow[i]) menu::item_set_int(g_packRow[i], 5);
    }
}

void KEROSENE_CALL onMetaMaster(void* user, int32_t v) {
    const int mc = int(reinterpret_cast<intptr_t>(user));
    setMetaCatMaster(mc, v != 0);
}

void KEROSENE_CALL onFxToggle(void* user, int32_t v) {
    const size_t i = size_t(reinterpret_cast<intptr_t>(user));
    setFxEnabled(i, v != 0);
    refreshManageHints();
}

void KEROSENE_CALL onMetaEnableAll(void* user) {
    const int mc = int(reinterpret_cast<intptr_t>(user));
    if (mc < 0 || mc >= int(g_metaCatNames.size())) return;
    setMetaCatMaster(mc, true);
    int n = 0;
    for (int i = 0; i < kCount; ++i)
        if (kEffects[size_t(i)].metaCat == mc) {
            setFxEnabled(size_t(i), true);
            ++n;
        }
    refreshManageHints();
    char m[96];
    snprintf(m, sizeof m, "%s: all %d effects enabled", g_metaCatNames[size_t(mc)].c_str(), n);
    notify(m);
}

void KEROSENE_CALL onMetaDisableAll(void* user) {
    const int mc = int(reinterpret_cast<intptr_t>(user));
    if (mc < 0 || mc >= int(g_metaCatNames.size())) return;
    int n = 0;
    for (int i = 0; i < kCount; ++i)
        if (kEffects[size_t(i)].metaCat == mc) {
            setFxEnabled(size_t(i), false);
            ++n;
        }
    refreshManageHints();
    char m[96];
    snprintf(m, sizeof m, "%s: all %d effects disabled", g_metaCatNames[size_t(mc)].c_str(), n);
    notify(m);
}

void KEROSENE_CALL onPresetAll(void*) {
    for (int mc = 0; mc < int(g_metaCatNames.size()); ++mc) setMetaCatMaster(mc, true);
    for (int i = 0; i < kCount; ++i) setFxEnabled(size_t(i), true);
    refreshManageHints();
    notify("Preset: all meta-categories and effects enabled");
}

void KEROSENE_CALL onPresetNoDeadly(void*) {
    for (int mc = 0; mc < int(g_metaCatNames.size()); ++mc) {
        const std::string& nm = g_metaCatNames[size_t(mc)];
        setMetaCatMaster(mc, nm != "Certainly Deadly" && nm != "Probably Deadly");
    }
    notify("Preset: No Deadly Effects");
}

void KEROSENE_CALL onPresetHarmlessOnly(void*) {
    for (int mc = 0; mc < int(g_metaCatNames.size()); ++mc)
        setMetaCatMaster(mc, g_metaCatNames[size_t(mc)] == "Harmless");
    notify("Preset: Harmless Only");
}

void KEROSENE_CALL onWeight(void* user, int32_t v) {
    const size_t i = size_t(reinterpret_cast<intptr_t>(user));
    g_weight[i] = std::max(0, std::min(10, int(v)));
    bool dead = false;
    for (const PackFx& p : g_packFx)
        if (p.idx == int(i)) dead = p.dead;
    g_enabled[i] = g_weight[i] > 0 && !dead;
    if (i < g_fxOn.size()) g_fxOn[i] = g_weight[i] > 0 ? 1 : 0;
    if (i < g_fxOnRow.size() && g_fxOnRow[i]) menu::item_set_toggle(g_fxOnRow[i], g_weight[i] > 0 ? 1 : 0);
    // the same effect's row on the other page follows (item_set_int doesn't call back)
    if (i < g_weightRow.size() && g_weightRow[i]) menu::item_set_int(g_weightRow[i], g_weight[i]);
    if (i < g_packRow.size() && g_packRow[i]) menu::item_set_int(g_packRow[i], g_weight[i]);
    refreshManageHints();
}
const char* packOf(int i) {
    for (const PackFx& p : g_packFx)
        if (p.idx == i) return p.pack.c_str();
    return "Chaos VI";
}
void KEROSENE_CALL onHkChaos(void*, int32_t v) { g_hkChaos = v; }
void KEROSENE_CALL onHkMenu(void*, int32_t v) {
    g_hkMenu = v;
    menu::g_closeKey = hotkeyName(v);
}
void KEROSENE_CALL onHkList(void*, int32_t v) { g_hkList = v; }
void KEROSENE_CALL onHkPause(void*, int32_t v) { g_hkPause = v; }
void KEROSENE_CALL onHkRandom(void*, int32_t v) { g_hkRandom = v; }
void KEROSENE_CALL onAutoStart(void*, int32_t v) { g_autoStart = v != 0; }
void KEROSENE_CALL onFailSafety(void*, int32_t v) { g_failSafety = v != 0; }
void KEROSENE_CALL onSplash(void*, int32_t v) { menu::g_splashOn = v != 0; }
void KEROSENE_CALL onVersionInfo(void*, char* out, uint32_t n);  // below kVersion
void KEROSENE_CALL onVoteChange(void*, int32_t v) { g_voteChange = v != 0; }
void KEROSENE_CALL onCatWeight(void* user, int32_t v) {
    g_catWeight[size_t(reinterpret_cast<intptr_t>(user))] = std::max(0, std::min(10, int(v)));
    refreshManageHints();
}
void KEROSENE_CALL onPick(void*, int32_t v) { g_pick = v; }
void KEROSENE_CALL onTrigger(void*) { startEffect(g_pick); }
void KEROSENE_CALL onRandom(void*) { triggerRandom(); }
// Clean Up Chaos (v0.10.11): every running effect undone, the detonator defused, the Who Am I? guard stopped, and
// everything the rains dropped deleted; you're made visible, unfrozen and solid again, in case an effect left you stuck.
void KEROSENE_CALL cleanJob(void*) {
    int gone = 0;
    while (!g_leftovers.empty()) {
        const Entity e = g_leftovers.front();
        g_leftovers.pop_front();
        if (!exists(e)) continue;
        dropEntity(e, true);
        if (!exists(e)) ++gone;
        WAIT(0);
    }
    char m[96];
    snprintf(m, sizeof m, "chaos: Clean Up Chaos: %d leftover drops deleted", gone);
    logLine(m);
}
void cleanUp() {
    ++g_cleanGen;  // a vehicle swap still trying again stops
    luapk::stopAllCos();  // v0.12.0: Lua effects still waiting stop
    stopAll();
    g_bomb.on = false;
    g_who.on = false;
    g_wall.until = 0;  // its pieces go in wallLeft
    g_falling.clear();
    g_tankCrews.clear();
    const Ped me = self();
    if (exists(me)) {
        ENTITY::SET_ENTITY_VISIBLE(me, TRUE);
        ENTITY::FREEZE_ENTITY_POSITION(me, FALSE);
        ENTITY::SET_ENTITY_COLLISION(me, TRUE, TRUE, FALSE);
        ENTITY::SET_ENTITY_HAS_GRAVITY(me, TRUE);
    }
    const Vehicle v = myVehicle();
    if (exists(v)) {
        ENTITY::FREEZE_ENTITY_POSITION(v, FALSE);
        ENTITY::SET_ENTITY_COLLISION(v, TRUE, TRUE, FALSE);
        ENTITY::SET_ENTITY_HAS_GRAVITY(v, TRUE);
        VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(v, FALSE, FALSE);
        VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(v, TRUE, FALSE);
    }
    postJob(cleanJob, nullptr);
    logLine("chaos: Clean Up Chaos: effects stopped");
    notify("Chaos cleaned up");
}
void KEROSENE_CALL onClean(void*) { cleanUp(); }

void KEROSENE_CALL onStop(void*) {
    stopAll();
    if (g_who.on) logLine("chaos: Who Am I?: guard stopped (Stop All Effects); the look stays until the game changes it");
    g_who.on = false;
}
void KEROSENE_CALL onNext(void*, char* out, uint32_t cap) {
    if (g_on) snprintf(out, cap, "%.0f s", std::max(0.0, g_next - g_now));
    else snprintf(out, cap, "off");
}
// ---- Hotkeys, as in GTA V's Chaos Mod: Ctrl+L switches Chaos Mode on and off (as the menu's toggle does), Ctrl+,
// opens the menu (v0.10.12: Ctrl+L was the menu until then), Ctrl+. opens the effect list to run any effect at will. Kerosene's addon API can't open its own menu, so the list is Chaos
// VI's, drawn on ViceHook's overlay. ViceHook hands keys to plugins only while the game window has focus (and not
// while its console is open), on the script thread: they're queued and handled in the next tick, on Kerosene's UI
// fiber like a menu change. While the list is open the game gets no keyboard (blockGameInput, every frame).
struct KeyEv {
    DWORD key;
    bool ctrl, shift, repeat;
};
std::mutex g_keyMu;
std::vector<KeyEv> g_keys;
std::atomic<bool> g_shiftDown{false};
std::atomic<bool> g_ctrlDown{false};
void onKey(DWORD key, WORD, BYTE, BOOL, BOOL isWithAlt, BOOL wasDownBefore, BOOL isUpNow) {
    if (key == VK_SHIFT || key == VK_LSHIFT || key == VK_RSHIFT) g_shiftDown = !isUpNow;
    if (key == VK_CONTROL || key == VK_LCONTROL || key == VK_RCONTROL) g_ctrlDown = !isUpNow;
    if (isUpNow || isWithAlt) return;
    const bool shift = g_shiftDown || chaos_pengvin_is_key_down(VK_SHIFT) || chaos_pengvin_is_key_down(VK_LSHIFT) || chaos_pengvin_is_key_down(VK_RSHIFT);
    const bool ctrl = g_ctrlDown || chaos_pengvin_is_key_down(VK_CONTROL) || chaos_pengvin_is_key_down(VK_LCONTROL) || chaos_pengvin_is_key_down(VK_RCONTROL);
    std::lock_guard<std::mutex> lock(g_keyMu);
    if (g_keys.size() < 64)
        g_keys.push_back({key, ctrl, shift, wasDownBefore != FALSE});
}

KeroMenu g_effectsPage = 0, g_byPackPage = 0;  // v0.12.6: Choose Effects and Effects by Pack (buildEffectRows, below)
KeroItem g_pickItem = 0;  // the main page's Effect list (Trigger Selected Effect)
std::vector<std::string> g_cats, g_packNames;  // the categories and packs, in the order the effects have them, built-in first
void buildEffectRows();
void KEROSENE_CALL onReloadEffects(void*);
#ifndef CHAOS_VI_VERSION
#define CHAOS_VI_VERSION "0.22.0"
#endif
constexpr const char* kVersion = CHAOS_VI_VERSION;  // synced from Cargo.toml via build.rs so update check & UI stay current
#include "workshop.inc"  // v0.13.6: browsing and installing packs from the Chaos VI Workshop
#include "owncast.inc"   // Owncast chat voting via host CONNECT proxy
bool g_pickerOpen = false;
double g_pickerClosedAt = -1;  // the game's keyboard stays blocked a moment after closing, so Esc doesn't pause it
std::string g_pickerSearch;
bool g_pickerSearchActive = false;
int g_pickerSel = 0;  // a row of the filtered list, or (v0.11.3) one of the rows above it: kRowSearch, kRowCat, kRowPack
constexpr int kPickerRows = 16;
constexpr int kRowSearch = -4, kRowSort = -3, kRowCat = -2, kRowPack = -1;
int g_pickerCat = 0, g_pickerPack = 0;  // 0: all; else the n-th category / pack
int g_pickerSort = 0;                   // 0 A-Z, 1 Category, 2 Pack (kept between openings)
const char* const kSortNames[] = {"A-Z", "Category", "Pack"};
// The categories and packs (v0.12.6: made once, by buildEffectRows, at load and on Reload Effects).
const std::vector<std::string>& pickerCats() { return g_cats; }
const std::vector<std::string>& pickerPacks() { return g_packNames; }

bool g_pickerBind = false;
int g_bindWait = -1;  // the effect waiting for its key, or -1
std::string g_bindNote;
std::vector<int> g_fxKeys;  // each effect's hotkey, 0 for none
std::string fxKeyName(int i) { return std::string("Chaos VI Effect Hotkeys/") + kEffects[size_t(i)].name; }
void loadFxKeys() {  // after the effects are loaded, or loaded again
    g_bindWait = -1;
    g_bindNote.clear();
    g_fxKeys.assign(size_t(kCount), 0);
    for (int i = 0; i < kCount; ++i) {
        const std::string k = fxKeyName(i);
        for (const auto& kv : menu::g_ini)
            if (kv.first == k) g_fxKeys[size_t(i)] = int(strtol(kv.second.c_str(), nullptr, 10));
    }
}
void setFxKey(int i, int code) {
    g_fxKeys[size_t(i)] = code;
    const std::string k = fxKeyName(i);
    auto& ini = menu::g_ini;  // writeIni keeps every value there that has no menu row
    ini.erase(std::remove_if(ini.begin(), ini.end(), [&k](const auto& kv) { return kv.first == k; }), ini.end());
    if (code) ini.emplace_back(k, std::to_string(code));
    menu::g_dirty = true;
    menu::g_dirtyAt = GetTickCount64();
}
void bindKey(const KeyEv& k) {
    const int i = g_bindWait;
    if (i < 0 || i >= int(g_fxKeys.size())) { g_bindWait = -1; return; }
    const int code = menu::capturePress(k.key, k.ctrl, k.shift, k.repeat);
    if (code == menu::kCapWait) return;
    if (code > 0) {  // one key, one action
        const std::pair<int, const char*> own[] = {{g_hkChaos, "Chaos Mode"}, {g_hkMenu, "the menu"}, {g_hkList, "the effect list"},
                                                   {g_hkPause, "Pause Chaos"}, {g_hkRandom, "Random Effect"}};
        const char* taken = nullptr;
        for (const auto& o : own)
            if (o.first == code) taken = o.second;
        for (int j = 0; j < kCount && !taken; ++j)
            if (j != i && g_fxKeys[size_t(j)] == code) taken = kEffects[size_t(j)].name;
        if (taken) {
            g_bindNote = hotkeyName(code) + " is already used for " + taken + ". Press another key, or Esc.";
            return;
        }
    }
    g_bindWait = -1;
    g_bindNote.clear();
    if (code != menu::kCapCancel) setFxKey(i, code);
}
struct PickerSavedState {
    std::string search;
    int sel = 0, cat = 0, pack = 0, sort = 0;
};
PickerSavedState g_pickerSavedList, g_pickerSavedBind;

void closePicker() {
    PickerSavedState& dst = g_pickerBind ? g_pickerSavedBind : g_pickerSavedList;
    dst = {g_pickerSearch, g_pickerSel, g_pickerCat, g_pickerPack, g_pickerSort};
    g_pickerOpen = false;
    g_pickerBind = false;
    g_pickerSearchActive = false;
    g_bindWait = -1;
    g_bindNote.clear();
    g_pickerClosedAt = g_now;
}
void openPicker(bool bind) {
    menu::close();
    g_pickerOpen = true;
    g_pickerBind = bind;
    g_pickerSearchActive = false;
    g_bindWait = -1;
    g_bindNote.clear();
    const PickerSavedState& src = bind ? g_pickerSavedBind : g_pickerSavedList;
    g_pickerSearch = src.search;
    g_pickerSel = src.sel;
    g_pickerCat = src.cat;
    g_pickerPack = src.pack;
    g_pickerSort = src.sort;
}
void KEROSENE_CALL onEffectHotkeys(void*) { openPicker(true); }

bool pickerMatch(int i, const std::string* cat, const std::string* pack) {
    if (cat && *cat != kEffects[size_t(i)].category) return false;
    if (pack && *pack != packOf(i)) return false;
    if (g_pickerSearch.empty()) return true;
    std::string hay = std::string(kEffects[i].name) + " " + kEffects[i].category + " " + packOf(i);
    for (char& ch : hay) ch = char(tolower((unsigned char)ch));
    return hay.find(g_pickerSearch) != std::string::npos;
}
// v0.12.6: the filtered list is kept and only made again when the search, a filter or the effects change.
struct PickerCache { std::string search; int cat = -1, pack = -1, count = -1, sort = -1; std::vector<int> list; } g_pickerCache;
std::vector<int> pickerListNow();
const std::vector<int>& pickerList() {
    PickerCache& c = g_pickerCache;
    if (c.count != kCount || c.cat != g_pickerCat || c.pack != g_pickerPack || c.search != g_pickerSearch || c.sort != g_pickerSort) {
        c.list = pickerListNow();
        c.count = kCount, c.cat = g_pickerCat, c.pack = g_pickerPack, c.search = g_pickerSearch, c.sort = g_pickerSort;
    }
    return c.list;
}
std::vector<int> pickerListNow() {
    std::string cat, pack;
    const std::string *c = nullptr, *p = nullptr;
    if (g_pickerCat > 0) {
        const std::vector<std::string>& v = pickerCats();
        if (g_pickerCat <= int(v.size())) cat = v[size_t(g_pickerCat - 1)], c = &cat;
    }
    if (g_pickerPack > 0) {
        const std::vector<std::string>& v = pickerPacks();
        if (g_pickerPack <= int(v.size())) pack = v[size_t(g_pickerPack - 1)], p = &pack;
    }
    std::vector<int> out;
    for (int i = 0; i < kCount; ++i)
        if (pickerMatch(i, c, p)) out.push_back(i);
    auto lower = [](const std::string& t) {
        std::string r = t;
        for (char& ch : r) ch = char(tolower((unsigned char)ch));
        return r;
    };
    std::vector<std::string> keys(static_cast<size_t>(kCount));
    for (int i : out) {
        const std::string name = lower(kEffects[i].name);
        keys[size_t(i)] = g_pickerSort == 1 ? lower(kEffects[i].category) + '\x01' + name
                         : g_pickerSort == 2 ? lower(packOf(i)) + '\x01' + name
                                             : name;
    }
    std::stable_sort(out.begin(), out.end(), [&keys](int a, int b) { return keys[size_t(a)] < keys[size_t(b)]; });
    return out;
}

void setChaos(bool on) {
    if (g_masterItem) menu::item_set_toggle(g_masterItem, on ? 1 : 0);  // the menu row follows
    onMaster(nullptr, on ? 1 : 0);
    char m[96];
    snprintf(m, sizeof m, "Chaos Mode on (%s to stop)", actionBindingLabel(ACT_CHAOS, g_hkChaos).c_str());
    notify(on ? m : "Chaos Mode off");
}

void pickerKey(const KeyEv& ev) {
    KeyEv k = ev;
    if (g_pickerBind) {  // opened from the menu, so the pad moves around it too
        switch (k.key) {
        case menu::kPadUp: k.key = VK_UP; break;
        case menu::kPadDown: k.key = VK_DOWN; break;
        case menu::kPadLeft: k.key = VK_LEFT; break;
        case menu::kPadRight: k.key = VK_RIGHT; break;
        case menu::kPadA: k.key = VK_RETURN; break;
        case menu::kPadB: k.key = VK_ESCAPE; break;
        default: break;
        }
    }
    const std::vector<int> list = pickerList();  // a copy: the keys below may change the filter
    const int n = int(list.size());
    const bool onList = g_pickerSel >= 0;
    auto cycle = [&](int& v, int count, int dir) {
        v = (v + dir + count + 1) % (count + 1);  // 0 (All) .. count
        g_pickerSel = g_pickerSel >= 0 ? 0 : g_pickerSel;
    };
    switch (k.key) {
    case VK_ESCAPE: {
        if (g_pickerSearchActive) {
            g_pickerSearchActive = false;
            g_pickerClosedAt = g_now;  // keep Esc release from opening pause menu
            return;
        }
        const bool back = g_pickerBind;
        closePicker();
        if (back) menu::open();  // Effect Hotkeys: back to Settings, where it was opened
        return;
    }
    case VK_UP:
        g_pickerSearchActive = false;
        if (g_pickerSel > 0) --g_pickerSel;
        else if (g_pickerSel == 0) g_pickerSel = kRowPack;
        else if (g_pickerSel > kRowSearch) --g_pickerSel;
        else g_pickerSel = n ? n - 1 : kRowSearch;  // from Search: round to the last effect
        return;
    case VK_DOWN:
        g_pickerSearchActive = false;
        if (g_pickerSel < 0) g_pickerSel = g_pickerSel == kRowPack ? (n ? 0 : kRowSearch) : g_pickerSel + 1;
        else g_pickerSel = g_pickerSel + 1 < n ? g_pickerSel + 1 : kRowSearch;  // from the last effect: round to Search
        return;
    case VK_LEFT: case VK_RIGHT: {
        if (g_pickerSearchActive) return;
        const int dir = k.key == VK_RIGHT ? 1 : -1;
        if (g_pickerSel == kRowSort) {
            g_pickerSort = (g_pickerSort + dir + 3) % 3;
        } else if (g_pickerSel == kRowCat) cycle(g_pickerCat, int(pickerCats().size()), dir);
        else if (g_pickerSel == kRowPack) cycle(g_pickerPack, int(pickerPacks().size()), dir);
        return;
    }
    case VK_PRIOR:
        g_pickerSearchActive = false;
        if (onList) g_pickerSel = std::max(0, g_pickerSel - kPickerRows);
        return;
    case VK_NEXT:
        g_pickerSearchActive = false;
        if (onList) g_pickerSel = std::max(0, std::min(n - 1, g_pickerSel + kPickerRows));
        return;
    case VK_HOME:
        g_pickerSearchActive = false;
        g_pickerSel = kRowSearch;
        return;
    case VK_END:
        g_pickerSearchActive = false;
        g_pickerSel = std::max(0, n - 1);
        return;
    case VK_RETURN:
        if (g_pickerSearchActive) {
            g_pickerSearchActive = false;
            if (n) g_pickerSel = 0;
            return;
        }
        if (g_pickerSel == kRowSearch) {
            if (!k.repeat) g_pickerSearchActive = true;
            return;
        }
        if (!k.repeat && g_pickerSel >= 0 && g_pickerSel < n) {
            const int i = list[size_t(g_pickerSel)];
            if (g_pickerBind) {
                g_bindWait = i;
                g_bindNote.clear();
            } else {
                startEffect(i);
            }
        }
        else if (!onList && n) g_pickerSel = 0;  // Enter on a filter row: down to the effects
        return;
    case VK_BACK:
        if (!g_pickerSearchActive && g_pickerSel != kRowSearch) return;
        if (!g_pickerSearch.empty()) g_pickerSearch.pop_back();
        return;
    }
    if (!g_pickerSearchActive || k.ctrl || g_pickerSearch.size() >= 24) return;
    char ch = 0;
    if (k.key >= 'A' && k.key <= 'Z') ch = char(k.key - 'A' + 'a');
    else if (k.key >= '0' && k.key <= '9') ch = char(k.key);
    else if (k.key == VK_SPACE) ch = ' ';
    else if (k.key == VK_OEM_MINUS) ch = '-';
    if (ch) g_pickerSearch += ch;
}

bool pickerUses(const KeyEv& k) {  // a press the open list moves or searches with
    if (k.ctrl) return false;
    switch (k.key) {
    case VK_UP: case VK_DOWN: case VK_LEFT: case VK_RIGHT: case VK_PRIOR: case VK_NEXT: case VK_HOME: case VK_END:
    case VK_RETURN: case VK_ESCAPE: return true;
    case VK_BACK: return g_pickerSearchActive || g_pickerSel == kRowSearch;
    case VK_SPACE: case VK_OEM_MINUS: return g_pickerSearchActive;
    default: return g_pickerSearchActive && ((k.key >= 'A' && k.key <= 'Z') || (k.key >= '0' && k.key <= '9'));
    }
}
bool isHotkey(int code) {
    return code == g_hkChaos || code == g_hkMenu || code == g_hkList || code == g_hkPause || code == g_hkRandom ||
           std::find(g_fxKeys.begin(), g_fxKeys.end(), code) != g_fxKeys.end();
}
void runHostAction(HostAction act) {
    switch (act) {
    case ACT_CHAOS:
        setChaos(!g_on);
        break;
    case ACT_PAUSE:
        if (!g_on) notify("Chaos Mode isn't on");
        else setPaused(!g_paused);
        break;
    case ACT_RANDOM:
        triggerRandom();
        break;
    case ACT_MENU:
        menu::g_closeKey = actionBindingLabel(ACT_MENU, g_hkMenu);
        if (menu::g_open) menu::close();
        else {
            if (g_pickerOpen) closePicker();
            menu::open();
        }
        break;
    case ACT_LIST:
        if (g_pickerOpen) closePicker();
        else openPicker(false);
        break;
    case ACT_COUNT:
        break;
    }
}
void hotkeyTick() {
    if (menu::g_open) menu::g_closeKey = actionBindingLabel(ACT_MENU, g_hkMenu);
    const uint32_t pending = g_pendingActions.exchange(0, std::memory_order_acq_rel);
    if (pending && !menu::capturing() && !(g_pickerOpen && g_bindWait >= 0)) {
        for (int a = 0; a < ACT_COUNT; ++a) {
            if (pending & (1u << a)) runHostAction(HostAction(a));
        }
    }
    std::vector<KeyEv> keys;
    {
        std::lock_guard<std::mutex> lock(g_keyMu);
        keys.swap(g_keys);
    }
    for (const KeyEv& k : keys) {
        if (menu::capturing()) {  // a hotkey row takes this press: nothing else sees it
            menu::key(k.key, k.ctrl, k.shift, k.repeat);
            continue;
        }
        if (g_pickerOpen && g_bindWait >= 0) {  // Effect Hotkeys waits for a key: the same
            bindKey(k);
            continue;
        }
        // v0.14.9 (plain keys as hotkeys): what the open menu or list types or moves with stays theirs
        if (menu::uses(k.key, k.ctrl, k.shift)) {
            menu::key(k.key, k.ctrl, k.shift, k.repeat);
            continue;
        }
        if (g_pickerOpen && pickerUses(k)) {
            pickerKey(k);
            continue;
        }
        // Shift held to run doesn't stop a key set without it, unless Shift with that key is a hotkey of its own.
        const bool shift = k.shift && (k.ctrl || isHotkey(int(k.key) | menu::kKeyShift));
        auto is = [&k, shift](int code) {
            return code && !k.repeat && k.key == DWORD(code & 0xFFFF) && k.ctrl == ((code & menu::kKeyCtrl) != 0) &&
                   shift == ((code & menu::kKeyShift) != 0);
        };
        if (!hasHostAction(ACT_CHAOS) && is(g_hkChaos)) {  // Chaos Mode on / off (v0.10.12; until then the menu)
            runHostAction(ACT_CHAOS);
            continue;
        }
        if (!hasHostAction(ACT_PAUSE) && is(g_hkPause)) {  // v0.14.7: Pause Chaos
            runHostAction(ACT_PAUSE);
            continue;
        }
        if (!hasHostAction(ACT_RANDOM) && is(g_hkRandom)) {  // v0.14.7: a random effect now (Chaos Mode on or off)
            runHostAction(ACT_RANDOM);
            continue;
        }
        if (!hasHostAction(ACT_MENU) && is(g_hkMenu)) {  // the menu (v0.10.12)
            runHostAction(ACT_MENU);
            continue;
        }
        if (!hasHostAction(ACT_LIST) && is(g_hkList)) {  // the effect list
            runHostAction(ACT_LIST);
            continue;
        }
        if (menu::g_open) menu::key(k.key, k.ctrl, k.shift, k.repeat);
        else if (g_pickerOpen) pickerKey(k);
        else
            for (int i = 0; i < kCount && i < int(g_fxKeys.size()); ++i)  // v0.14.9: Effect Hotkeys
                if (is(g_fxKeys[size_t(i)])) {
                    startEffect(i);
                    break;
                }
    }
    // While menus or active search/bind capture are open, keep keyboard from the game;
    // when browsing the effect list normally, only block list navigation keys so WASD stays usable in-game.
    uint32_t block = 0;
    const bool pickerLockKbd = g_pickerOpen && (g_pickerSearchActive || g_bindWait >= 0 || g_pickerBind);
    if (pickerLockKbd || g_now - g_pickerClosedAt < 0.3 || menu::blocking() || peeLocked()) block |= VH_BLOCK_KEYBOARD;
    if (menu::blocking() || peeLocked() || (g_pickerOpen && g_pickerBind)) block |= VH_BLOCK_PAD_NAV;  // v0.13.0: the pad's d-pad, A and B too while you pee
    if (block) blockGameInput(block);
    if (g_pickerOpen && !pickerLockKbd) {
        for (int vk : {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_PRIOR, VK_NEXT, VK_HOME, VK_END, VK_RETURN, VK_ESCAPE})
            blockGameKey(vk);
        if (g_pickerSel == kRowSearch) blockGameKey(VK_BACK);
    }
    if (g_noPause) {
        for (int vk : {int(VK_ESCAPE), int('P'), int('M')}) blockGameKey(vk);
    }
}

void drawPicker() {
    if (!g_pickerOpen) return;
    const std::vector<int>& list = pickerList();
    const int n = int(list.size());
    if (g_pickerSel >= 0) g_pickerSel = n ? std::min(g_pickerSel, n - 1) : kRowSearch;
    const float x0 = 0.03f, w = 0.30f, rowH = 0.027f;
    float y = 0.14f;
    const float h = 0.10f + rowH * 3 + rowH * kPickerRows + 0.045f;
    drawRect(x0 - 0.008f, y - 0.010f, w + 0.016f, h, 0x000000C8);
    drawText(g_pickerBind ? "Effect Hotkeys" : "Chaos VI Effects", x0, y, 0.030f, 0xFF4FA3FF, 0);
    char line[160];
    snprintf(line, sizeof line, "%d of %d", n, kCount);
    drawText(line, x0 + w, y + 0.008f, 0.017f, 0xFFFFFF99, 2);
    y += 0.040f;
    {
        const std::vector<std::string>&cats = pickerCats(), &packs = pickerPacks();
        const std::string cat = g_pickerCat > 0 && g_pickerCat <= int(cats.size()) ? cats[size_t(g_pickerCat - 1)] : "All";
        const std::string pack = g_pickerPack > 0 && g_pickerPack <= int(packs.size()) ? packs[size_t(g_pickerPack - 1)] : "All";
        const int rows[4] = {kRowSearch, kRowSort, kRowCat, kRowPack};
        for (int r : rows) {
            if (r == kRowSearch) {
                if (g_pickerSearchActive)
                    snprintf(line, sizeof line, "Search: %s_", g_pickerSearch.c_str());
                else if (g_pickerSearch.empty())
                    snprintf(line, sizeof line, g_pickerSel == r ? "Search: [Enter to type]" : "Search: (Enter)");
                else
                    snprintf(line, sizeof line, "Search: %s", g_pickerSearch.c_str());
            } else if (r == kRowSort) snprintf(line, sizeof line, "Sort:  < %s >", kSortNames[g_pickerSort]);
            else if (r == kRowCat) snprintf(line, sizeof line, "Category:  < %s >", cat.c_str());
            else snprintf(line, sizeof line, "Pack:  < %s >", pack.c_str());
            if (g_pickerSel == r) drawRect(x0 - 0.004f, y - 0.003f, w + 0.008f, rowH, 0xFF4FA366);
            drawText(line, x0, y, 0.019f, 0x3DA5FFFF, 0);
            y += rowH;
        }
        y += 0.007f;
    }
    const int focus = std::max(0, g_pickerSel);
    const int first = std::max(0, std::min(focus - kPickerRows / 2, n - kPickerRows));
    for (int r = 0; r < kPickerRows && first + r < n; ++r) {
        const int i = list[size_t(first + r)];
        const bool sel = first + r == g_pickerSel;
        const bool running = isActive(i);
        if (sel) drawRect(x0 - 0.004f, y - 0.003f, w + 0.008f, rowH, 0xFF4FA366);
        drawText(kEffects[i].name, x0, y, 0.019f, 0xFFFFFFFF, 0);
        if (g_pickerBind) {
            const int code = i < int(g_fxKeys.size()) ? g_fxKeys[size_t(i)] : 0;
            const bool wait = i == g_bindWait;
            drawText(wait ? "press a key..." : hotkeyName(code).c_str(), x0 + w, y, 0.016f, wait || code ? 0x3DA5FFFF : 0xFFFFFF88, 2);
        } else {
            const bool poolOff = !running && weightOf(i) == 0;
            const std::string right = running ? std::string("running")
                                      : poolOff ? (std::string("OFF  ") + kEffects[i].category)
                                                : std::string(kEffects[i].category);
            drawText(right.c_str(), x0 + w, y, 0.016f, running ? 0x3DA5FFFF : (poolOff ? 0xFFFFFF44 : 0xFFFFFF88), 2);
        }
        y += rowH;
    }
    if (n == 0) drawText("Nothing matches", x0, y, 0.019f, 0xFFFFFF88, 0);
    if (g_pickerBind) {  // two lines: what the keys do, or why a press wasn't taken
        const std::string t = g_bindWait >= 0 ? (!g_bindNote.empty() ? g_bindNote
                                                                     : "Press the key, with Ctrl or Shift if you like. Backspace clears it, Esc keeps the one it has")
                              : g_pickerSearchActive ? "Type to filter, Enter or Down to pick, Backspace deletes, Esc stops typing"
                                                     : "Up/Down pick, Left/Right filter, Enter sets key (or types on Search), Esc goes back";
        float fy = 0.14f + h - 0.042f;
        for (const std::string& l : menu::wrap(t, 66)) {
            drawText(l.c_str(), x0, fy, 0.015f, 0xFFFFFFAA, 0);
            fy += 0.017f;
        }
        return;
    }
    char foot[160];
    if (g_pickerSearchActive)
        snprintf(foot, sizeof foot, "Type to filter, Enter/Down picks, Backspace deletes, Esc stops typing");
    else
        snprintf(foot, sizeof foot, "Up/Down pick, Left/Right filter, Enter runs (or activates Search), Esc or %s closes", actionBindingLabel(ACT_LIST, g_hkList).c_str());
    drawText(foot, x0, 0.14f + h - 0.040f, 0.015f,
             0xFFFFFFAA, 0);
}

void KEROSENE_CALL onRunning(void*, char* out, uint32_t cap) { snprintf(out, cap, "%d", int(g_active.size())); }

void KEROSENE_CALL onVersionInfo(void*, char* out, uint32_t n) { snprintf(out, n, "%s", kVersion); }

// Everything set up once, on the UI fiber's first frame (the game is running by then).
void setup() {
    char msg[200];
    g_pickerOpen = g_pickerBind = false;
    g_bindWait = -1;
    {
        std::lock_guard<std::mutex> lock(g_keyMu);
        g_keys.clear();
    }
    g_on = false;
    g_active.clear();
    g_recent.clear();
    g_lastIdx = -1;
    g_optCount = 0;
    g_godOn = false;
    g_fly.on = false;
    g_safeFrom = g_ejectFrom = -1;
    g_heartbeat = GetTickCount();
    g_chatStop = false;
    g_next = g_now + g_interval;
    srand(unsigned(GetTickCount()));
    loadPacks();
    luapk::load();  // v0.12.0: the .lua files in the same pack folders
    g_enabled.assign(size_t(kCount), 1);
    g_fxOn.assign(size_t(kCount), 1);
    g_weight.assign(size_t(kCount), 5);
    for (int i = 0; i < kCount; ++i) catIndex(kEffects[size_t(i)].category);
    g_carRain.peds = false;
    g_carRain.rate = 2.f;
    g_pedRain.peds = true;
    g_pedRain.rate = 6.f;  // v0.13.0 ("make more frequents peds falling in ped rain"): 6 a second at most (was 3)
    g_animalRain.peds = true;
    g_animalRain.animals = true;
    g_animalRain.rate = 3.f;
    g_falling.clear();
    // The model key hash, checked against two keys taken from the game's own table (Kerosene models.cpp).
    if (modelKey("buffalo") != 0x4A107770FE63D53Aull || modelKey("player_story000_00") != 0x6B13B6B43F959856ull)
        logLine("chaos: model key hash doesn't match the game's; Car/Ped Rain won't find models");
    g_nearbyOk = nativeExists(kNearbyPeds) && nativeExists(kNearbyVehicles);
    if (!g_nearbyOk) logLine("chaos: nearby ped/vehicle natives missing; effects that need them are skipped");

    const char* from = menu::loadSaved();
    snprintf(msg, sizeof msg, "Chaos VI %s: settings from %s; %s starts/stops Chaos Mode, %s opens the menu, %s the effect list",
             kVersion, from ? from : "defaults", actionBindingLabel(ACT_CHAOS, g_hkChaos).c_str(),
             actionBindingLabel(ACT_MENU, g_hkMenu).c_str(), actionBindingLabel(ACT_LIST, g_hkList).c_str());
    logLine(msg);

    const KeroMenu page = menu::menu_create("Chaos VI");
    const KeroMenu effects = menu::menu_create("Chaos VI Effects");

    menu::add_header(page, "Chaos");
    g_masterItem = menu::add_toggle(page, "Chaos Mode", "A random effect every few seconds. Ctrl+L switches it on and off; Ctrl+. opens this menu; Ctrl+, opens the effect list to run one at will (by default).", 0, onMaster, nullptr);
    menu::add_info(page, "Next Effect In", "Time until the next random effect.", onNext, nullptr);
    menu::add_info(page, "Running Effects", "Timed effects running now.", onRunning, nullptr);
    menu::add_action(page, "Reload Effects", "Loads every effect pack again (mods\\ChaosVI\\effects), so new or changed packs "
        "work without restarting the game. Running effects are stopped first and a vote is called off. Your weights are kept.",
        onReloadEffects, nullptr);
    {
        const KeroMenu set = menu::menu_create("Chaos VI Settings");
        menu::add_link(page, "Chaos VI Settings", "Hotkeys, starting on game load, how votes count, developer options.", set);
        // 0.11.2-0.11.4 kept a list choice under these labels; carried over once as the key it named.
        const char* const oldLabels[3] = {"Chaos VI Settings/Chaos Mode On/Off", "Chaos VI Settings/Open Menu", "Chaos VI Settings/Effect List"};
        const char* const newLabels[3] = {"Chaos VI Settings/Chaos Mode Key", "Chaos VI Settings/Menu Key", "Chaos VI Settings/Effect List Key"};
        for (int k = 0; k < 3; ++k) {
            bool has = false;
            std::string old;
            for (const auto& kv : menu::g_ini) {
                has |= kv.first == newLabels[k];
                if (kv.first == oldLabels[k]) old = kv.second;
            }
            const int code = old.empty() ? 0 : codeOfChoice(atoi(old.c_str()));
            if (!has && code) {
                menu::g_ini.emplace_back(newLabels[k], std::to_string(code));
                menu::g_dirty = true;
                menu::g_dirtyAt = GetTickCount64();
            }
        }
        // v0.11.7: the defaults swapped; saved keys still at the old defaults are swapped once too.
        {
            bool marked = false;
            std::pair<std::string, std::string>* mk = nullptr;
            std::pair<std::string, std::string>* lk = nullptr;
            for (auto& kv : menu::g_ini) {
                marked |= kv.first == "Chaos VI Settings/_keys_swapped";
                if (kv.first == "Chaos VI Settings/Menu Key") mk = &kv;
                if (kv.first == "Chaos VI Settings/Effect List Key") lk = &kv;
            }
            if (!marked) {
                const std::string oldMenu = std::to_string(VK_OEM_COMMA | menu::kKeyCtrl), oldList = std::to_string(VK_OEM_PERIOD | menu::kKeyCtrl);
                if (mk && mk->second == oldMenu) mk->second = oldList;
                if (lk && lk->second == oldList) lk->second = oldMenu;
                menu::g_ini.emplace_back("Chaos VI Settings/_keys_swapped", "1");
                menu::g_dirty = true;
                menu::g_dirtyAt = GetTickCount64();
            }
        }
        const char* const how = " Pick it, then press the new key, alone or with Ctrl or Shift (Alt can't, the game keeps it). "
                                "The game gets the key too, so choose one it doesn't use. Esc keeps the old one.";
        menu::add_header(set, "Hotkeys");
        if (hasHostAction(ACT_CHAOS)) {
            menu::add_info(set, "Chaos Mode Key", "Starts and stops Chaos Mode. Rebind keyboard or gamepad chords in PengVIn -> Hotkeys.",
                onHostActionInfo, reinterpret_cast<void*>(ACT_CHAOS));
            menu::add_info(set, "Menu Key", "Opens and closes this menu. Rebind keyboard or gamepad chords in PengVIn -> Hotkeys.",
                onHostActionInfo, reinterpret_cast<void*>(ACT_MENU));
            menu::add_info(set, "Effect List Key", "Opens the list to run any effect at will. Rebind keyboard or gamepad chords in PengVIn -> Hotkeys.",
                onHostActionInfo, reinterpret_cast<void*>(ACT_LIST));
            menu::add_info(set, "Pause Chaos Key", "Pauses and resumes Chaos Mode. Rebind keyboard or gamepad chords in PengVIn -> Hotkeys.",
                onHostActionInfo, reinterpret_cast<void*>(ACT_PAUSE));
            menu::add_info(set, "Random Effect Key", "Starts a random effect right now. Rebind keyboard or gamepad chords in PengVIn -> Hotkeys.",
                onHostActionInfo, reinterpret_cast<void*>(ACT_RANDOM));
        } else {
            menu::item_set_saved(menu::add_key(set, "Chaos Mode Key", (std::string("Starts and stops Chaos Mode. "
                "If two actions share a key, Chaos Mode wins, then the menu.") + how).c_str(), g_hkChaos, onHkChaos, nullptr), 1);
            menu::item_set_saved(menu::add_key(set, "Menu Key", (std::string("Opens and closes this menu.") + how).c_str(), g_hkMenu, onHkMenu,
                nullptr), 1);
            menu::item_set_saved(menu::add_key(set, "Effect List Key", (std::string("Opens the list to run any effect at will.") + how).c_str(),
                g_hkList, onHkList, nullptr), 1);
            const char* const clear = " Backspace clears it. Not set until you give it a key.";
            menu::item_set_saved(menu::add_key(set, "Pause Chaos Key", (std::string("Pauses and resumes Chaos Mode: running effects switch "
                "off and every timer holds still; resuming switches them back on for the time they had left.") + how + clear).c_str(), g_hkPause,
                onHkPause, nullptr), 1);
            menu::item_set_saved(menu::add_key(set, "Random Effect Key", (std::string("Starts a random effect right now, from the ones "
                "you've given a weight, with Chaos Mode on or off.") + how + clear).c_str(), g_hkRandom, onHkRandom, nullptr), 1);
        }
        menu::add_link_action(set, "Effect Hotkeys", "Give any effect a key of its own: opens the effect list, where Enter sets an effect's key "
            "instead of running it. The keys work with Chaos Mode on or off.", onEffectHotkeys, nullptr);
        menu::g_closeKey = actionBindingLabel(ACT_MENU, g_hkMenu);  // v0.11.9: the keys line said Ctrl+, after the swap, the list's key
        menu::add_header(set, "Start");
        menu::item_set_saved(menu::add_toggle(set, "Start Chaos Mode on Game Load", "Chaos Mode starts by itself 5 s after you're in the "
            "game, every time it loads. Off: it waits for its hotkey or the menu.", 0, onAutoStart, nullptr), 1);
        menu::item_set_saved(menu::add_toggle(set, "Mission Fail / Loading Safety", "Stops active effects and holds the Chaos timer while "
            "the screen fades out, loads, or you die, then resumes 2 s after gameplay returns. Prevents infinite loading screens on Mission Fail / Retry.",
            1, onFailSafety, nullptr), 1);
        menu::add_header(set, "Sounds");
        menu::item_set_saved(menu::add_toggle(set, "Activation Sounds", "A sound each time an effect starts: the effect's own, if a "
            "pack has one for it (a sound file named like its .lua file), or else your own sound, saved as mods\\ChaosVI\\sounds\\activate.mp3 (or .ogg, .wav, .flac). "
            "Each effect's own sound can be switched off under Choose Effects. Switching it on plays the sound.", 1, onActSound, nullptr), 1);
        menu::item_set_saved(menu::add_int(set, "Sound Volume", "How loud the activation sounds are. Changing it plays the sound.", 80, 0, 100, 10, "%d%%", onSoundVol,
            nullptr), 1);
        menu::add_header(set, "Voting");
        {
            bool has = false;
            std::string old;
            for (const auto& kv : menu::g_ini) {
                has |= kv.first == "Chaos VI Settings/Show Votes On Screen";
                if (kv.first == "Chaos VI/Votes In Game") old = kv.second;
            }
            if (!has && !old.empty()) {
                menu::g_ini.emplace_back("Chaos VI Settings/Show Votes On Screen", old);
                menu::g_dirty = true;
                menu::g_dirtyAt = GetTickCount64();
            }
        }
        menu::item_set_saved(menu::add_toggle(set, "Voting", "Viewers vote on each next effect (with Twitch or Owncast Voting on in the "
            "main menu). Off: no votes at all, every effect is random; the chat settings stay as they are.", 1, onVotingOn,
            nullptr), 1);
        static const char* modes[] = {"Majority", "Proportional"};
        menu::item_set_saved(menu::add_list(set, "Voting Mode", "Majority: the option with the most votes wins (a tie is drawn). "
            "Proportional, as GTA V Chaos Mod's: each option's chance is its share of the votes, so 30% of the votes is a 30% "
            "chance. No votes at all: each as likely.", modes, 2, 0, onVoteMode, nullptr), 1);
        menu::item_set_saved(menu::add_toggle(set, "Show Votes On Screen", "The vote options and their votes on the left of the game "
            "screen. Off: only in OBS (Voting > Stream Overlay in the main menu), as GTA V Chaos Mod does.", 0, onVotesInGame, nullptr), 1);
        menu::item_set_saved(menu::add_toggle(set, "Viewers Can Change Their Vote", "Each viewer has one vote a round: sending more never "
            "adds up. On: their last one counts, so they can change their mind. Off: only their first counts.", 1, onVoteChange, nullptr), 1);
        const KeroMenu dev = menu::menu_create("Chaos VI Developer Options");
        menu::add_header(set, "More");
        menu::add_link(set, "Developer Options", "The splash screen, checking for updates and the version.", dev);
        menu::add_header(dev, "Menu");
        menu::item_set_saved(menu::add_toggle(dev, "Show Splash Screen", "The \"Chaos VI by Ghostdudes\" splash when Chaos Mode comes on.", 1,
            onSplash, nullptr), 1);
        menu::add_header(dev, "Updates");
        menu::add_action(dev, "Check for Updates", "Asks GitHub for the newest Chaos VI Linux release (github.com/MeltedHugo/ChaosVI-Linux/releases) "
            "and says whether it's newer than yours. Nothing is downloaded or installed.", ws::onCheckUpdates, nullptr);
        menu::add_info(dev, "Latest Release", "What the last check found. Downloads are on github.com/MeltedHugo/ChaosVI-Linux/releases.",
            ws::onLatest, nullptr);
        menu::add_header(dev, "About");
        menu::add_info(dev, "Version", "The Chaos VI you're running.", onVersionInfo, nullptr);
    }

    menu::add_header(page, "Timing");
    // The numbers are kept between sessions; Chaos Mode itself starts off every time, on purpose.
    menu::item_set_saved(menu::add_int(page, "New Effect Every", "Seconds between effects.", g_interval, 5, 300, 5, "%d s", onInterval, nullptr), 1);
    menu::item_set_saved(menu::add_int(page, "Short Effect Time", "How long short timed effects last (rains, gravity, slow motion, "
        "God Mode...).", g_shortSecs, 5, 300, 5, "%d s", onShort, nullptr), 1);
    menu::item_set_saved(menu::add_int(page, "Long Effect Time", "How long long timed effects last (weather, Invisible, body size, "
        "riots...).", g_longSecs, 10, 600, 10, "%d s", onLong, nullptr), 1);
    menu::item_set_saved(menu::add_toggle(page, "Meta Effects", "Now and then a meta effect changes the chaos itself: a faster or "
        "slower timer, longer or shorter effects, three at once or none, a hidden UI, recent effects again. Never in a vote; "
        "switch single ones off under Choose Effects > Meta.", 1, onMetaOn, nullptr), 1);
    menu::item_set_saved(menu::add_int(page, "Meta Effect Every", "Seconds between meta effects.", g_metaEvery, 60, 1800, 30, "%d s",
        onMetaEvery, nullptr), 1);
    // v0.10.27 ("all meta effect should be long effect timed. Maybe even give meta their own time option"): 0 s, the
    // default, is the Long Effect Time; a new name, so the old saved 60 s doesn't carry over.
    menu::item_set_saved(menu::add_int(page, "Meta Effect Length", "How long a meta effect lasts. 0 s (the default): the same as "
        "Long Effect Time.", g_metaSecs, 0, 600, 10, "metasecs", onMetaSecs, nullptr), 1);
    menu::item_set_saved(menu::add_toggle(page, "Show Overlay", "The timer bar and the list of running effects. Off: a corner message per effect.", 1, onOverlay, nullptr), 1);

    menu::add_header(page, "Voting");
    menu::item_set_saved(menu::add_toggle(page, "Twitch Voting",
        "Your Twitch chat votes on each next effect (1-4, then 5-8 the next round). Chat is read anonymously, with no login: "
        "Chaos VI connects to irc.chat.twitch.tv and sends only a made-up guest name and your channel name.",
        0, onVote, nullptr), 1);
    const bool text = true;
    if (text) {
        g_channelItem = menu::add_text_input(page, "Twitch Channel", "The channel whose chat votes (yours).",
                                            "Twitch channel name", "", onChannel, nullptr);
        menu::item_set_saved(g_channelItem, 1);
    }
    menu::add_info(page, "Twitch Status", "Whether chat is being read.", onChatStatus, nullptr);
    menu::item_set_saved(menu::add_toggle(page, "Owncast Voting",
        "Your Owncast chat votes on each next effect (1-4, then 5-8 the next round). Works with remote VPS instances via the "
        "host bridge: set your Owncast URL below. Leave Access Token blank for public chat (WebSocket), or set an Integration "
        "Token (HAS_ADMIN_ACCESS) for authenticated chat polling.",
        0, onOwncast, nullptr), 1);
    if (text) {
        g_owncastUrlItem = menu::add_text_input(page, "Owncast URL", "Your Owncast stream URL (e.g. https://stream.example.com).",
                                                "https://stream.example.com", "", onOwncastUrl, nullptr);
        menu::item_set_saved(g_owncastUrlItem, 1);
        g_owncastTokenItem = menu::add_text_input(page, "Owncast Token",
            "Optional Integration Access Token (from Owncast Admin > Integrations > Access Tokens). Masked in the menu; can also "
            "be set as Chaos VI/Owncast Token in ChaosVI.ini.",
            "optional (blank = public ws)", "", onOwncastToken, nullptr);
        menu::item_set_secret(g_owncastTokenItem, 1);
        menu::item_set_saved(g_owncastTokenItem, 1);
    }
    menu::add_info(page, "Owncast Status", "Whether Owncast chat is being read.", onOwncastStatus, nullptr);
    menu::add_info(page, "Stream Overlay",
        "While a vote is on, OBS can show the ballot: add a Browser source with this address (520 x 400). "
        "Overlays made for GTA V Chaos Mod (ws://127.0.0.1:9091) work too. Only this PC can reach it.",
        onOverlayStatus, nullptr);
    {
        bool have = false;
        std::string old;
        for (const auto& kv : menu::g_ini) {
            if (kv.first == "Chaos VI/Overlay Port Number") have = true;
            if (kv.first == "Chaos VI/Overlay Port") old = kv.second;
        }
        if (!have && !old.empty()) menu::g_ini.emplace_back("Chaos VI/Overlay Port Number", std::to_string(9091 + std::max(0, std::min(2, atoi(old.c_str())))));
    }
    menu::item_set_saved(menu::add_text_input(page, "Overlay Port Number",
        "The port the stream overlay uses: 9091 is the one GTA V Chaos Mod's overlays use. "
        "Type another (1024-65535) if a program already has it.",
        "port", "9091", onPortText, nullptr), 1);

    menu::add_header(page, "Effects");
    g_managePage = menu::menu_create("Chaos VI Enable / Disable Effects");
    g_manageMainLink = menu::add_link_hint(page, "Enable / Disable Effects",
        "Toggle whole meta-categories (Certainly Deadly, Probably Deadly, Difficult, Annoying, Harmless, Screen Effects, "
        "Uncategorized, or custom pack groups) or turn individual effects on and off. Everything saves automatically to ChaosVI.ini.",
        g_managePage, "");
    menu::add_link(page, "Choose Effects", "Weight each effect and each category: Default, more (+) or less (-) often, or Off. How "
        "often it comes up is its weight x its category's. Effect packs (mods\\ChaosVI\\effects\\<pack>) add theirs here too.", effects);
    const KeroMenu byPack = menu::menu_create("Chaos VI Effects by Pack");
    menu::add_link(page, "Effects by Pack", "The same effects and weights, grouped by the pack they come from (Chaos VI: the built-in "
        "ones). A change here is a change on Choose Effects too.", byPack);
    ws::setup(page);  // v0.13.6
    static std::vector<const char*> names;
    names.clear();
    for (int i = 0; i < kCount; ++i) names.push_back(kEffects[size_t(i)].name);
    g_pickItem = menu::add_list(page, "Effect", "Pick one to fire by hand.", names.data(), kCount, 0, onPick, nullptr);
    menu::add_action(page, "Trigger Selected Effect", "Fire the effect above right now.", onTrigger, nullptr);
    menu::add_action(page, "Trigger Random Effect", "Fire a random enabled effect right now.", onRandom, nullptr);
    menu::add_action(page, "Stop All Effects", "Undo every running timed effect now.", onStop, nullptr);
    menu::add_action(page, "Clean Up Chaos", "Stop every effect and delete what the chaos left lying around (fallen cars, "
        "peds and animals). Also makes you visible, unfrozen and solid again if an effect left you stuck.", onClean, nullptr);

    g_effectsPage = effects;
    g_byPackPage = byPack;
    buildEffectRows();
}

void buildEffectRows() {
    const KeroMenu effects = g_effectsPage, byPack = g_byPackPage;
    loadFxKeys();
    g_weightRow.assign(size_t(kCount), 0);
    g_soundRow.assign(size_t(kCount), 0);
    g_fxSound.assign(size_t(kCount), 1);
    // One header per category, in the order they first appear (v0.10.15: rows of a category placed elsewhere in the table
    // no longer start a second header).
    std::vector<std::string> cats;
    for (int i = 0; i < kCount; ++i)
        if (std::find(cats.begin(), cats.end(), kEffects[i].category) == cats.end()) cats.push_back(kEffects[i].category);
    // v0.11.1: each row is a weight (0-10, 5 by default) instead of on/off. The old on/off values are kept under the same
    // keys: on (1) becomes 5 the first time, off stays 0.
    bool weighted = false;
    for (const auto& kv : menu::g_ini) weighted |= kv.first == "Chaos VI Effects/_weights";
    if (!weighted) {
        for (auto& kv : menu::g_ini)
            if (kv.first.rfind("Chaos VI Effects/", 0) == 0 && kv.second == "1") kv.second = "5";
        menu::g_ini.emplace_back("Chaos VI Effects/_weights", "1");
        menu::g_dirty = true;
        menu::g_dirtyAt = GetTickCount64();
    }
    bool tpWeighted = false;
    for (const auto& kv : menu::g_ini) tpWeighted |= kv.first == "Chaos VI Effects/_tp_weights_v1";
    if (!tpWeighted) {
        for (const PackFx& p : g_packFx) {
            if (p.idx < 0 || p.idx >= kCount || p.def.weight <= 0 || p.def.weight == 5) continue;
            const std::string key = std::string("Chaos VI Effects/") + kEffects[size_t(p.idx)].name;
            const std::string val = std::to_string(std::min(10, p.def.weight));
            for (auto& kv : menu::g_ini)
                if (kv.first == key && kv.second == "5") kv.second = val;
        }
        menu::g_ini.emplace_back("Chaos VI Effects/_tp_weights_v1", "1");
        menu::g_dirty = true;
        menu::g_dirtyAt = GetTickCount64();
    }
    for (const std::string& cat : cats) {
        menu::add_header_note(effects, cat.c_str(), "Weight");
        const int c = catIndex(cat.c_str());
        const std::string catLabel = "All " + cat;
        const KeroItem cw = menu::add_int(effects, catLabel.c_str(), "This category's weight: every effect in it comes up this "
            "much more or less often (Default, or steps up and down from it). Off switches the whole category off.", 5, 0, 10, 1, "weight", onCatWeight, reinterpret_cast<void*>(intptr_t(c)));
        menu::item_set_saved(cw, 1);
        for (int i = 0; i < kCount; ++i) {
            if (cat != kEffects[i].category) continue;
            int start = 5;
            for (const PackFx& p : g_packFx)
                if (p.idx == i) start = p.def.startsOff ? 0 : p.def.weight > 0 ? std::min(10, p.def.weight) : 5;
            g_weight[size_t(i)] = start;
            g_enabled[size_t(i)] = start > 0;
            const KeroItem t = menu::add_int(effects, kEffects[i].name, kEffects[i].desc, start, 0, 10, 1, "weight", onWeight,
                                             reinterpret_cast<void*>(intptr_t(i)));
            g_weightRow[size_t(i)] = t;
            menu::item_set_saved(t, 1);
            for (const PackFx& p : g_packFx)  // v0.14.5: an effect with its own sound gets a Sound row under it
                if (p.idx == i && !p.sound.empty()) {
                    const std::string label = std::string(kEffects[i].name) + ": Sound";
                    const KeroItem st = menu::add_toggle(effects, label.c_str(), "This effect's own sound when it starts. Off: it plays "
                        "the default activation sound instead, like any other effect (Chaos VI Settings > Sounds). Switching it on plays it.", 1, onFxSound,
                        reinterpret_cast<void*>(intptr_t(i)));
                    g_soundRow[size_t(i)] = st;
                    menu::item_set_saved(st, 1);
                }
        }
    }
    // Effects by Pack (v0.11.2): the same weights, one header per pack, built-in first; not saved here (the rows on Choose
    // Effects are; each change is copied to the other).
    std::vector<std::string> packs;
    for (const char* preferred : {"ChaosVI Originals", "Chaos"})
        for (const PackFx& p : g_packFx)
            if (p.pack == preferred && std::find(packs.begin(), packs.end(), p.pack) == packs.end()) {
                packs.push_back(p.pack);
                break;
            }
    for (const PackFx& p : g_packFx)
        if (std::find(packs.begin(), packs.end(), p.pack) == packs.end()) packs.push_back(p.pack);
    g_packRow.assign(size_t(kCount), 0);
    for (const std::string& pk : packs) {
        int count = 0;
        for (int i = 0; i < kCount; ++i) count += pk == packOf(i);
        const std::string head = pk + ": " + std::to_string(count) +
                                 (count == 1 ? " effect" : " effects");
        menu::add_header_note(byPack, head.c_str(), "Weight");
        // v0.13.6: the pack's pack.json, if it has one: who made it and what it is, on a row of its own
        if (const PackInfo* pi = packInfoNamed(pk)) {
            if (!pi->author.empty() || !pi->description.empty() || !pi->version.empty()) {
                const std::string who = pi->author.empty() ? std::string("About this pack") : "by " + pi->author;
                std::string about = pi->description.empty() ? std::string("No description.") : pi->description;
                if (!pi->link.empty()) about += "  " + pi->link;
                menu::add_info(byPack, who.c_str(), about.c_str(), onPackVersion, reinterpret_cast<void*>(intptr_t(pi - g_packInfo.data())));
            }
        }
        for (const std::string& cat : cats)
            for (int i = 0; i < kCount; ++i) {
                if (pk != packOf(i) || cat != kEffects[size_t(i)].category) continue;
                const std::string label = std::string(kEffects[size_t(i)].name) + "  (" + cat + ")";
                g_packRow[size_t(i)] = menu::add_int(byPack, label.c_str(), kEffects[size_t(i)].desc, g_weight[size_t(i)], 0, 10, 1, "weight",
                                                     onWeight, reinterpret_cast<void*>(intptr_t(i)));
            }
    }
    g_cats = cats;
    g_packNames = packs;
    std::vector<std::string> names;
    for (int i = 0; i < kCount; ++i) names.push_back(kEffects[size_t(i)].name);
    if (g_pickItem) menu::setOptions(g_pickItem, names);

    // Enable / Disable Effects: dynamic meta-categories from Lua files (+ "Uncategorized" when omitted) + presets
    if (g_managePage) {
        const size_t nMc = g_metaCatNames.size();
        const std::vector<int> order = orderedMetaCats();
        g_metaMasterItems.assign(nMc, 0);
        g_metaSubMasterItems.assign(nMc, 0);
        g_metaSubLinks.assign(nMc, 0);
        g_metaSubListHdr.assign(nMc, 0);
        g_fxOnRow.assign(size_t(kCount), 0);

        menu::add_header_note(g_managePage, "Meta-Categories (Master)", "On / Off");
        for (int mc : order) {
            const std::string& nm = g_metaCatNames[size_t(mc)];
            const KeroItem mt = menu::add_toggle(g_managePage, nm.c_str(), metaCatDesc(nm), 1, onMetaMaster,
                                                 reinterpret_cast<void*>(intptr_t(mc)));
            g_metaMasterItems[size_t(mc)] = mt;
            g_metaCatOn[size_t(mc)] = 1;
            menu::item_set_saved(mt, 1);
        }
        menu::add_header_note(g_managePage, "Toggle Individual Effects", "Active");
        for (int mc : order) {
            const std::string& nm = g_metaCatNames[size_t(mc)];
            KeroMenu& sub = g_metaPageMap[nm];
            if (!sub) sub = menu::menu_create(("Chaos VI Meta: " + nm).c_str());
            const std::string lbl = (nm == "Screen Effects") ? nm : (nm + " Effects");
            const std::string dsc = "Open " + nm + " to toggle single effects on or off, or enable/disable the whole group at once.";
            g_metaSubLinks[size_t(mc)] = menu::add_link_hint(g_managePage, lbl.c_str(), dsc.c_str(), sub, "");
        }
        menu::add_header(g_managePage, "Quick Presets");
        menu::add_action(g_managePage, "Enable Everything", "Turns ON all meta-categories and every individual effect.", onPresetAll, nullptr);
        menu::add_action(g_managePage, "No Deadly Effects", "Turns OFF Certainly Deadly and Probably Deadly; keeps other categories ON. Individual toggles stay remembered.", onPresetNoDeadly, nullptr);
        menu::add_action(g_managePage, "Harmless Only", "Turns ON only Harmless effects and turns OFF all other meta-categories. Individual toggles stay remembered.", onPresetHarmlessOnly, nullptr);

        static const char* const kTypeLabels[] = {"Instant", "Short", "Long", "Meta"};
        for (int mc : order) {
            const std::string& nm = g_metaCatNames[size_t(mc)];
            const KeroMenu sub = g_metaPageMap[nm];
            if (!sub) continue;
            menu::add_header(sub, nm.c_str());
            const std::string mLbl = nm + " (Master)";
            const std::string mDsc = std::string("Master switch for this whole meta-category. Off pauses every effect below without losing your individual picks. ") + metaCatDesc(nm);
            g_metaSubMasterItems[size_t(mc)] = menu::add_toggle(sub, mLbl.c_str(), mDsc.c_str(), g_metaCatOn[size_t(mc)] ? 1 : 0, onMetaMaster,
                                                                reinterpret_cast<void*>(intptr_t(mc)));
            menu::add_action(sub, "Enable All in Category", "Switches the Master ON and turns every effect below ON.", onMetaEnableAll,
                             reinterpret_cast<void*>(intptr_t(mc)));
            menu::add_action(sub, "Disable All in Category", "Turns every effect below OFF so you can switch back on only the ones you want.", onMetaDisableAll,
                             reinterpret_cast<void*>(intptr_t(mc)));

            std::vector<int> idxList;
            for (int i = 0; i < kCount; ++i)
                if (kEffects[size_t(i)].metaCat == mc) idxList.push_back(i);
            std::stable_sort(idxList.begin(), idxList.end(), [](int a, int b) {
                return lowerAscii(kEffects[size_t(a)].name) < lowerAscii(kEffects[size_t(b)].name);
            });
            char listHdr[64];
            snprintf(listHdr, sizeof listHdr, "Effects (%d)", int(idxList.size()));
            g_metaSubListHdr[size_t(mc)] = menu::add_header_note(sub, listHdr, "");
            for (int i : idxList) {
                const Effect& fx = kEffects[size_t(i)];
                const int defOn = g_weight[size_t(i)] > 0 ? 1 : 0;
                if (size_t(i) < g_fxOn.size()) g_fxOn[size_t(i)] = char(defOn);
                const char* tName = (fx.len >= 0 && fx.len <= 3) ? kTypeLabels[fx.len] : "";
                const std::string fullDesc = std::string("[") + fx.category + (tName[0] ? std::string(" | ") + tName : "") + "] " + fx.desc;
                const KeroItem tr = menu::add_toggle(sub, fx.name, fullDesc.c_str(), defOn, onFxToggle,
                                                     reinterpret_cast<void*>(intptr_t(i)));
                g_fxOnRow[size_t(i)] = tr;
                menu::item_set_saved(tr, 1);
            }
        }
        refreshManageHints();
    }
}

// Reload Effects (v0.12.6): every running effect stopped and a vote called off, then, once nothing of a pack is still
// running or waiting (a Lua coroutine or spawn, a job on the worker), the pack effects are dropped, the pack DLLs closed
// and the Lua state shut, and the packs loaded again; the weight rows are made again with their saved values. A DLL
// still loaded after that (one opened again by an Insert reload of the plugins) stays the old one until the game restarts.
bool g_reloadWanted = false;
double g_reloadBy = 0;
void KEROSENE_CALL onReloadEffects(void*) {
    if (g_reloadWanted) return;
    stopAll();
    voteCancel();
    g_reloadWanted = true;
    g_reloadBy = g_now + 15.0;
    notify("Chaos VI: reloading effects...");
}
void reloadTick() {
    if (!g_reloadWanted) return;
    if (!g_jobs.empty() || g_jobRunning || !luapk::idle() || !g_active.empty()) {
        if (g_now > g_reloadBy) {
            g_reloadWanted = false;
            notify("Chaos VI: Reload Effects gave up: something was still running after 15 s. Try again in a moment.");
        }
        return;
    }
    g_reloadWanted = false;
    menu::pageReset(g_effectsPage);
    menu::pageReset(g_byPackPage);
    menu::pageReset(g_managePage);
    for (auto& kv : g_metaPageMap) menu::pageReset(kv.second);
    const int builtIn = kBuiltInCount;
    kEffects.resize(size_t(builtIn));
    kCount = builtIn;
    g_packFx.clear();
    g_packInfo.clear();
    g_metaCatNames.clear();
    g_metaCatOn.clear();
    luapk::unload();
    loadPacks();
    luapk::load();
    g_enabled.resize(size_t(kCount), 1);
    g_fxOn.resize(size_t(kCount), 1);
    g_weight.resize(size_t(kCount), 5);
    for (int i = 0; i < kCount; ++i) catIndex(kEffects[size_t(i)].category);
    buildEffectRows();
    g_pick = 0;
    g_lastIdx = -1;
    g_recent.clear();
    g_pickerSel = 0;
    g_pickerCat = g_pickerPack = 0;
    g_pickerCache.count = -1;
    char m[200];
    snprintf(m, sizeof m, "Chaos VI: effects reloaded: %d in all", kCount);
    notify(m);
    logLine(m);
}

void workerMain(void*) {
    static bool started = false;
    if (started) return;
    started = true;
    while (!g_chatStop) {
        if (!g_jobs.empty()) {
            const Job j = g_jobs.front();
            g_jobs.pop_front();
            g_jobRunning = true;
            j.fn(j.user);
            g_jobRunning = false;
        }
        WAIT(0);
    }
}

}  // namespace

extern "C" void chaos_init_once() {
    try {
        g_chatStop = false;
        if (!g_curlInitialized.exchange(true, std::memory_order_acq_rel)) {
            curl_global_init(CURL_GLOBAL_DEFAULT);
        }
        setup();
        chaos_pengvin_spawn_worker(workerMain, nullptr);
    } catch (...) {
    }
}

extern "C" void chaos_tick(double dt) {
    try {
        const double clamped = std::min(0.25, std::max(0.0, dt));
        onTick(nullptr, clamped);
        chaos_pengvin_sync_input(menu::g_open || g_pickerOpen,
                                 menu::g_edit != 0 || (g_pickerOpen && (g_pickerSearchActive || g_bindWait >= 0)));
    } catch (...) {
    }
}

extern "C" void chaos_on_key(uint8_t vk, bool down, uint16_t repeats, uint8_t modifiers) {
    try {
        const bool isCtrl = (modifiers & 0x01) != 0;   // PENGVIN_MOD_CTRL  = 1 << 0
        const bool isShift = (modifiers & 0x02) != 0;  // PENGVIN_MOD_SHIFT = 1 << 1
        const bool isAlt = (modifiers & 0x04) != 0;    // PENGVIN_MOD_ALT   = 1 << 2
        g_ctrlDown = isCtrl;
        g_shiftDown = isShift;
        onKey(static_cast<DWORD>(vk), repeats, 0, FALSE, isAlt ? TRUE : FALSE, repeats > 0 ? TRUE : FALSE, down ? FALSE : TRUE);
    } catch (...) {
    }
}

extern "C" void chaos_default_hotkeys(uint8_t* vks, uint8_t* mods) {
    try {
        if (!vks || !mods) return;
        int codes[ACT_COUNT] = {g_hkChaos, g_hkMenu, g_hkList, g_hkPause, g_hkRandom};
        static const char* const kIniKeys[ACT_COUNT] = {
            "Chaos VI Settings/Chaos Mode Key",
            "Chaos VI Settings/Menu Key",
            "Chaos VI Settings/Effect List Key",
            "Chaos VI Settings/Pause Chaos Key",
            "Chaos VI Settings/Random Effect Key",
        };
        auto scanFile = [&](const std::wstring& path) {
            FILE* f = _wfopen(path.c_str(), L"rb");
            if (!f) return false;
            char line[2048];
            bool swapped = false;
            std::string rawMenu, rawList;
            while (fgets(line, sizeof line, f)) {
                std::string s = line;
                while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
                if (s.empty() || s[0] == '#') continue;
                const size_t eq = s.find('=');
                if (eq == std::string::npos) continue;
                const std::string k = s.substr(0, eq), v = s.substr(eq + 1);
                if (k == "Chaos VI Settings/_keys_swapped") swapped = true;
                if (k == kIniKeys[ACT_MENU]) rawMenu = v;
                if (k == kIniKeys[ACT_LIST]) rawList = v;
                for (int a = 0; a < ACT_COUNT; ++a)
                    if (k == kIniKeys[a]) codes[a] = atoi(v.c_str());
            }
            fclose(f);
            if (!swapped) {
                const std::string oldMenu = std::to_string(VK_OEM_COMMA | menu::kKeyCtrl), oldList = std::to_string(VK_OEM_PERIOD | menu::kKeyCtrl);
                if (rawMenu == oldMenu) codes[ACT_MENU] = VK_OEM_PERIOD | menu::kKeyCtrl;
                if (rawList == oldList) codes[ACT_LIST] = VK_OEM_COMMA | menu::kKeyCtrl;
            }
            return true;
        };
        if (!scanFile(menu::iniPath())) scanFile(menu::pluginDir() + L"ChaosVI.ini");
        for (int a = 0; a < ACT_COUNT; ++a) {
            const int c = codes[a];
            vks[a] = uint8_t(c & 0xFF);
            mods[a] = ((c & menu::kKeyCtrl) ? 0x01 : 0) | ((c & menu::kKeyShift) ? 0x02 : 0);
        }
    } catch (...) {
    }
}

extern "C" void chaos_set_action_ids(uint32_t toggle_chaos, uint32_t toggle_menu, uint32_t toggle_list,
                                     uint32_t pause_chaos, uint32_t random_fx) {
    try {
        const uint32_t ids[ACT_COUNT] = {toggle_chaos, toggle_menu, toggle_list, pause_chaos, random_fx};
        for (int a = 0; a < ACT_COUNT; ++a) g_actionIds[a].store(ids[a], std::memory_order_release);
    } catch (...) {
    }
}

extern "C" void chaos_trigger_action(uint32_t slot) {
    try {
        if (slot < uint32_t(ACT_COUNT)) g_pendingActions.fetch_or(1u << slot, std::memory_order_release);
    } catch (...) {
    }
}

extern "C" void chaos_shutdown() {
    try {
        g_chatStop = true;
        g_chatWanted = false;
        g_owncastWanted = false;
        g_srvWanted = false;
        g_fallbackGithubProxy = false;
        syncBridgeConfig();
        std::thread ch, oc, sr;
        {
            std::lock_guard<std::mutex> lk(g_thrMx);
            ch = std::move(g_chatThread);
            oc = std::move(g_owncastThread);
            sr = std::move(g_srvThread);
        }
        if (ch.joinable()) ch.join();
        if (oc.joinable()) oc.join();
        if (sr.joinable()) sr.join();
        ws::shutdown();
        chaos_bridge_stop_game_relays();
        if (menu::g_dirty) {
            menu::g_dirty = false;
            menu::writeIni();
        }
        onUnload();
        if (g_curlInitialized.exchange(false, std::memory_order_acq_rel)) {
            curl_global_cleanup();
        }
    } catch (...) {
    }
}
