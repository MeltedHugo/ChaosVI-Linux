namespace diag {
// Values found with a testing tool; none in this build, so the features that use them stay off.
std::string labValue(const char*) { return ""; }
bool rd(uint64_t a, void* out, size_t n) {
    if (a < 0x10000) return false;
    return chaos_pengvin_read(a, out, n);
}
template <class T> bool rdv(uint64_t a, T& v) { return rd(a, &v, sizeof v); }
std::string labPath(const char* name) {
    return normPathW(menu::pluginDir()) + name;
}
void writeReport(const char* file, const std::string& text) {
    if (FILE* f = fopen(labPath(file).c_str(), "wb")) {
        fwrite(text.data(), 1, text.size(), f);
        fclose(f);
    }
}

// ---- body controls ----
constexpr uint64_t kEntityFromId = 0x04D9FA40, kSetParam = 0x04F95310;
constexpr uint64_t kType3 = 0x0ABC3B18, kType1 = 0x099A9FE8, kType2 = 0x0A95DF30;
constexpr uint32_t kBodyDof = 0x2DEEFADD;
const uint8_t kSigEntity[] = {0x48, 0x83, 0xEC, 0x28, 0xE8, 0x17, 0x00, 0x00, 0x00, 0x48, 0x85, 0xC0, 0x74, 0x09, 0x48, 0x8B};
const uint8_t kSigSet[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x58};
const uint32_t kKnown[] = {0xFBC18785, 0x47164EB7, 0xF8CA1901, 0x377B0101, 0x48F90678, 0xF9BC636E, 0x12B6DD5F, 0xB3E7142F, 0x36C800C8,
    0x8A7D0C78, 0xB2EFCB7F, 0xF9DC7B4C, 0xC7717EDF, 0xA064C82B, 0x9B89A2B0, 0xEFC858C0, 0x74A5940E, 0x860A629A, 0xA1AEDE2A, 0xB0C81E7F,
    0x9FFEC641, 0x3F088CD7, 0x0978BF99, 0x596B89F1, 0xFC1AAED3, 0x6C83D62B, 0xA64A2B22, 0xEE16A69C, 0xB65F7951, 0x1D70BFC2, 0x2267FEEB,
    0x5A502AE2, 0x525A6395, 0x7636CA63, 0x9E37DC2E, 0x4C92B04A, 0xB3925C52, 0x798AA11F, 0x6D8264CA, 0xFB039566, 0xAB82DA7B, 0xC8A41369,
    0x5A7029E5, 0x37657A6B, 0xC0FD5915, 0xA981E727, 0x7E5F130B, 0x49C5AC98, 0x33C4E1EA, 0x722B3991, 0xE79422CF, 0x083E8443, 0x334633C1,
    0xEFC4DBFF, 0x97D111CF};
bool known(uint32_t id) {
    for (uint32_t k : kKnown)
        if (k == id) return true;
    return false;
}
int g_bodyState = 0;
bool bodyOk() {
    if (g_bodyState == 0)
        g_bodyState = looks::check() && looks::same(kEntityFromId, kSigEntity, sizeof kSigEntity) && looks::same(kSetParam, kSigSet, sizeof kSigSet) ? 1 : -1;
    return g_bodyState > 0;
}
uint64_t guardedEntity(uint32_t id) {
    uint64_t r = 0;
    if (!sehGuard([&]() { r = reinterpret_cast<uint64_t(MS_ABI*)(uint32_t)>(looks::g_base + kEntityFromId)(id); })) {
        g_bodyState = -1;
        return 0;
    }
    return r;
}
bool guardedSet(uint64_t store, uint32_t id, float v) {
    if (!sehGuard([&]() { reinterpret_cast<void(MS_ABI*)(uint64_t, uint32_t, float)>(looks::g_base + kSetParam)(store, id, v); })) {
        g_bodyState = -1;
        return false;
    }
    return true;
}
uint64_t component(uint64_t obj, size_t type) {
    for (int k = 0; k < 6; ++k) {
        uint8_t s = 0;
        if (!rdv(obj + 0x18 + type * 6 + k, s)) return 0;
        if (s != 0x1E) {
            uint64_t v = 0;
            return rdv(obj + 0xA0 + size_t(s) * 8, v) ? v : 0;
        }
    }
    return 0;
}
uint64_t storeOf(uint64_t ped) {
    uint32_t ecs = 0;
    if (!ped || !rdv(ped + 0x9C, ecs) || !ecs) return 0;
    const uint64_t ent = guardedEntity(ecs);
    uint8_t t3 = 0, t1 = 0, t2 = 0;
    if (!ent || !rdv(looks::g_base + kType3, t3) || !rdv(looks::g_base + kType1, t1) || !rdv(looks::g_base + kType2, t2)) return 0;
    const uint64_t x = component(ent, t3);
    uint64_t obj = 0, c = 0, s = 0;
    if (!x || !rdv(x + 8, obj) || !obj) return 0;
    const uint64_t a = component(obj, t1);
    uint8_t i = 0xFF;
    if (!a || !rdv(a + 0x18, c) || !c || !rdv(c + 0xC0 + t2, i) || i == 0xFF || !rdv(c + 0x10 + size_t(i) * 8, s)) return 0;
    return s;
}
struct Ctl { uint32_t id, type; float value; bool has; };
std::vector<Ctl> controls(uint64_t s) {
    std::vector<Ctl> out;
    uint64_t list = 0, frame = 0;
    uint32_t n = 0;
    if (!s || !rdv(s + 0x20, list) || !rdv(s + 0x50, n) || n == 0 || n > 50000) return out;
    rdv(s + 0x68, frame);
    for (uint32_t k = 0; k < n; ++k) {
        uint32_t id = 0, ty = 0;
        uint16_t slot = 0;
        if (!rdv(list + k * 12, id) || !rdv(list + k * 12 + 4, ty) || !rdv(list + k * 12 + 0xA, slot)) break;
        Ctl c{id, ty, 0.f, false};
        if (frame) c.has = rdv(frame + size_t(slot) * 4, c.value) && std::isfinite(c.value);
        out.push_back(c);
    }
    return out;
}
uint64_t myPed() {
    const Ped me = self();
    return exists(me) ? looks::guardedResolve(me.a, me.b) : 0;
}
std::vector<uint32_t> unknownIds(uint64_t store) {
    std::vector<uint32_t> v;
    for (const Ctl& c : controls(store))
        if (c.type == kBodyDof && !known(c.id)) v.push_back(c.id);
    return v;
}
}  // namespace diag
