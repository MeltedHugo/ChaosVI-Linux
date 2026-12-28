#include "lua_natives.inc"

extern "C" void chaos_vk_set_deep_fry(bool enabled, float intensity);
extern "C" void chaos_vk_set_screen_fx(const char* name, bool enabled, float intensity);
extern "C" void chaos_vk_clear_all_fx();
extern "C" bool chaos_vk_pre_upscale_seen();

namespace luapk {
lua_State* L = nullptr;
struct LuaFx { int start = LUA_NOREF, tick = LUA_NOREF, stop = LUA_NOREF, usable = LUA_NOREF; int packN = -1; };
std::vector<LuaFx> g_fx;
std::string g_file;  // the file being loaded, for errors
int g_curFx = -1;    // v0.14.0: the Lua effect running now (for chaos.save / chaos.load)
ULONGLONG g_callStart = 0;
size_t g_mem = 0;
constexpr size_t kMemCap = 128u << 20;
constexpr ULONGLONG kCallMs = 250;

void* alloc(void*, void* ptr, size_t osize, size_t nsize) {
    if (nsize == 0) {
        if (ptr) g_mem -= osize;
        free(ptr);
        return nullptr;
    }
    const size_t old = ptr ? osize : 0;
    if (g_mem - old + nsize > kMemCap) return nullptr;  // Lua raises "not enough memory"
    void* p = realloc(ptr, nsize);
    if (p) g_mem = g_mem - old + nsize;
    return p;
}
void hook(lua_State* s, lua_Debug*) {
    if (g_callStart && GetTickCount64() - g_callStart > kCallMs) luaL_error(s, "took longer than %d ms (an endless loop?)", int(kCallMs));
}

// ---- entities and vectors ----
const char* const kEntityMeta = "ChaosEntity";
void pushEntity(lua_State* s, const Entity& e) {
    auto* p = static_cast<Entity*>(lua_newuserdatauv(s, sizeof(Entity), 0));
    *p = e;
    luaL_setmetatable(s, kEntityMeta);
}
Entity toEntity(lua_State* s, int i) {
    if (lua_isnoneornil(s, i) || (lua_isboolean(s, i) && !lua_toboolean(s, i))) return Entity{};
    if (lua_isinteger(s, i) && lua_tointeger(s, i) == 0) return Entity{};
    return *static_cast<Entity*>(luaL_checkudata(s, i, kEntityMeta));
}
int entEq(lua_State* s) { return lua_pushboolean(s, toEntity(s, 1) == toEntity(s, 2)), 1; }
int entStr(lua_State* s) {
    const Entity e = toEntity(s, 1);
    lua_pushfstring(s, "Entity(%p,%p)", reinterpret_cast<void*>(e.a), reinterpret_cast<void*>(e.b));
    return 1;
}
int entValid(lua_State* s) { return lua_pushboolean(s, toEntity(s, 1).valid()), 1; }
int entExists(lua_State* s) { return lua_pushboolean(s, exists(toEntity(s, 1))), 1; }
float field(lua_State* s, int i, const char* name, int n) {
    lua_getfield(s, i, name);
    if (lua_isnil(s, -1)) {
        lua_pop(s, 1);
        lua_rawgeti(s, i, n);
    }
    const float v = float(lua_tonumber(s, -1));
    lua_pop(s, 1);
    return v;
}
Vector3 toVec(lua_State* s, int i) {
    if (lua_isnoneornil(s, i)) return Vector3{};
    luaL_checktype(s, i, LUA_TTABLE);
    const int at = lua_absindex(s, i);
    return vec(field(s, at, "x", 1), field(s, at, "y", 2), field(s, at, "z", 3));
}
void pushVec(lua_State* s, const Vector3& v) {
    lua_createtable(s, 0, 3);
    lua_pushnumber(s, v.x);
    lua_setfield(s, -2, "x");
    lua_pushnumber(s, v.y);
    lua_setfield(s, -2, "y");
    lua_pushnumber(s, v.z);
    lua_setfield(s, -2, "z");
}

// ---- game commands ----
uint64_t* guardedNative(uint64_t id, const uint64_t* cells, int n) {
    uint64_t* res = nullptr;
    if (!sehGuard([&]() {
            nativeInit(id);
            for (int k = 0; k < n; ++k) nativePush64(cells[k]);
            res = nativeCall();
        })) {
        return nullptr;
    }
    return res;
}
int callNative(lua_State* s) {
    const LuaNative& n = kLuaNatives[size_t(lua_tointeger(s, lua_upvalueindex(1)))];
    uint64_t cells[64] = {};
    int nc = 0;
    for (int j = 0; n.args[j] && nc < 62; ++j) {
        const int i = j + 1;
        switch (n.args[j]) {
        case 'e': {
            const Entity e = toEntity(s, i);
            cells[nc++] = e.a;
            cells[nc++] = e.b;
            break;
        }
        case 'v': {
            const Vector3 v = toVec(s, i);
            memcpy(&cells[nc], &v, 16);
            nc += 2;
            break;
        }
        case 'f': {
            const float f = float(luaL_optnumber(s, i, 0));
            memcpy(&cells[nc++], &f, 4);
            break;
        }
        case 'b': cells[nc++] = lua_isboolean(s, i) ? (lua_toboolean(s, i) ? 1 : 0) : (luaL_optinteger(s, i, 0) != 0 ? 1 : 0); break;
        case 'i': {
            const int v = int(luaL_optinteger(s, i, 0));
            memcpy(&cells[nc++], &v, 4);
            break;
        }
        case 'h':
            cells[nc++] = lua_type(s, i) == LUA_TSTRING ? joaat(lua_tostring(s, i)) : uint32_t(luaL_optinteger(s, i, 0));
            break;
        default:  // 'a': a raw cell
            cells[nc++] = lua_isboolean(s, i) ? (lua_toboolean(s, i) ? 1 : 0) : uint64_t(luaL_optinteger(s, i, 0));
            break;
        }
    }
    const uint64_t* r = guardedNative(n.id, cells, nc);
    if (!r) return luaL_error(s, "%s.%s faulted inside the game", n.ns, n.name);
    switch (n.ret) {
    case '0': return 0;
    case 'b': lua_pushboolean(s, (r[0] & 0xFF) != 0); return 1;
    case 'i': lua_pushinteger(s, int32_t(uint32_t(r[0]))); return 1;
    case 'h': lua_pushinteger(s, uint32_t(r[0])); return 1;
    case 'f': {
        float f;
        memcpy(&f, r, 4);
        lua_pushnumber(s, f);
        return 1;
    }
    case 'e': {
        Entity e;
        memcpy(&e, r, 16);
        pushEntity(s, e);
        return 1;
    }
    case 'v': {
        Vector3 v;
        memcpy(&v, r, 16);
        pushVec(s, v);
        return 1;
    }
    default: lua_pushinteger(s, lua_Integer(r[0])); return 1;
    }
}
std::unordered_map<std::string, int> g_native;  // "NS.NAME" -> row
int nsIndex(lua_State* s) {  // __index of a namespace table: the command, made once and kept
    const char* ns = lua_tostring(s, lua_upvalueindex(1));
    const char* name = luaL_checkstring(s, 2);
    const auto it = g_native.find(std::string(ns) + "." + name);
    if (it == g_native.end()) return luaL_error(s, "there's no game command %s.%s", ns, name);
    lua_pushinteger(s, it->second);
    lua_pushcclosure(s, callNative, 1);
    lua_pushvalue(s, 2);
    lua_pushvalue(s, -2);
    lua_rawset(s, 1);
    return 1;
}

// ---- spawning: made on the worker fiber; the coroutine that asked waits for it ----
struct SpawnReq { int kind = 0; uint64_t key = 0; Vector3 pos{}; float heading = 0.f; bool done = false; Entity out; std::string why, what;
                  Entity target; uint32_t weapon = 0; uint32_t preset = 0; };  // kind 3 (v0.14.4): a weapon for target, not a spawn
void KEROSENE_CALL spawnJob(void* p) {
    SpawnReq* r = static_cast<SpawnReq*>(p);
    if (r->kind == 3) {  // chaos.giveWeapon: the game's inventory give (giveWeapon), in their hands with full ammo
        r->out = exists(r->target) && armPed(r->target, r->weapon) ? r->target : Entity{};
        r->done = true;
        return;
    }
    if (r->kind == 4) {  // chaos.dressDefault: puts the ped model's default story look (look 0) + fallback outfit on
        const char* why = "";
        const uint64_t m = exists(r->target) ? vh::invoke<uint64_t>(kGetEntityModel, r->target) : 0;
        const bool wearOk = m && looks::wearFrom(r->target, m, 0, &why);
        std::vector<looks::Piece> wornNow;
        int cov = 0;
        if (exists(r->target) && looks::worn(r->target, &wornNow)) cov = coveringCount(wornNow);
        int extra = 0;
        if (exists(r->target) && cov == 0) {
            static const uint64_t jason = modelKey("player_story000_01");
            const int gender = (m == jason) ? 1 : 2;
            for (int slot : {0, 2, 3}) {
                const OutfitPick pk = pickOutfit(slot, gender, 0);
                if (!pk.item) continue;
                const char* w2 = "";
                if (pk.pack ? wearExtra(r->target, pk.item, pk.pack, gender) : looks::wearItem(r->target, pk.item, &w2, 30)) ++extra;
            }
            wornNow.clear();
            if (looks::worn(r->target, &wornNow)) cov = coveringCount(wornNow);
        }
        char dm[220];
        snprintf(dm, sizeof dm, "chaos: dressDefault: wearFrom=%s (%s) worn=%zu cov=%d fallback=%d",
                 wearOk ? "ok" : "no", why && *why ? why : "ok", wornNow.size(), cov, extra);
        logLine(dm);
        if (exists(r->target)) ENTITY::SET_ENTITY_VISIBLE(r->target, TRUE);
        r->out = (wearOk || cov > 0) && exists(r->target) ? r->target : Entity{};
        r->done = true;
        return;
    }
    vh::invoke<void>(kRequestModel, r->key, FALSE);
    for (int waited = 0; waited < 8000 && !bool8(vh::invoke<uint64_t>(kHasModelLoaded, r->key)); waited += 50) {
        WAIT(50);
        vh::invoke<void>(kRequestModel, r->key, FALSE);
    }
    if (!bool8(vh::invoke<uint64_t>(kHasModelLoaded, r->key))) {
        r->why = "the model didn't load";
    } else {
        bool ok = false;
        if (r->kind == 0) {
            Vehicle v;
            ok = spawnVehicle(r->key, r->pos, r->heading, &v) && v.valid();
            if (ok && exists(v) && r->preset && nativeExists(kApplyPreset)) {
                ENTITY::SET_ENTITY_VISIBLE(v, TRUE);
                for (int i = 0; i < 3 && exists(v); ++i) WAIT(0);
                if (exists(v)) {
                    vh::invoke<void>(kApplyPreset, v, uint64_t(r->preset));
                    WAIT(0);
                    swapFixNow(v);
                }
            }
            r->out = v;
        } else if (r->kind == 1) {
            Ped q;
            ok = spawnPed(r->key, r->pos, r->heading, &q) && q.valid();
            r->out = q;
        } else {
            Object o;
            ok = spawnObject(r->key, r->pos, &o) && o.valid();
            r->out = o;
        }
        if (ok && exists(r->out)) {
            ENTITY::SET_ENTITY_VISIBLE(r->out, TRUE);  // the async create leaves it hidden
            g_leftovers.push_back(r->out);               // Clean Up Chaos takes it away
        } else {
            r->out = Entity{};
            r->why = "the game didn't make it";
        }
        vh::invoke<void>(kModelNoLongerNeeded, r->key);
    }
    if (!r->out.valid()) {
        char m[200];
        snprintf(m, sizeof m, "chaos: lua: spawning %s: %s", r->what.c_str(), r->why.c_str());
        logLine(m);
    }
    r->done = true;
}

// ---- coroutines ----
struct Co { int ref; lua_State* th; double at; SpawnReq* req; int fx; bool dead; };
std::vector<Co> g_cos;
std::vector<SpawnReq*> g_orphans;  // asked for by a coroutine that's gone: freed once made
void fault(int fx, const char* where, const char* msg);
void finish(Co& c) {
    luaL_unref(L, LUA_REGISTRYINDEX, c.ref);
    c.dead = true;
}
// Runs (or goes on running) a coroutine; returns false when it's over.
bool resume(Co& c, int nargs, const char* where) {
    int nres = 0;
    const int was = g_curFx;
    g_curFx = c.fx;
    g_callStart = GetTickCount64();
    const int st = lua_resume(c.th, L, nargs, &nres);
    g_callStart = 0;
    g_curFx = was;
    if (st == LUA_YIELD) {
        c.req = nullptr;
        c.at = g_now;
        if (nres >= 1 && lua_islightuserdata(c.th, -nres)) c.req = static_cast<SpawnReq*>(lua_touserdata(c.th, -nres));
        else if (nres >= 1) c.at = g_now + std::max(0.0, lua_tonumber(c.th, -nres)) / 1000.0;
        lua_pop(c.th, nres);
        return true;
    }
    if (st != LUA_OK) fault(c.fx, where, lua_tostring(c.th, -1));
    else lua_pop(c.th, nres);
    finish(c);
    return false;
}
void startCo(int funcRef, int fx, const char* where, int nargs = 0, double arg = 0) {
    lua_State* th = lua_newthread(L);
    const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    lua_rawgeti(th, LUA_REGISTRYINDEX, funcRef);
    if (nargs) lua_pushnumber(th, arg);
    Co c{ref, th, 0, nullptr, fx, false};
    if (resume(c, nargs, where)) g_cos.push_back(c);
}
void tick() {
    if (!L) return;
    const size_t n = g_cos.size();
    for (size_t k = 0; k < n; ++k) {
        Co c = g_cos[k];
        if (c.dead) continue;
        int nargs = 0;
        if (c.req) {
            if (!c.req->done && g_now - c.at < 60.0) continue;
            if (!c.req->done) {  // 60 s and the game never made it (other jobs, like the fursuit, go first): nil
                logLine(("chaos: lua: spawning " + c.req->what + ": still waiting after 60 s; going on without it").c_str());
                g_orphans.push_back(c.req);
                c.req = nullptr;
                lua_pushnil(c.th);
                resume(c, 1, "a spawn");
                g_cos[k] = c;
                continue;
            }
            if (c.req->kind >= 3) lua_pushboolean(c.th, c.req->out.valid());  // chaos.giveWeapon / chaos.dressDefault
            else if (c.req->out.valid()) pushEntity(c.th, c.req->out);
            else lua_pushnil(c.th);
            nargs = 1;
            delete c.req;
            c.req = nullptr;
        } else if (g_now < c.at) {
            continue;
        }
        resume(c, nargs, "a wait");
        g_cos[k] = c;
    }
    g_cos.erase(std::remove_if(g_cos.begin(), g_cos.end(), [](const Co& c) { return c.dead; }), g_cos.end());
    for (size_t k = 0; k < g_orphans.size();)
        if (g_orphans[k]->done) {
            delete g_orphans[k];
            g_orphans.erase(g_orphans.begin() + long(k));
        } else {
            ++k;
        }
}
void stopCosForFx(int fx) {
    if (fx < 0) return;
    for (Co& c : g_cos) {
        if (c.fx != fx || c.dead) continue;
        if (c.req) g_orphans.push_back(c.req);
        if (L && c.th) {
            const int was = g_curFx;
            g_curFx = c.fx;
            (void)lua_closethread(c.th, L);
            g_curFx = was;
        }
        finish(c);
    }
    g_cos.erase(std::remove_if(g_cos.begin(), g_cos.end(), [](const Co& c) { return c.dead; }), g_cos.end());
}
void holdCos(double dt) {
    for (Co& c : g_cos) {
        if (!c.dead) c.at += dt;
    }
}
void stopAllCos() {  // Clean Up Chaos
    for (Co& c : g_cos) {
        if (c.req) g_orphans.push_back(c.req);
        if (!c.dead) {
            if (L && c.th) {
                const int was = g_curFx;
                g_curFx = c.fx;
                (void)lua_closethread(c.th, L);
                g_curFx = was;
            }
            finish(c);
        }
    }
    g_cos.clear();
}

// ---- the chaos table ----
int cWait(lua_State* s) {
    if (!lua_isyieldable(s)) return luaL_error(s, "chaos.wait only works in start, stop or chaos.run (not tick or usable)");
    lua_pushnumber(s, luaL_optnumber(s, 1, 0));
    return lua_yield(s, 1);
}
int cRun(lua_State* s) {
    luaL_checktype(s, 1, LUA_TFUNCTION);
    lua_pushvalue(s, 1);
    const int ref = luaL_ref(s, LUA_REGISTRYINDEX);
    startCo(ref, g_curFx, "chaos.run");  // v0.14.0: the effect that started it (was -1)
    luaL_unref(s, LUA_REGISTRYINDEX, ref);
    return 0;
}
int spawnKind(lua_State* s, int kind) {
    if (!lua_isyieldable(s)) return luaL_error(s, "spawning only works in start, stop or chaos.run (it waits for the game)");
    auto* r = new SpawnReq;
    r->kind = kind;
    if (lua_type(s, 1) == LUA_TSTRING) {  // v0.12.1: a vehicle by its name or title in Kerosene's list first ("bmx", "BMX")
        const char* name = lua_tostring(s, 1);
        r->what = name;
        r->key = 0;
        if (kind == 0)
            for (const CarModel& c : kCars)
                if (_stricmp(c.name, name) == 0 || _stricmp(c.title, name) == 0) { r->key = c.key; break; }
        if (!r->key) r->key = modelKey(name);
    } else {
        r->key = uint64_t(luaL_checkinteger(s, 1));
        char k[24];
        snprintf(k, sizeof k, "%016llX", (unsigned long long)r->key);
        r->what = k;
    }
    r->pos = lua_isnoneornil(s, 2) ? ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(self(), vec(0.f, 5.f, 0.f)) : toVec(s, 2);
    r->heading = float(luaL_optnumber(s, 3, ENTITY::GET_ENTITY_HEADING(self())));
    if (kind == 0 && !lua_isnoneornil(s, 4)) r->preset = uint32_t(luaL_checkinteger(s, 4));
    if (!postJob(spawnJob, r)) {
        delete r;
        lua_pushnil(s);
        return 1;
    }
    lua_pushlightuserdata(s, r);
    return lua_yield(s, 1);
}
// v0.14.4: chaos.giveWeapon(ped, weapon) -> true or false: a weapon (hash or name) given as the game gives one (an
// inventory item, as your own are), in their hands with full ammo. Waits for the game, like a spawn.
int cGiveWeapon(lua_State* s) {
    if (!lua_isyieldable(s)) return luaL_error(s, "giveWeapon only works in start, stop or chaos.run (it waits for the game)");
    auto* r = new SpawnReq;
    r->kind = 3;
    r->target = toEntity(s, 1);
    r->weapon = lua_type(s, 2) == LUA_TSTRING ? joaat(lua_tostring(s, 2)) : uint32_t(luaL_checkinteger(s, 2));
    r->what = "a weapon";
    if (!r->target.valid() || !r->weapon || !postJob(spawnJob, r)) {
        delete r;
        lua_pushboolean(s, 0);
        return 1;
    }
    lua_pushlightuserdata(s, r);
    return lua_yield(s, 1);
}
int cDressDefault(lua_State* s) {
    if (!lua_isyieldable(s)) return luaL_error(s, "dressDefault only works in start, stop or chaos.run (it waits for the game)");
    auto* r = new SpawnReq;
    r->kind = 4;
    r->target = toEntity(s, 1);
    r->what = "a look";
    if (!r->target.valid() || !postJob(spawnJob, r)) {
        delete r;
        lua_pushboolean(s, 0);
        return 1;
    }
    lua_pushlightuserdata(s, r);
    return lua_yield(s, 1);
}
// chaos.weapons() -> {{hash=, name=}, ...}: Kerosene's weapon list (the game's names). Ammo and other items are in it
// too: WEAPON.IS_WEAPON_VALID(hash) sorts them out.
int cWeapons(lua_State* s) {
    lua_createtable(s, int(sizeof kWeaponRows / sizeof *kWeaponRows), 0);
    int k = 0;
    for (const WeaponRow& w : kWeaponRows) {
        lua_createtable(s, 0, 2);
        lua_pushinteger(s, w.hash);
        lua_setfield(s, -2, "hash");
        lua_pushstring(s, w.name);
        lua_setfield(s, -2, "name");
        lua_rawseti(s, -2, ++k);
    }
    return 1;
}
// ---- v0.14.5: the helpers for the rest of Chaos VI's own effects (all moved to Lua). Each is a piece of machinery that
// needs game memory, Chaos VI's own state or a worker job, so it stays C++; the effects themselves are Lua files.
// Things that run every frame while they're on (a rain, a size, Locked In...) are kept in a small list and ticked here
// (runTicks, from onTick); Clean Up Chaos and Stop Chaos switch them all off (runStopAll).
struct Run { std::string key; void (*tick)(double); void (*stop)(); };
std::vector<Run> g_runs;
bool runOn(const char* key, void (*tick)(double), void (*stop)()) {
    for (const Run& r : g_runs)
        if (r.key == key) return false;
    g_runs.push_back({key, tick, stop});
    return true;
}
bool runOff(const char* key) {
    for (size_t i = 0; i < g_runs.size(); ++i)
        if (g_runs[i].key == key) {
            const Run r = g_runs[i];
            g_runs.erase(g_runs.begin() + long(i));
            if (r.stop) r.stop();
            return true;
        }
    return false;
}
void runTicks(double dt) {
    for (size_t i = 0; i < g_runs.size(); ++i)
        if (g_runs[i].tick) g_runs[i].tick(dt);
}
void runStopAll() {
    chaos_vk_clear_all_fx();
    g_noPause = false;
    while (!g_runs.empty()) {
        const Run r = g_runs.back();
        g_runs.pop_back();
        if (r.stop) r.stop();
    }
}
int pushBool(lua_State* s, bool b) { return lua_pushboolean(s, b ? 1 : 0), 1; }
bool on(lua_State* s, int i) { return lua_isnoneornil(s, i) ? true : lua_toboolean(s, i) != 0; }  // a missing "on" means on

// Rains: chaos.rain("vehicles" | "peds" | "animals") starts one, chaos.stopRain(kind) ends it.
Rain* rainOf(lua_State* s, int i) {
    const char* k = luaL_checkstring(s, i);
    if (_stricmp(k, "vehicles") == 0) return &g_carRain;
    if (_stricmp(k, "peds") == 0) return &g_pedRain;
    if (_stricmp(k, "animals") == 0) return &g_animalRain;
    luaL_error(s, "rain: \"vehicles\", \"peds\" or \"animals\"");
    return nullptr;
}
void rainCarTick(double) { rainTick(g_carRain); }
void rainPedTick(double) { rainTick(g_pedRain); }
void rainAnimalTick(double) { rainTick(g_animalRain); }
void rainCarStop() { rainStop(g_carRain); }
void rainPedStop() { rainStop(g_pedRain); }
void rainAnimalStop() { rainStop(g_animalRain); }
int cRain(lua_State* s) {
    Rain* r = rainOf(s, 1);
    const bool car = r == &g_carRain, ped = r == &g_pedRain;
    const char* key = car ? "rain vehicles" : ped ? "rain peds" : "rain animals";
    if (!runOn(key, car ? rainCarTick : ped ? rainPedTick : rainAnimalTick, car ? rainCarStop : ped ? rainPedStop : rainAnimalStop))
        return pushBool(s, false);
    rainStart(*r);
    return pushBool(s, true);
}
int cStopRain(lua_State* s) {
    Rain* r = rainOf(s, 1);
    return pushBool(s, runOff(r == &g_carRain ? "rain vehicles" : r == &g_pedRain ? "rain peds" : "rain animals"));
}

// Body changes: chaos.changeBody("animal" | "fursuit" | "stranger"), chaos.restoreBody(kind), chaos.canChangeBody(kind).
// An animal (Animal Planet) and the fursuit swap your body; a stranger (Who Am I?) is a look on Jason or Lucia.
int bodyKind(lua_State* s, int i) {
    const char* k = luaL_checkstring(s, i);
    if (_stricmp(k, "animal") == 0) return 0;
    if (_stricmp(k, "fursuit") == 0) return 1;
    if (_stricmp(k, "stranger") == 0) return 2;
    return luaL_error(s, "body: \"animal\", \"fursuit\" or \"stranger\"");
}
int cCanChangeBody(lua_State* s) {
    const int k = bodyKind(s, 1);
    return pushBool(s, k == 0 ? morphOk() : k == 1 ? furryOk() : whoOk());
}
int cChangeBody(lua_State* s) {
    const int k = bodyKind(s, 1);
    if (k == 0) morphStart(false);
    else if (k == 1) furryStart();
    else whoStart();
    return 0;
}
int cRestoreBody(lua_State* s) {
    const int k = bodyKind(s, 1);
    if (k == 0) morphStop();
    else if (k == 1) furryStop();
    else whoStop();
    return 0;
}

// Head size: chaos.setHead("big" | "small" [, allCreatures]), chaos.setHead(nil) puts it back; chaos.canSetHead().
int cCanSetHead(lua_State* s) { return pushBool(s, bigHeadOk()); }
int cSetHead(lua_State* s) {
    if (lua_isnoneornil(s, 1)) return pushBool(s, runOff("head"));
    const char* k = luaL_checkstring(s, 1);
    const bool tiny = _stricmp(k, "small") == 0;
    if (!tiny && _stricmp(k, "big") != 0) return luaL_error(s, "setHead: \"big\", \"small\" or nil");
    const bool all = lua_toboolean(s, 2) != 0;
    runOff("head");
    runOn("head", bigHeadTick, bigHeadStop);
    headStart(tiny ? HEAD_SMALL : HEAD_BIG, all);
    return pushBool(s, true);
}

// WaterMgr grid overrides (1.0.2.1):
// - chaos.fullWater(true/false) expands ocean quads & culling globally; returns (ok, baseZ).
// - chaos.noWater(true/false) clears WaterMgr spatial grid cells (ocean + lakes/ponds); returns (ok, baseZ).
int pushWaterMode(lua_State* s, int onMode) {
    float baseZ = 0.0f;
    const bool ok = chaos_water_mode(lua_toboolean(s, 1) != 0 ? onMode : 0, &baseZ);
    lua_pushboolean(s, ok ? 1 : 0);
    lua_pushnumber(s, lua_Number(baseZ));
    return 2;
}
int cFullWater(lua_State* s) { return pushWaterMode(s, 1); }
int cNoWater(lua_State* s) { return pushWaterMode(s, 2); }
int cCanTextureless(lua_State* s) { return pushBool(s, chaos_textureless_available()); }
int cTextureless(lua_State* s) { return pushBool(s, chaos_textureless_mode(lua_toboolean(s, 1) != 0)); }
int cFpsLimit(lua_State* s) {
    chaos_fps_limit(lua_isnoneornil(s, 1) ? 0 : int(luaL_checkinteger(s, 1)));
    return 0;
}

// Body size (Menyoo's way, as Huge Player): chaos.playerSize(k) for you, chaos.everyoneSize(k) for everyone around you
// and you; nil puts it back. chaos.canResize().
int cCanResize(lua_State* s) { return pushBool(s, sizeOk()); }
int cPlayerSize(lua_State* s) {
    if (lua_isnoneornil(s, 1)) return pushBool(s, runOff("player size"));
    runOff("player size");
    runOn("player size", sizeTick, sizeStop);
    sizeStart(float(luaL_checknumber(s, 1)));
    return pushBool(s, true);
}
int cEveryoneSize(lua_State* s) {
    if (lua_isnoneornil(s, 1)) return pushBool(s, runOff("everyone size"));
    runOff("everyone size");
    runOn("everyone size", crowdTick, crowdStop);
    crowdStart(float(luaL_checknumber(s, 1)));
    return pushBool(s, true);
}

// Clothes: chaos.randomOutfit(), chaos.canRandomOutfit().
int cCanRandomOutfit(lua_State* s) { return pushBool(s, outfitOk()); }
int cRandomOutfit(lua_State*) { outfitStart(); return 0; }

// Take a Piss: chaos.takeAPiss() (you stop, out of a vehicle first, and go; a woman or an animal becomes a man for it),
// chaos.peeing().
int cPeeing(lua_State* s) { return pushBool(s, g_pee.on); }
int cTakeAPiss(lua_State* s) {
    if (g_pee.on || !exists(self()) || PED::IS_PED_DEAD_OR_DYING(self(), TRUE)) return pushBool(s, false);
    peeStart();
    return pushBool(s, true);
}

// Vehicles: chaos.swapVehicle() (a random one) or chaos.swapVehicle("boomazoom"), chaos.canSwapVehicle(kind);
// chaos.removeVehicle(), chaos.canRemoveVehicle(); chaos.eject(); chaos.lockIn(on); chaos.detonate(), chaos.detonating().
bool boomKind(lua_State* s, int i) {
    if (lua_isnoneornil(s, i)) return false;
    if (_stricmp(luaL_checkstring(s, i), "boomazoom") == 0) return true;
    return luaL_error(s, "swapVehicle: nil (random) or \"boomazoom\"") != 0;
}
int cCanSwapVehicle(lua_State* s) {
    if (boomKind(s, 1)) return pushBool(s, boomOk());
    return pushBool(s, !g_swapBusy && !g_removeBusy && (inVehicle() || onFootSwapOk()));
}
int cSwapVehicle(lua_State* s) {
    if (boomKind(s, 1)) boomStart();
    else swapStart();
    return 0;
}
int cCanRemoveVehicle(lua_State* s) { return pushBool(s, removeOk()); }
int cRemoveVehicle(lua_State*) { removeStart(); return 0; }
int cEject(lua_State* s) {
    if (!inVehicle()) return pushBool(s, false);
    ejectStart();
    return pushBool(s, true);
}
int cLockIn(lua_State* s) {
    if (!on(s, 1)) return pushBool(s, runOff("lock in"));
    if (!inVehicle()) return pushBool(s, false);
    runOff("lock in");
    runOn("lock in", lockTick, lockStop);
    lockStart();
    return pushBool(s, true);
}
int cDetonating(lua_State* s) { return pushBool(s, g_bomb.on); }
int cDetonate(lua_State* s) {
    if (!inVehicle() || g_bomb.on) return pushBool(s, false);
    bombStart();
    return pushBool(s, true);
}

// Parts: chaos.liftTraffic(on), chaos.canLiftTraffic(); chaos.upgradeVehicle(), chaos.upgradeTraffic(on),
// chaos.canUpgrade().
int cCanLiftTraffic(lua_State* s) { return pushBool(s, liftOk()); }
int cLiftTraffic(lua_State* s) {
    if (!on(s, 1)) return pushBool(s, runOff("lift traffic"));
    runOff("lift traffic");
    runOn("lift traffic", liftTick, liftStop);
    liftStart();
    return pushBool(s, true);
}
int cCanUpgrade(lua_State* s) { return pushBool(s, upgradeOk()); }
int cUpgradeVehicle(lua_State* s) {
    if (!inVehicle()) return pushBool(s, false);
    upgradeMine();
    return pushBool(s, true);
}
int cUpgradeTraffic(lua_State* s) {
    if (!on(s, 1)) return pushBool(s, runOff("upgrade traffic"));
    runOff("upgrade traffic");
    runOn("upgrade traffic", upgradeTrafficTick, upgradeTrafficStop);
    upgradeTrafficStart();
    return pushBool(s, true);
}

// The rest: chaos.invisibleWall(), chaos.canInvisibleWall(); chaos.fakeCrash(), chaos.canFakeCrash();
// chaos.spawnHostiles("police" | "tanks"), chaos.canSpawnHostiles(); chaos.randomLoadout(), chaos.canRandomLoadout();
// chaos.launchersForEveryone(), chaos.canGiveLaunchers(); chaos.firstPerson(on), chaos.canFirstPerson();
// chaos.kickflip(), chaos.canKickflip().
int cCanInvisibleWall(lua_State* s) { return pushBool(s, !g_wall.busy); }
int cInvisibleWall(lua_State*) { wallStart(); return 0; }
int cCanFakeCrash(lua_State* s) { return pushBool(s, !g_crashBusy); }
int cFakeCrash(lua_State*) { fakeCrash(); return 0; }
int cCanSpawnHostiles(lua_State* s) { return pushBool(s, hostileOk()); }
int cSpawnHostiles(lua_State* s) {
    const char* k = luaL_checkstring(s, 1);
    const bool tanks = _stricmp(k, "tanks") == 0;
    if (!tanks && _stricmp(k, "police") != 0) return luaL_error(s, "spawnHostiles: \"police\" or \"tanks\"");
    hostileStart(tanks);
    return 0;
}
int cCanRandomLoadout(lua_State* s) { return pushBool(s, loadoutOk()); }
int cRandomLoadout(lua_State*) { loadoutStart(); return 0; }
int cCanGiveLaunchers(lua_State* s) { return pushBool(s, launchersOk()); }
int cLaunchersForEveryone(lua_State*) { launchersStart(); return 0; }
int cCanFirstPerson(lua_State* s) { return pushBool(s, fp::ok()); }
int cFirstPerson(lua_State* s) {
    if (!on(s, 1)) return pushBool(s, runOff("first person"));
    return pushBool(s, runOn("first person", fp::tick, fp::stop));
}
int cCanKickflip(lua_State* s) { return pushBool(s, kickOk()); }
int cKickflip(lua_State*) { kickStart(); return 0; }
int cDeepFry(lua_State* s) {
    const bool en = on(s, 1);
    const float intensity = float(luaL_optnumber(s, 2, 1.0));
    chaos_vk_set_deep_fry(en, intensity);
    static bool s_warnedNoPreUpscale = false;
    if (en && !chaos_vk_pre_upscale_seen() && !s_warnedNoPreUpscale) {
        s_warnedNoPreUpscale = true;
        logLine("chaos: Deep Fried: no pre-upscale frame seen yet (upscaler pass may need to be enabled)");
    }
    return 0;
}
int cScreenFx(lua_State* s) {
    const char* name = luaL_checkstring(s, 1);
    const bool en = on(s, 2);
    const float intensity = float(luaL_optnumber(s, 3, 1.0));
    chaos_vk_set_screen_fx(name, en, intensity);
    static bool s_warnedNoPreUpscale = false;
    if (en && !chaos_vk_pre_upscale_seen() && !s_warnedNoPreUpscale) {
        s_warnedNoPreUpscale = true;
        logLine("chaos: Screen Shader: no pre-upscale frame seen yet (upscaler pass may need to be enabled)");
    }
    return 0;
}

// You and people: chaos.throw(entity, velocity) knocks a person (or you) down and throws them, you landing safely;
// chaos.knockOut() makes you fall over, chaos.knockedOut(); chaos.godMode(on) (no argument: is it on).
int cThrow(lua_State* s) {
    const Entity e = toEntity(s, 1);
    const Vector3 v = toVec(s, 2);
    if (!exists(e) || !ENTITY::IS_ENTITY_A_PED(e)) return pushBool(s, false);
    if (e == Entity(self())) throwMe(v);
    else throwPed(e, v);
    return pushBool(s, true);
}
int cKnockedOut(lua_State* s) { return pushBool(s, g_ko.on); }
int cKnockOut(lua_State* s) {
    if (inVehicle() || g_ko.on || !exists(self())) return pushBool(s, false);
    const double minSecs = luaL_optnumber(s, 1, 0.0);
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(self(), FALSE, FALSE);
    knockOut(minSecs);
    return pushBool(s, true);
}
int cGodMode(lua_State* s) {
    if (lua_isnone(s, 1)) return pushBool(s, g_godOn || g_cutsceneGod);
    if (lua_toboolean(s, 1)) {
        g_godOn = true;
        ENTITY::SET_ENTITY_INVINCIBLE(self(), TRUE);
    } else {
        g_godOn = false;
        if (g_safeFrom < 0 && !g_cutsceneGod) ENTITY::SET_ENTITY_INVINCIBLE(self(), FALSE);  // mid-air or cutscene keeps protection
    }
    return 0;
}
int cInCutscene(lua_State* s) { return pushBool(s, inCutscene()); }
int cScriptCam(lua_State* s) {
    g_luaScriptCam = int(luaL_optinteger(s, 1, 0));
    return 0;
}
int cZootopia(lua_State* s) {
    if (lua_isboolean(s, 1)) {
        if (lua_toboolean(s, 1)) zooStart();
        else zooStop();
        return pushBool(s, true);
    }
    return pushBool(s, zooBusy());
}

// Chaos VI's own timer (the Meta effects): chaos.setChaosSpeed(x), chaos.setEffectLength(x), chaos.setComboEffects(n)
// (n more effects each time), chaos.noChaos(on), chaos.hideUi(on), chaos.reinvoke() (the last three again),
// chaos.hasHistory(). No Chaos and Re-Invoke start and stop other effects, so they happen on the next frame.
bool g_noChaosWanted = false, g_reinvokeWanted = false;
int cSetChaosSpeed(lua_State* s) { g_chaosSpeed = float(luaL_optnumber(s, 1, 1)); return 0; }
int cSetEffectLength(lua_State* s) { g_lenMul = float(luaL_optnumber(s, 1, 1)); return 0; }
int cSetComboEffects(lua_State* s) { g_multi = 1 + int(std::max<lua_Integer>(0, luaL_optinteger(s, 1, 0))); return 0; }
int cNoChaos(lua_State* s) {
    if (on(s, 1)) g_noChaosWanted = true;
    else { g_noChaosWanted = false; g_noChaos = false; }
    return 0;
}
int cHideUi(lua_State* s) { g_hideUi = on(s, 1); return 0; }
int cNoPausing(lua_State* s) { g_noPause = on(s, 1); return 0; }
int cCycleCamera(lua_State* s) {
    if (inCutscene()) return pushBool(s, false);
    uint32_t* m = fp::mode();
    if (!m) return pushBool(s, false);
    *m = (*m == fp::kFirstPerson) ? 0u : fp::kFirstPerson;
    return pushBool(s, true);
}
int cHasHistory(lua_State* s) { return pushBool(s, !g_history.empty()); }
int cReinvoke(lua_State*) { g_reinvokeWanted = true; return 0; }
void metaTick() {  // from onTick, outside any Lua call
    if (g_noChaosWanted) { g_noChaosWanted = false; noChaosStart(); }
    if (g_reinvokeWanted) { g_reinvokeWanted = false; reinvokeStart(); }
}
int cSpawnVehicle(lua_State* s) { return spawnKind(s, 0); }
int cSpawnPed(lua_State* s) { return spawnKind(s, 1); }
int cSpawnObject(lua_State* s) { return spawnKind(s, 2); }
int cPlayer(lua_State* s) { return pushEntity(s, self()), 1; }
int cVehicle(lua_State* s) {
    if (inVehicle()) pushEntity(s, myVehicle());
    else lua_pushnil(s);
    return 1;
}
int cCoords(lua_State* s) { return pushVec(s, coords(lua_isnoneornil(s, 1) ? Entity(self()) : toEntity(s, 1))), 1; }
int cVec(lua_State* s) {
    return pushVec(s, vec(float(luaL_optnumber(s, 1, 0)), float(luaL_optnumber(s, 2, 0)), float(luaL_optnumber(s, 3, 0)))), 1;
}
int pushList(lua_State* s, const std::vector<Entity>& v) {
    lua_createtable(s, int(v.size()), 0);
    for (size_t k = 0; k < v.size(); ++k) {
        pushEntity(s, v[k]);
        lua_rawseti(s, -2, lua_Integer(k + 1));
    }
    return 1;
}
int cNearbyPeds(lua_State* s) {
    const std::vector<Ped> v = nearbyPeds(float(luaL_optnumber(s, 1, 50)), int(luaL_optinteger(s, 2, 30)));
    return pushList(s, std::vector<Entity>(v.begin(), v.end()));
}
int cNearbyVehicles(lua_State* s) {
    const std::vector<Vehicle> v = nearbyVehicles(float(luaL_optnumber(s, 1, 50)), int(luaL_optinteger(s, 2, 30)));
    return pushList(s, std::vector<Entity>(v.begin(), v.end()));
}
int cNotify(lua_State* s) { return notify(luaL_tolstring(s, 1, nullptr)), 0; }
int cLog(lua_State* s) {
    const std::string line = "lua " + g_file + ": " + luaL_tolstring(s, 1, nullptr);
    logLine(line.c_str());
    return 0;
}
int cJoaat(lua_State* s) { return lua_pushinteger(s, joaat(luaL_checkstring(s, 1))), 1; }
int cModelKey(lua_State* s) { return lua_pushinteger(s, lua_Integer(modelKey(luaL_checkstring(s, 1)))), 1; }
int cNow(lua_State* s) { return lua_pushnumber(s, g_now), 1; }
int cPush(lua_State* s) {
    push(toEntity(s, 1), float(luaL_optnumber(s, 2, 0)), float(luaL_optnumber(s, 3, 0)), float(luaL_optnumber(s, 4, 0)));
    return 0;
}
// v0.14.9: chaos.remove(e): deletes a ped, vehicle or object (one a pack spawned, say) at once, as Clean Up Chaos does;
// never you or the vehicle you're in. For an effect that takes away what it made when it ends.
int cRemove(lua_State* s) {
    dropEntity(toEntity(s, 1), true);
    return 0;
}
int cRelease(lua_State* s) {
    dropEntity(toEntity(s, 1), false);
    return 0;
}
int cDrawRect(lua_State* s) {
    drawRect(float(luaL_checknumber(s, 1)), float(luaL_checknumber(s, 2)),
             float(luaL_checknumber(s, 3)), float(luaL_checknumber(s, 4)),
             uint32_t(luaL_checkinteger(s, 5)));
    return 0;
}
int cDrawText(lua_State* s) {
    drawText(luaL_checkstring(s, 1), float(luaL_checknumber(s, 2)), float(luaL_checknumber(s, 3)),
             float(luaL_optnumber(s, 4, 0.025)), uint32_t(luaL_optinteger(s, 5, 0xFFFFFFFFu)),
             int(luaL_optinteger(s, 6, 1)));
    return 0;
}
// ---- v0.14.0: helpers for the built-in effects (and any pack) ----
// ---- v0.14.2: teleports, the ground, and the effect list ----
// chaos.teleport(pos, {heading=, name=, mode=}) -> started: you (and the vehicle you're in) to pos, landed safely on
// the ground there by Chaos VI's landing job (it takes a second or more; chaos.teleporting() is true until it's done).
// mode "ground" (default): the ground at pos.x, pos.y is found; a pos.z over 1 is where you stood there, tried first and
// used when the ground found is more than 3 m off it. "hint": pos.z only tried first. "exact": put exactly at pos.
int cTeleport(lua_State* s) {
    TpTarget t;
    const Vector3 at = toVec(s, 1);
    t.x = at.x; t.y = at.y; t.z = at.z;
    if (lua_istable(s, 2)) {
        lua_getfield(s, 2, "heading");
        if (lua_isnumber(s, -1)) t.heading = float(lua_tonumber(s, -1));
        lua_pop(s, 1);
        lua_getfield(s, 2, "name");
        if (lua_isstring(s, -1)) t.name = lua_tostring(s, -1);
        lua_pop(s, 1);
        lua_getfield(s, 2, "mode");
        const char* mode = lua_isstring(s, -1) ? lua_tostring(s, -1) : "ground";
        t.mode = _stricmp(mode, "exact") == 0 ? TP_EXACT : _stricmp(mode, "hint") == 0 ? TP_HINT : TP_GROUND;
        lua_pop(s, 1);
    }
    if (!std::isfinite(t.x) || !std::isfinite(t.y) || !std::isfinite(t.z)) return lua_pushboolean(s, 0), 1;
    return lua_pushboolean(s, tpBegin(t)), 1;
}
int cTeleporting(lua_State* s) { return lua_pushboolean(s, g_tpBusy), 1; }
int cCanTeleport(lua_State* s) { return lua_pushboolean(s, tpOk()), 1; }
int cGroundZ(lua_State* s) {  // the game's ground height under pos (asked from pos's height), or nil
    float z = 0.f;
    if (groundBelow(toVec(s, 1), &z)) lua_pushnumber(s, z);
    else lua_pushnil(s);
    return 1;
}
int cGroundOffset(lua_State* s) { return lua_pushnumber(s, groundLift(toEntity(s, 1))), 1; }  // origin height over the ground
// chaos.showAs(name), in start before any wait: the effect list shows that effect's name instead (a fake).
// chaos.reveal(name): the line this effect shows in the list now shows that effect's name instead.
int cShowAs(lua_State* s) {
    const int i = effectIndex(luaL_checkstring(s, 1));
    if (i >= 0) g_shownAs = i;
    return lua_pushboolean(s, i >= 0), 1;
}
int cReveal(lua_State* s) {
    const int i = effectIndex(luaL_checkstring(s, 1));
    int owner = -1;  // the effect calling: its line in the list is the one replaced
    if (g_curFx >= 0 && g_curFx < int(g_fx.size())) {
        const int pn = g_fx[size_t(g_curFx)].packN;
        if (pn >= 0 && pn < int(g_packFx.size())) owner = g_packFx[size_t(pn)].idx;
    }
    if (i >= 0) g_reveal.push_back({i, owner});
    return lua_pushboolean(s, i >= 0), 1;
}
// v0.14.1: chaos.probe(from, to, ignore) -> hit, where: a line test against the world (not ignore).
int cProbe(lua_State* s) {
    Vector3 at{};
    const bool hit = probe(toVec(s, 1), toVec(s, 2), toEntity(s, 3), &at);
    lua_pushboolean(s, hit);
    if (hit) pushVec(s, at); else lua_pushnil(s);
    return 2;
}
int cMover(lua_State* s) { return pushEntity(s, mover()), 1; }  // your vehicle if you're in one, else you
int cPedsWide(lua_State* s) {  // further than nearbyPeds: yours, plus the people those around you know of
    const std::vector<Ped> v = pedsWide(float(luaL_optnumber(s, 1, 100)), size_t(std::max<lua_Integer>(1, luaL_optinteger(s, 2, 60))));
    return pushList(s, std::vector<Entity>(v.begin(), v.end()));
}
struct VehSeen { Vehicle v; double at; };
std::vector<VehSeen> g_vehSeen;
int cVehiclesWide(lua_State* s) {
    const float radius = float(luaL_optnumber(s, 1, 100));
    const size_t cap = size_t(std::max<lua_Integer>(1, luaL_optinteger(s, 2, 60)));
    std::vector<Vehicle> v = vehiclesWide(radius, cap);
    const Vehicle mine = myVehicle();
    const Vector3 me = coords(mover());
    for (const VehSeen& vs : g_vehSeen) {
        if (!exists(vs.v) || vs.v == mine || !ENTITY::IS_ENTITY_A_VEHICLE(vs.v)) continue;
        if (dist(coords(vs.v), me) > radius) continue;
        if (std::find(v.begin(), v.end(), vs.v) == v.end()) v.push_back(vs.v);
    }
    sortByDistance(v, me);
    if (v.size() > cap) v.resize(cap);
    return pushList(s, std::vector<Entity>(v.begin(), v.end()));
}
struct PropSeen { Entity e; double at; };
std::vector<PropSeen> g_propSeen;
double g_propWanted = -100;
float g_propRadius = 60.f;
int g_propStep = 0, g_propRays = 0, g_propHits = 0;
constexpr int kPropRaysPerFrame = 24, kPropFan = 72, kPropFwd = 32, kPropGrid = 256;
void propTick() {
    if (g_now - g_propWanted > 2.0) {
        if (!g_propSeen.empty()) g_propSeen.clear();
        if (!g_vehSeen.empty()) g_vehSeen.clear();
        return;
    }
    const Entity me = mover();
    if (!exists(me)) return;
    const Vehicle mine = myVehicle();
    const Vector3 c = coords(me);
    const Vector3 fw = ENTITY::GET_ENTITY_FORWARD_VECTOR(me);
    const float baseYaw = std::atan2(fw.y, fw.x);
    const float r = g_propRadius;
    for (int k = 0; k < kPropRaysPerFrame; ++k) {
        const int i = g_propStep++ % (2 * kPropFan + kPropFwd + kPropGrid);
        Vector3 from, to;
        if (i < 2 * kPropFan) {  // a flat fan at bumper/knee and chest height
            const float ang = float(i % kPropFan) * (6.2831853f / kPropFan);
            const float z = c.z + (i < kPropFan ? -0.6f : 0.35f);
            from = vec(c.x, c.y, z);
            to = vec(c.x + std::cos(ang) * r, c.y + std::sin(ang) * r, z);
        } else if (i < 2 * kPropFan + kPropFwd) {  // forward cone at bumper/hood heights
            const int f = i - 2 * kPropFan;
            const float frac = (float(f % 16) / 15.f) - 0.5f;
            const float ang = baseYaw + frac * 1.4f;
            const float z = c.z + (f < 16 ? -0.6f : 0.2f);
            const float fr = std::min(r, 26.f);
            from = vec(c.x, c.y, z);
            to = vec(c.x + std::cos(ang) * fr, c.y + std::sin(ang) * fr, z);
        } else {  // straight down on a spiral of points out to the radius
            const int j = i - 2 * kPropFan - kPropFwd;
            const float d = r * std::sqrt((float(j) + 0.5f) / kPropGrid), ang = float(j) * 2.3999632f;
            const float x = c.x + std::cos(ang) * d, y = c.y + std::sin(ang) * d;
            from = vec(x, y, c.z + 15.f);
            to = vec(x, y, c.z - 10.f);
        }
        const int h = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(from, to, 2 | 16, me, 7);
        alignas(16) uint64_t hit[2] = {}, end[2] = {}, normal[2] = {}, ent[2] = {};
        const uint32_t st = vh::invoke<uint32_t>(0xAEF704E212175383ull, h, hit, end, normal, ent, FALSE);
        ++g_propRays;
        if (st != 2 || !(hit[0] & 0xFF)) continue;
        Entity e{};
        memcpy(&e, ent, sizeof e);
        if (!exists(e)) continue;
        if (ENTITY::IS_ENTITY_AN_OBJECT(e)) {
            ++g_propHits;
            bool known = false;
            for (PropSeen& s : g_propSeen)
                if (s.e == e) { s.at = g_now; known = true; break; }
            if (!known) g_propSeen.push_back({e, g_now});
        } else if (e != mine && ENTITY::IS_ENTITY_A_VEHICLE(e)) {
            bool known = false;
            for (VehSeen& s : g_vehSeen)
                if (s.v == e) { s.at = g_now; known = true; break; }
            if (!known) g_vehSeen.push_back({Vehicle(e), g_now});
        }
    }
    for (size_t k = 0; k < g_propSeen.size();) {
        if (g_now - g_propSeen[k].at > 6.0 || !exists(g_propSeen[k].e)) {
            g_propSeen[k] = g_propSeen.back();
            g_propSeen.pop_back();
        } else ++k;
    }
    for (size_t k = 0; k < g_vehSeen.size();) {
        if (g_now - g_vehSeen[k].at > 6.0 || !exists(g_vehSeen[k].v)) {
            g_vehSeen[k] = g_vehSeen.back();
            g_vehSeen.pop_back();
        } else ++k;
    }
}
int cObjects(lua_State* s) {
    auto worldAll = &::worldGetAll;
    const float radius = float(luaL_optnumber(s, 1, 60));
    const size_t cap = size_t(std::max<lua_Integer>(1, luaL_optinteger(s, 2, 60)));
    if (g_now - g_propWanted > 2.0) g_propRadius = radius;
    else g_propRadius = std::max(g_propRadius, radius);
    g_propWanted = g_now;
    std::vector<Entity> pool;
    int handled = 0;
    if (worldAll) {
        static std::vector<Entity> all(4096);
        int n = worldAll(VH_WORLD_OBJECTS, all.data(), int(all.size()));
        if (n > int(all.size())) {
            all.resize(size_t(n) + 512);
            n = worldAll(VH_WORLD_OBJECTS, all.data(), int(all.size()));
        }
        for (int k = 0; k < std::min(n, int(all.size())); ++k) pool.push_back(all[size_t(k)]);
        handled = int(pool.size());
    }
    for (const PropSeen& ps : g_propSeen)
        if (std::find(pool.begin(), pool.end(), ps.e) == pool.end()) pool.push_back(ps.e);
    const Vector3 me = coords(mover());
    std::vector<std::pair<float, Entity>> found;
    for (const Entity& e : pool) {
        if (!exists(e)) continue;
        const float d = dist(coords(e), me);
        if (d <= radius) found.emplace_back(d, e);
    }
    std::sort(found.begin(), found.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    if (found.size() > cap) found.resize(cap);
    static bool loggedObjects = false;
    if (!loggedObjects) {
        loggedObjects = true;
        char m[200];
        snprintf(m, sizeof m, "chaos: objects: %zu within %.0f m (%d in pool, %zu from rays; %d rays, %d hit)",
                 found.size(), radius, handled, g_propSeen.size(), g_propRays, g_propHits);
        logLine(m);
    }
    std::vector<Entity> out;
    out.reserve(found.size());
    for (const auto& pe : found) out.push_back(pe.second);
    return pushList(s, out);
}
int cCanScan(lua_State* s) { return lua_pushboolean(s, g_nearbyOk), 1; }  // the nearby lists work in this game build
int cSetWeather(lua_State* s) { return weatherSet(luaL_checkstring(s, 1)), 0; }  // e.g. "am_thunder_storm", now and kept
int cClearWeather(lua_State*) { return weatherRelease(), 0; }                   // back to the game's own
int cGravity(lua_State* s) { return gravHelper(float(luaL_checknumber(s, 1))), 0; }  // 0-1 a share of normal; 1 normal again
bool scaleReady() { return looks::check() && !looks::g_faulted && pscale::ok(); }
int cCanScale(lua_State* s) { return lua_pushboolean(s, scaleReady()), 1; }
int cSetScale(lua_State* s) {  // the game's own ped scale (as Huge Player), this frame; false if it can't
    const Entity e = toEntity(s, 1);
    const float k = float(luaL_checknumber(s, 2));
    const uint64_t ped = scaleReady() && exists(e) ? looks::guardedResolve(e.a, e.b) : 0;
    return lua_pushboolean(s, ped && pscale::set(ped, std::max(0.05f, std::min(10.f, k)))), 1;
}
int cClearScale(lua_State* s) {
    const Entity e = toEntity(s, 1);
    const uint64_t ped = scaleReady() && exists(e) ? looks::guardedResolve(e.a, e.b) : 0;
    return lua_pushboolean(s, ped && pscale::clear(ped)), 1;
}
// chaos.save(key, value) / chaos.load(key): a few values a pack keeps between sessions, in
// mods\ChaosVI\packdata\<pack>.txt (one key=value a line). Keys: letters, digits, space, _ . -, up to 40; values
// up to 1000 characters, 200 keys a pack. Saving nil removes the key. Not in a file the pack can name.
std::map<std::string, std::map<std::string, std::string>> g_store;
std::string curPack() {
    if (!g_loadingPack.empty()) return g_loadingPack;
    if (g_curFx >= 0 && g_curFx < int(g_fx.size())) {
        const int pn = g_fx[size_t(g_curFx)].packN;
        if (pn >= 0 && pn < int(g_packFx.size())) return g_packFx[size_t(pn)].pack;
    }
    return "";
}
std::wstring storeFile(const std::string& pack) {
    std::string safe;
    for (char c : pack) safe += strchr("\\/:*?\"<>|", c) || uint8_t(c) < 0x20 ? '_' : c;
    return menu::dataDir() + L"ChaosVI/packdata/" + utf8ToWide(safe) + L".txt";
}
std::map<std::string, std::string>& storeOf(const std::string& pack) {
    auto it = g_store.find(pack);
    if (it != g_store.end()) return it->second;
    auto& m = g_store[pack];
    std::wstring path = storeFile(pack);
    if (!pathExistsW(path)) {
        std::string safe;
        for (char c : pack) safe += strchr("\\/:*?\"<>|", c) || uint8_t(c) < 0x20 ? '_' : c;
        const std::wstring legacy = menu::pluginDir() + L"ChaosVI/packdata/" + utf8ToWide(safe) + L".txt";
        if (pathExistsW(legacy)) path = legacy;
    }
    if (FILE* fp = _wfopen(path.c_str(), L"rb")) {
        char line[1100];
        while (fgets(line, sizeof line, fp) && m.size() < 200) {
            std::string l = line;
            while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
            const size_t eq = l.find('=');
            if (eq != std::string::npos && eq > 0) m[l.substr(0, eq)] = l.substr(eq + 1);
        }
        fclose(fp);
    }
    return m;
}
std::string storeKey(lua_State* s) {
    const std::string k = luaL_checkstring(s, 1);
    bool ok = !k.empty() && k.size() <= 40;
    for (char c : k) ok = ok && (isalnum(uint8_t(c)) || c == ' ' || c == '_' || c == '.' || c == '-');
    if (!ok) luaL_error(s, "a saved value's key is 1-40 letters, digits, spaces, _ . or -");
    return k;
}
int cSave(lua_State* s) {
    const std::string pack = curPack();
    if (pack.empty()) return luaL_error(s, "chaos.save only works in an effect or while a pack loads");
    const std::string k = storeKey(s);
    auto& m = storeOf(pack);
    if (lua_isnoneornil(s, 2)) {
        m.erase(k);
    } else {
        std::string v = luaL_tolstring(s, 2, nullptr);
        lua_pop(s, 1);
        if (v.size() > 1000) v.resize(1000);
        for (char& c : v)
            if (c == '\n' || c == '\r') c = ' ';
        if (!m.count(k) && m.size() >= 200) return luaL_error(s, "a pack can keep 200 saved values at most");
        m[k] = v;
    }
    createDirW(menu::dataDir() + L"ChaosVI/packdata");
    FILE* fp = _wfopen(storeFile(pack).c_str(), L"wb");
    if (!fp) return lua_pushboolean(s, 0), 1;
    for (const auto& kv : m) fprintf(fp, "%s=%s\n", kv.first.c_str(), kv.second.c_str());
    fclose(fp);
    return lua_pushboolean(s, 1), 1;
}
int cLoad(lua_State* s) {
    const std::string pack = curPack();
    if (pack.empty()) return luaL_error(s, "chaos.load only works in an effect or while a pack loads");
    const std::string k = storeKey(s);
    const auto& m = storeOf(pack);
    const auto it = m.find(k);
    if (it == m.end()) lua_pushnil(s);
    else lua_pushlstring(s, it->second.data(), it->second.size());
    return 1;
}

int cEffect(lua_State* s);

// ---- loading ----
std::string g_pack;
std::wstring g_folder;  // v0.14.5: the folder of the pack being loaded (its effects' sounds are in it)
std::wstring g_stem;    // v0.14.6: the name of the .lua file being loaded, without .lua (its effects' sounds share it)
std::wstring lowerW(std::wstring s) {
    for (wchar_t& c : s) c = wchar_t(towlower(c));
    return s;
}
void matchSounds(const std::wstring& root, const std::vector<std::wstring>& folders) {
    static const wchar_t* const kExt[] = {L".mp3", L".ogg", L".wav", L".flac"};
    std::vector<std::pair<std::wstring, std::map<std::wstring, std::wstring>>> found;  // folder -> (name -> path)
    int files = 0;
    for (const std::wstring& name : folders) {
        const std::wstring folder = root + name + L"/";
        std::map<std::wstring, std::wstring> in;
        std::error_code ec;
        for (const auto& ent : std::filesystem::directory_iterator(normPathW(folder), ec)) {
            if (ent.is_directory(ec)) continue;
            const std::wstring fn = utf8ToWide(ent.path().filename().string());
            const std::wstring n = lowerW(fn);
            for (size_t e = 0; e < 4; ++e) {
                const size_t len = wcslen(kExt[e]);
                if (n.size() > len && n.compare(n.size() - len, len, kExt[e]) == 0) {
                    in.emplace(n.substr(0, n.size() - len), folder + fn);
                    ++files;
                    break;
                }
            }
        }
        found.emplace_back(lowerW(folder), std::move(in));
    }
    int own = 0, other = 0;
    for (PackFx& p : g_packFx) {
        p.sound.clear();
        if (p.lua < 0 || p.stem.empty()) continue;
        const std::wstring key = lowerW(p.stem), mine = lowerW(p.folder);
        for (const auto& fd : found)
            if (fd.first == mine)
                if (auto it = fd.second.find(key); it != fd.second.end()) { p.sound = it->second; ++own; }
        if (!p.sound.empty()) continue;
        for (const auto& fd : found)
            if (fd.first != mine)
                if (auto it = fd.second.find(key); it != fd.second.end()) { p.sound = it->second; ++other; break; }
    }
    if (files) {
        char m[160];
        snprintf(m, sizeof m, "chaos: sounds: %d sound file%s in the pack folders; effects with a sound from their own pack: %d, from another pack: %d",
                 files, files == 1 ? "" : "s", own, other);
        logLine(m);
    }
}
const char* optStr(lua_State* s, int t, const char* k, const char* dflt) {
    lua_getfield(s, t, k);
    const char* v = lua_isstring(s, -1) ? lua_tostring(s, -1) : dflt;
    const std::string copy = v ? v : "";
    lua_pop(s, 1);
    return v ? keep(copy) : nullptr;
}
int optRef(lua_State* s, int t, const char* k) {
    lua_getfield(s, t, k);
    if (lua_isnil(s, -1)) {
        lua_pop(s, 1);
        return LUA_NOREF;
    }
    luaL_checktype(s, -1, LUA_TFUNCTION);
    return luaL_ref(s, LUA_REGISTRYINDEX);
}
void dummyStart() {}
void dummyTick(double) {}
int cEffect(lua_State* s) {
    luaL_checktype(s, 1, LUA_TTABLE);
    ChaosEffect d{};
    d.name = optStr(s, 1, "name", nullptr);
    d.category = optStr(s, 1, "category", nullptr);
    d.desc = optStr(s, 1, "desc", nullptr);
    d.conflict = optStr(s, 1, "conflict", nullptr);
    d.metaCat = optStr(s, 1, "metaCategory", nullptr);
    if (!d.metaCat) d.metaCat = optStr(s, 1, "risk", nullptr);
    const char* type = optStr(s, 1, "type", "instant");
    const std::string t = type ? type : "";
    d.length = t == "instant" ? CHAOS_INSTANT : t == "short" ? CHAOS_SHORT : t == "long" ? CHAOS_LONG : t == "meta" ? CHAOS_META : -1;
    if (d.length < 0) return luaL_error(s, "effect %s: type must be \"instant\", \"short\", \"long\" or \"meta\"", d.name ? d.name : "?");
    lua_getfield(s, 1, "weight");
    d.weight = int(lua_tointeger(s, -1));
    lua_pop(s, 1);
    lua_getfield(s, 1, "startsOff");
    d.startsOff = lua_toboolean(s, -1);
    lua_pop(s, 1);
    lua_getfield(s, 1, "duration");
    d.duration = lua_isnumber(s, -1) ? std::max(0.f, float(lua_tonumber(s, -1))) : 0.f;
    lua_pop(s, 1);
    LuaFx fx;
    fx.start = optRef(s, 1, "start");
    fx.tick = optRef(s, 1, "tick");
    fx.stop = optRef(s, 1, "stop");
    fx.usable = optRef(s, 1, "usable");
    d.start = fx.start != LUA_NOREF ? dummyStart : nullptr;
    d.tick = fx.tick != LUA_NOREF ? dummyTick : nullptr;
    const int before = int(g_packFx.size());
    if (!packAdd(&d)) {  // refused: packAdd said why in the log
        for (int r : {fx.start, fx.tick, fx.stop, fx.usable}) luaL_unref(s, LUA_REGISTRYINDEX, r);
        lua_pushboolean(s, 0);
        return 1;
    }
    fx.packN = before;
    g_packFx[size_t(before)].lua = int(g_fx.size());
    g_packFx[size_t(before)].stem = g_stem;
    g_packFx[size_t(before)].folder = g_folder;
    g_fx.push_back(fx);
    lua_pushboolean(s, 1);
    return 1;
}
// v0.14.7: an error no longer switches the effect off until the game restarts. Effects just run (no "can it start
// now?" check, as in Chaos Mod V), so an error can just mean the moment was wrong (no vehicle to work on): that run does
// nothing more (an error in its tick stops its ticks until it next starts). The first 3 errors of each are logged.
void fault(int fx, const char* where, const char* msg) {
    if (fx < 0 || fx >= int(g_fx.size())) return;
    PackFx& p = g_packFx[size_t(g_fx[size_t(fx)].packN)];
    if (strcmp(where, "tick") == 0) p.tickOff = true;
    if (++p.errors > 3) return;
    char m[700];
    snprintf(m, sizeof m, "chaos: lua: %s (in its %s; %s)", msg ? msg : "(no message)", where,
             p.errors == 3 ? "further errors of this effect aren't logged" : "the effect still runs next time");
    logLine(m);
}
bool pcallRef(int ref, int fx, const char* where, int nargs, double arg, bool* result) {
    lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
    if (nargs) lua_pushnumber(L, arg);
    const int was = g_curFx;
    g_curFx = fx;
    g_callStart = GetTickCount64();
    const int st = lua_pcall(L, nargs, result ? 1 : 0, 0);
    g_callStart = 0;
    g_curFx = was;
    if (st != LUA_OK) {
        fault(fx, where, lua_tostring(L, -1));
        lua_pop(L, 1);
        return false;
    }
    if (result) {
        *result = lua_toboolean(L, -1) != 0;
        lua_pop(L, 1);
    }
    return true;
}

void open() {
    L = lua_newstate(alloc, nullptr);
    if (!L) return;
    static const luaL_Reg libs[] = {{LUA_GNAME, luaopen_base}, {LUA_TABLIBNAME, luaopen_table}, {LUA_STRLIBNAME, luaopen_string},
                                    {LUA_MATHLIBNAME, luaopen_math}, {LUA_UTF8LIBNAME, luaopen_utf8}, {LUA_COLIBNAME, luaopen_coroutine}};
    for (const luaL_Reg& l : libs) {
        luaL_requiref(L, l.name, l.func, 1);
        lua_pop(L, 1);
    }
    for (const char* gone : {"dofile", "loadfile", "load", "collectgarbage"}) {  // no files or dynamic/bytecode load; the collector is Chaos VI's
        lua_pushnil(L);
        lua_setglobal(L, gone);
    }
    lua_getglobal(L, "string");
    if (lua_istable(L, -1)) {
        lua_pushnil(L);
        lua_setfield(L, -2, "dump");
    }
    lua_pop(L, 1);
    lua_sethook(L, hook, LUA_MASKCOUNT, 100000);
    luaL_newmetatable(L, kEntityMeta);
    static const luaL_Reg em[] = {{"__eq", entEq}, {"__tostring", entStr}, {nullptr, nullptr}};
    luaL_setfuncs(L, em, 0);
    lua_createtable(L, 0, 2);
    lua_pushcfunction(L, entValid);
    lua_setfield(L, -2, "valid");
    lua_pushcfunction(L, entExists);
    lua_setfield(L, -2, "exists");
    lua_setfield(L, -2, "__index");
    lua_pop(L, 1);
    // every namespace as a global table that finds its commands by name
    std::string last;
    for (size_t k = 0; k < sizeof kLuaNatives / sizeof *kLuaNatives; ++k) {
        const LuaNative& n = kLuaNatives[k];
        g_native[std::string(n.ns) + "." + n.name] = int(k);
        if (last == n.ns) continue;
        last = n.ns;
        lua_newtable(L);
        lua_createtable(L, 0, 1);
        lua_pushstring(L, n.ns);
        lua_pushcclosure(L, nsIndex, 1);
        lua_setfield(L, -2, "__index");
        lua_setmetatable(L, -2);
        lua_setglobal(L, n.ns);
    }
    static const luaL_Reg api[] = {{"effect", cEffect}, {"wait", cWait}, {"run", cRun}, {"player", cPlayer}, {"vehicle", cVehicle},
                                   {"coords", cCoords}, {"vec", cVec}, {"nearbyPeds", cNearbyPeds}, {"nearbyVehicles", cNearbyVehicles},
                                   {"notify", cNotify}, {"log", cLog}, {"joaat", cJoaat}, {"modelKey", cModelKey}, {"now", cNow},
                                   {"push", cPush}, {"remove", cRemove}, {"release", cRelease},
                                   {"drawRect", cDrawRect}, {"drawText", cDrawText},
                                   {"spawnVehicle", cSpawnVehicle}, {"spawnPed", cSpawnPed},
                                   {"spawnObject", cSpawnObject}, {"mover", cMover}, {"pedsWide", cPedsWide}, {"allPeds", cPedsWide},
                                   {"vehiclesWide", cVehiclesWide}, {"allVehicles", cVehiclesWide}, {"objects", cObjects}, {"canScan", cCanScan}, {"setWeather", cSetWeather},
                                   {"clearWeather", cClearWeather}, {"gravity", cGravity}, {"canScale", cCanScale},
                                   {"setScale", cSetScale}, {"clearScale", cClearScale}, {"save", cSave}, {"load", cLoad}, {"probe", cProbe}, {"giveWeapon", cGiveWeapon}, {"dressDefault", cDressDefault}, {"weapons", cWeapons},
                                   {"teleport", cTeleport}, {"teleporting", cTeleporting}, {"canTeleport", cCanTeleport},
                                   {"groundZ", cGroundZ}, {"groundOffset", cGroundOffset}, {"showAs", cShowAs}, {"reveal", cReveal},
                                   {"rain", cRain}, {"stopRain", cStopRain}, {"changeBody", cChangeBody}, {"restoreBody", cRestoreBody},
                                   {"canChangeBody", cCanChangeBody}, {"setHead", cSetHead}, {"canSetHead", cCanSetHead},
                                   {"playerSize", cPlayerSize}, {"everyoneSize", cEveryoneSize}, {"canResize", cCanResize},
                                   {"randomOutfit", cRandomOutfit}, {"canRandomOutfit", cCanRandomOutfit}, {"takeAPiss", cTakeAPiss},
                                   {"peeing", cPeeing}, {"swapVehicle", cSwapVehicle}, {"canSwapVehicle", cCanSwapVehicle},
                                   {"removeVehicle", cRemoveVehicle}, {"canRemoveVehicle", cCanRemoveVehicle}, {"eject", cEject},
                                   {"lockIn", cLockIn}, {"detonate", cDetonate}, {"detonating", cDetonating},
                                   {"liftTraffic", cLiftTraffic}, {"canLiftTraffic", cCanLiftTraffic}, {"upgradeVehicle", cUpgradeVehicle},
                                   {"upgradeTraffic", cUpgradeTraffic}, {"canUpgrade", cCanUpgrade}, {"invisibleWall", cInvisibleWall},
                                   {"canInvisibleWall", cCanInvisibleWall}, {"fakeCrash", cFakeCrash}, {"canFakeCrash", cCanFakeCrash},
                                   {"spawnHostiles", cSpawnHostiles}, {"canSpawnHostiles", cCanSpawnHostiles},
                                   {"randomLoadout", cRandomLoadout}, {"canRandomLoadout", cCanRandomLoadout},
                                   {"launchersForEveryone", cLaunchersForEveryone}, {"canGiveLaunchers", cCanGiveLaunchers},
                                   {"firstPerson", cFirstPerson}, {"canFirstPerson", cCanFirstPerson}, {"kickflip", cKickflip},
                                   {"canKickflip", cCanKickflip}, {"throw", cThrow}, {"knockOut", cKnockOut}, {"knockedOut", cKnockedOut},
                                   {"godMode", cGodMode}, {"inCutscene", cInCutscene}, {"scriptCam", cScriptCam}, {"zootopia", cZootopia},
                                   {"setChaosSpeed", cSetChaosSpeed}, {"setEffectLength", cSetEffectLength},
                                   {"setComboEffects", cSetComboEffects}, {"noChaos", cNoChaos}, {"hideUi", cHideUi},
                                   {"noPausing", cNoPausing}, {"cycleCamera", cCycleCamera},
                                   {"reinvoke", cReinvoke}, {"hasHistory", cHasHistory}, {"deepFry", cDeepFry},
                                   {"screenFx", cScreenFx}, {"fullWater", cFullWater}, {"noWater", cNoWater},
                                   {"canTextureless", cCanTextureless}, {"textureless", cTextureless}, {"fpsLimit", cFpsLimit},
                                   {nullptr, nullptr}};
    luaL_newlib(L, api);
    lua_pushinteger(L, 3);  // v0.14.5: 3 (every built-in effect's helpers); v0.14.0: 2 (chaos.save / chaos.load)
    lua_setfield(L, -2, "version");
    lua_setglobal(L, "chaos");
    lua_atpanic(L, [](lua_State* s) -> int {
        char m[400];
        snprintf(m, sizeof m, "chaos: lua: unprotected error: %s", lua_tostring(s, -1));
        logLine(m);
        return 0;
    });
    // math.random seeded from the clock
    lua_getglobal(L, "math");
    lua_getfield(L, -1, "randomseed");
    lua_pushinteger(L, lua_Integer(GetTickCount64()));
    lua_pcall(L, 1, 0, 0);
    lua_pop(L, 1);
}

// Every .lua file in every pack folder, in name order.
// v0.12.6 (Reload Effects): nothing of Lua's still running or waiting (a coroutine, a spawn on the worker).
bool idle() { return g_cos.empty() && g_orphans.empty(); }
void unload() {
    chaos_vk_clear_all_fx();
    g_luaScriptCam = 0;
    g_noPause = false;
    if (L) lua_close(L);
    L = nullptr;
    g_fx.clear();
    g_cos.clear();
    g_store.clear();  // read again from the files
}
void load() {
    std::error_code ec;
    int files = 0;
    const int before = kCount;
    std::vector<std::wstring> roots;
    roots.push_back(menu::pluginDir() + L"ChaosVI/effects/");
    const std::wstring dataRoot = menu::dataDir() + L"ChaosVI/effects/";
    if (normPathW(dataRoot) != normPathW(roots[0])) roots.push_back(dataRoot);
    std::vector<std::string> loadedDirs;
    bool hasOriginals = false, hasChaos = false;
    for (const std::wstring& root : roots) {
        hasOriginals = hasOriginals || std::filesystem::is_directory(normPathW(root + L"ChaosVI Originals"), ec);
        hasChaos = hasChaos || std::filesystem::is_directory(normPathW(root + L"Chaos"), ec);
    }
    for (const std::wstring& root : roots) {
        if (!std::filesystem::is_directory(normPathW(root), ec)) continue;
        std::vector<std::wstring> folders;  // v0.12.2: pack folders in name order too, so a pack's _shared.lua comes first
        for (const auto& ent : std::filesystem::directory_iterator(normPathW(root), ec)) {
            if (!ent.is_directory(ec)) continue;
            std::string fn = ent.path().filename().string();
            if (fn.empty() || fn[0] == '.') continue;
            if ((hasOriginals && fn == "Chaos VI") || (hasChaos && fn == "ChaosModV Classics")) continue;
            if (std::find(loadedDirs.begin(), loadedDirs.end(), fn) != loadedDirs.end()) continue;
            loadedDirs.push_back(fn);
            folders.push_back(utf8ToWide(fn));
        }
        std::sort(folders.begin(), folders.end(), [](const std::wstring& x, const std::wstring& y) { return lowerW(x) < lowerW(y); });
        for (const std::wstring& folderName : folders) {
            const std::wstring folder = root + folderName + L"/";
            const std::string packName = wideToUtf8(folderName);
            std::vector<std::wstring> names;
            for (const auto& ent : std::filesystem::directory_iterator(normPathW(folder), ec)) {
                if (ent.is_directory(ec)) continue;
                std::string fn = ent.path().filename().string();
                if (fn.size() > 4 && strcasecmp(fn.c_str() + fn.size() - 4, ".lua") == 0) names.push_back(utf8ToWide(fn));
            }
            if (names.empty()) continue;
            std::sort(names.begin(), names.end(), [](const std::wstring& x, const std::wstring& y) { return lowerW(x) < lowerW(y); });
            const int packBefore = kCount;
            int packFiles = 0;
            for (const std::wstring& w : names) {
                if (!L) open();
                if (!L) {
                    logLine("chaos: lua: couldn't start Lua; Lua packs are off");
                    return;
                }
                const std::string file = wideToUtf8(w);
                char m[600];
                FILE* fp = _wfopen((folder + w).c_str(), L"rb");
                if (!fp) continue;
                std::string src;
                char buf[8192];
                for (size_t got; (got = fread(buf, 1, sizeof buf, fp)) > 0 && src.size() < (4u << 20);) src.append(buf, got);
                fclose(fp);
                g_pack = packName;
                g_folder = folder;
                g_stem = w.size() > 4 ? w.substr(0, w.size() - 4) : w;
                g_loadingPack = packNameFor(folder, packName.c_str());
                g_file = packName + "/" + file;
                const int had = kCount;
                const std::string chunk = "@" + g_file;
                if (luaL_loadbufferx(L, src.data(), src.size(), chunk.c_str(), "t") != LUA_OK) {
                    snprintf(m, sizeof m, "chaos: lua: %s", lua_tostring(L, -1));
                    logLine(m);
                    lua_pop(L, 1);
                    continue;
                }
                g_callStart = GetTickCount64();
                const int st = lua_pcall(L, 0, 0, 0);
                g_callStart = 0;
                if (st != LUA_OK) {
                    snprintf(m, sizeof m, "chaos: lua: %s (%d effects added before that)", lua_tostring(L, -1), kCount - had);
                    logLine(m);
                    lua_pop(L, 1);
                } else if (kCount == had && !file.empty() && file[0] != '_') {
                    snprintf(m, sizeof m, "chaos: lua pack %s: %s added 0 effects", packName.c_str(), file.c_str());
                    logLine(m);
                }
                ++packFiles;
                ++files;
            }
            if (packFiles > 0) {
                char pm[200];
                const int added = kCount - packBefore;
                snprintf(pm, sizeof pm, "chaos: lua pack %s: %d effect%s from %d file%s", packName.c_str(),
                         added, added == 1 ? "" : "s", packFiles, packFiles == 1 ? "" : "s");
                logLine(pm);
            }
        }
        g_loadingPack.clear();
        g_file = "(running)";
        matchSounds(root, folders);
    }
    if (files) {
        char m[160];
        snprintf(m, sizeof m, "chaos: lua: %d effects from %d file%s (Lua 5.4.7)", kCount - before, files, files == 1 ? "" : "s");
        logLine(m);
    }
}
}  // namespace luapk

// Called by the pack thunks for an effect that came from Lua.
void luaStart(int n) {
    g_packFx[size_t(n)].tickOff = false;
    const luapk::LuaFx& f = luapk::g_fx[size_t(g_packFx[size_t(n)].lua)];
    if (f.start != LUA_NOREF) luapk::startCo(f.start, g_packFx[size_t(n)].lua, "start");
}
void luaTick(int n, double dt) {
    if (g_packFx[size_t(n)].tickOff) return;
    const luapk::LuaFx& f = luapk::g_fx[size_t(g_packFx[size_t(n)].lua)];
    if (f.tick != LUA_NOREF) luapk::pcallRef(f.tick, g_packFx[size_t(n)].lua, "tick", 1, dt, nullptr);
}
void luaStop(int n) {
    const luapk::LuaFx& f = luapk::g_fx[size_t(g_packFx[size_t(n)].lua)];
    if (f.stop != LUA_NOREF) luapk::startCo(f.stop, g_packFx[size_t(n)].lua, "stop");
}
int luaUsable(int n) {
    const luapk::LuaFx& f = luapk::g_fx[size_t(g_packFx[size_t(n)].lua)];
    if (f.usable == LUA_NOREF) return 1;
    bool ok = false;
    return luapk::pcallRef(f.usable, g_packFx[size_t(n)].lua, "usable", 0, 0, &ok) ? (ok ? 1 : 0) : -1;
}
