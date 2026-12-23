namespace looks {
constexpr uint32_t kGameBuild = 1794606036u, kImageSize = 0x0B06D000u;
constexpr uint64_t kResolveRva = 0x0526E340, kModelRva = 0x000BF810, kLookRva = 0x05B56080, kRecordRva = 0x02778940,
                   kDressRva = 0x019E4E60, kResidentRva = 0x019E4DD0, kRequestRva = 0x007A0E80;
constexpr uint32_t kModelInfoOff = 0x20, kFiledOff = 0x21C, kStampOff = 0x3D8, kNoModel = 0x3FFFFF;
constexpr uint8_t kWholeLook = 2;
constexpr int kMostLooks = 128;

const uint8_t kResolveSig[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8};
const uint8_t kModelSig[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x85, 0xC9, 0x74, 0x4B, 0x44, 0x8B, 0x15};
const uint8_t kLookSig[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xCE, 0xC7, 0x41, 0x08, 0x00, 0x00, 0x03, 0xFF};
const uint8_t kRecordSig[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8D, 0x74, 0x24, 0x28, 0x48, 0x89, 0xCA};
const uint8_t kDressSig[] = {0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x90, 0x00, 0x00, 0x00, 0x48, 0x8B, 0xB4, 0x24, 0xD8, 0x00, 0x00, 0x00};
const uint8_t kResidentSig[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xCE, 0x48, 0x8D, 0x7C, 0x24, 0x20,
                                0x48, 0x89, 0xF9, 0x48, 0x89, 0xF2, 0xE8};
const uint8_t kRequestSig[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x4C, 0x89, 0xC8, 0x4C, 0x8B, 0x8C, 0x24, 0xB8, 0x00,
                               0x00, 0x00, 0x48, 0x89, 0xCF, 0x48, 0x8B, 0x8C, 0x24, 0xB0, 0x00, 0x00, 0x00};

struct Delegate { const void* ctx; uint64_t invoke, copy, destroy; };
static_assert(sizeof(Delegate) == 32, "the game copies a delegate as 32 bytes");
using ResolveFn = uint64_t(MS_ABI*)(const void*);
using ModelFn = uint64_t(MS_ABI*)(uint64_t, uint32_t*, uint8_t);
using LookFn = uint8_t*(MS_ABI*)(uint8_t*, uint32_t, uint32_t);
using RecordFn = uint64_t(MS_ABI*)(const uint8_t*);
using DressFn = uint8_t(MS_ABI*)(uint64_t, const uint8_t*, uint8_t, uint64_t, const Delegate*, const Delegate*);
using ResidentFn = uint8_t(MS_ABI*)(const uint8_t*);
using RequestFn = void*(MS_ABI*)(uint8_t*, const uint8_t*, uint32_t, const float*, const Delegate*, const Delegate*);

uint64_t g_base = 0;
int g_state = 0;  // 0 unchecked, 1 ready, -1 not this build
bool g_faulted = false;
const char* g_why = "";

bool readable(uint64_t p, size_t n) {
    return chaos_pengvin_is_readable(p, n);
}
bool same(uint64_t rva, const uint8_t* sig, size_t n) { return readable(g_base + rva, n) && memcmp(reinterpret_cast<const void*>(g_base + rva), sig, n) == 0; }

bool check() {
    if (g_faulted) { g_why = "switched off after a fault this session (ViceHook.log)"; return false; }
    if (g_state) return g_state > 0;
    g_state = -1;
    g_base = reinterpret_cast<uint64_t>(getGameBase());
    uint32_t pe = 0, stamp = 0, size = 0;
    if (!g_base || !readable(g_base, 0x400)) { g_why = "game image not found"; return false; }
    memcpy(&pe, reinterpret_cast<const void*>(g_base + 0x3C), 4);
    if (pe < 0x40 || pe > 0x1000 || !readable(g_base + pe, 0x60)) { g_why = "game image unreadable"; return false; }
    memcpy(&stamp, reinterpret_cast<const void*>(g_base + pe + 8), 4);
    memcpy(&size, reinterpret_cast<const void*>(g_base + pe + 0x18 + 0x38), 4);
    if (stamp != kGameBuild || size != kImageSize) { g_why = "needs game build 1.0.2.1"; return false; }
    if (!same(kResolveRva, kResolveSig, sizeof kResolveSig) || !same(kModelRva, kModelSig, sizeof kModelSig) ||
        !same(kLookRva, kLookSig, sizeof kLookSig) || !same(kRecordRva, kRecordSig, sizeof kRecordSig) ||
        !same(kDressRva, kDressSig, sizeof kDressSig) || !same(kResidentRva, kResidentSig, sizeof kResidentSig) ||
        !same(kRequestRva, kRequestSig, sizeof kRequestSig)) {
        g_why = "the game's look routines aren't where 1.0.2.1 has them";
        return false;
    }
    g_state = 1;
    return true;
}

// ---- calls into the game (guarded via PengVIn run_guarded). ----
uint64_t guardedResolve(uint64_t a, uint64_t b) {
    alignas(16) uint64_t ref[2] = {a, b};
    uint64_t r = 0;
    if (!sehGuard([&]() { r = reinterpret_cast<ResolveFn>(g_base + kResolveRva)(ref); })) {
        g_faulted = true;
        return 0;
    }
    return r;
}
// 1 found, 0 not in the game's model list, -1 a fault.
int guardedModel(uint64_t key, uint32_t* number, uint64_t* record) {
    int res = 0;
    if (!sehGuard([&]() {
            uint32_t n = kNoModel;
            const uint64_t r = reinterpret_cast<ModelFn>(g_base + kModelRva)(key, &n, 1);
            *number = n & kNoModel;
            *record = r;
            res = r && *number != kNoModel ? 1 : 0;
        })) {
        g_faulted = true;
        return -1;
    }
    return res;
}
// A fault reading a look's key is asked again (it can fault once after a model change), so it doesn't switch off.
int guardedLook(uint32_t number, uint32_t index, uint8_t* key16) {
    if (!sehGuard([&]() {
            memset(key16, 0, 16);
            reinterpret_cast<LookFn>(g_base + kLookRva)(key16, number, index);
        })) {
        return -1;
    }
    return 1;
}
int guardedResident(const uint8_t* key16) {
    int res = 0;
    if (!sehGuard([&]() { res = reinterpret_cast<ResidentFn>(g_base + kResidentRva)(key16) ? 1 : 0; })) {
        g_faulted = true;
        return -1;
    }
    return res;
}
// 1 the game took the request, 0 it didn't (its invalid key came back), -1 a fault.
int guardedRequest(const uint8_t* key) {
    alignas(16) uint8_t out[16] = {};
    alignas(16) float pos[4] = {};  // read with an aligned load
    alignas(16) Delegate none[2] = {};
    int res = 0;
    if (!sehGuard([&]() {
            reinterpret_cast<RequestFn>(g_base + kRequestRva)(out, key, 0, pos, &none[0], &none[1]);
            res = memcmp(out, key, 12) == 0 ? 1 : 0;
        })) {
        g_faulted = true;
        return -1;
    }
    return res;
}
// 1 taken, 0 not taken (yet), 2 no outfit record yet (its files aren't in), -1 a fault.
int guardedDress(uint64_t ped, const uint8_t* key16) {
    alignas(16) Delegate none[2] = {};
    int res = 0;
    if (!sehGuard([&]() {
            const uint64_t record = reinterpret_cast<RecordFn>(g_base + kRecordRva)(key16);
            if (!readable(record + kStampOff, 8)) { res = 2; return; }
            const uint64_t stamp = *reinterpret_cast<const uint64_t*>(record + kStampOff);
            res = reinterpret_cast<DressFn>(g_base + kDressRva)(ped, key16, kWholeLook, stamp, &none[0], &none[1]) ? 1 : 0;
        })) {
        g_faulted = true;
        return -1;
    }
    return res;
}
uint64_t modelInfo(uint64_t ped) {
    uint64_t info = 0;
    if (ped && readable(ped + kModelInfoOff, 8)) memcpy(&info, reinterpret_cast<const void*>(ped + kModelInfoOff), 8);
    return info;
}

// The donor model's number and the hash its looks are filed under. 1 ok, 0 not a model with looks, -1 unavailable.
int donorOf(uint64_t donor, uint32_t* number, uint32_t* filed) {
    uint64_t record = 0;
    *filed = 0;
    const int r = guardedModel(donor, number, &record);
    if (r < 0) { g_why = "the game's model lookup faulted (switched off)"; return -1; }
    if (!r) { g_why = "not in the game's model list"; return 0; }
    if (readable(record + kFiledOff, 4)) memcpy(filed, reinterpret_cast<const void*>(record + kFiledOff), 4);
    if (!*filed) { g_why = "no looks of its own"; return 0; }
    return 1;
}

// How many looks the donor model has (Kerosene looks::countOf). -1 unavailable.
int countOf(uint64_t donor) {
    if (!check()) return -1;
    uint32_t number = 0, filed = 0;
    const int r = donorOf(donor, &number, &filed);
    if (r <= 0) return r;
    alignas(16) uint8_t key[16];
    uint32_t first = 0;
    int n = 0;
    for (; n < kMostLooks; ++n) {
        if (guardedLook(number, uint32_t(n), key) < 0) { g_why = "the game's looks couldn't be read just now"; return n ? n : -1; }
        uint32_t id = 0, under = 0;
        memcpy(&id, key, 4);
        memcpy(&under, key + 4, 4);
        if (!id || under != filed || (n > 0 && id == first)) break;
        if (!n) first = id;
    }
    if (!n) g_why = "no looks of its own";
    return n;
}

// Worker fiber: look `index` of model `donor` put on p, who stays who they are (Kerosene looks::wearFrom, the same
// timing: files asked for every second while they aren't in, dressed as soon as they're in or tried 0.75 s after the
// first ask, then every 0.25 s, for up to 10 s). True when the game took it; *why says why not.
bool wearFrom(Ped p, uint64_t donor, int index, const char** why) {
    *why = "";
    if (!check()) { *why = g_why; return false; }
    if (!ENTITY::DOES_ENTITY_EXIST(p)) { *why = "no ped"; return false; }
    uint64_t ped = guardedResolve(p.a, p.b);
    const uint64_t self = modelInfo(ped);
    if (!ped || !self) { *why = g_faulted ? "fault reading the ped (switched off)" : "the ped can't be read"; return false; }
    uint32_t number = 0, filed = 0;
    if (donorOf(donor, &number, &filed) <= 0) { *why = g_why; return false; }
    alignas(16) uint8_t key[16];
    bool got = false;
    for (int reads = 0; reads < 3 && !got; ++reads) {
        if (reads) WAIT(200);
        got = guardedLook(number, uint32_t(index), key) > 0;
    }
    uint32_t id = 0, under = 0;
    memcpy(&id, key, 4);
    memcpy(&under, key + 4, 4);
    if (!got || !id || under != filed) { *why = "that look couldn't be read"; return false; }

    const double t0 = GetTickCount64() / 1000.0;
    double nextTry = t0 + 0.75, nextAsk = t0;
    int refusals = 0, last = 2, calls = 0;
    for (;;) {
        const double now = GetTickCount64() / 1000.0;
        const int resident = guardedResident(key);
        if (resident < 0) { *why = "the game's loader faulted (switched off)"; return false; }
        if (resident == 0 && now >= nextAsk) {
            const int r = guardedRequest(key);
            nextAsk = now + 1.0;
            if (r < 0) { *why = "the game's loader faulted (switched off)"; return false; }
            refusals = r ? 0 : refusals + 1;
            if (refusals >= 3) { *why = "the game wouldn't load it"; return false; }
        }
        if (resident == 1 && !calls && nextTry > now) nextTry = now;
        if (now >= nextTry) {
            ped = guardedResolve(p.a, p.b);
            if (g_faulted) { *why = "fault reading the ped (switched off)"; return false; }
            if (!ped || modelInfo(ped) != self) { *why = "you changed model"; return false; }
            last = guardedDress(ped, key);
            ++calls;
            if (last < 0) { *why = "the game's dressing faulted (switched off)"; return false; }
            if (last == 1) return true;
            nextTry = now + 0.25;
        }
        if (now - t0 >= 10.0) break;
        WAIT(100);
    }
    *why = last == 2 ? "its files didn't load" : "the game didn't take it";
    return false;
}

constexpr uint64_t kMetaRva = 0x00FE83B0, kRemoveRva = 0x027AB720, kKeyRva = 0x01A67930;
constexpr uint64_t kWearNative = 0x33E80177B03DA5B6ull;
constexpr uint32_t kEcsOff = 0x9C, kCountOff = 0x160, kBlocksOff = 0x168, kEntrySize = 0x28, kItemOff = 0x50, kCatOff = 0x54;
constexpr uint32_t kGenderOff = 0x264, kGenderOther = 0xF6A70676u, kMaxComponents = 512;
constexpr uint8_t kRemoveFlags = 0x1D;
const uint8_t kMetaSig[] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00};
const uint8_t kRemoveSig[] = {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x85, 0xC9,
                              0x74, 0x48, 0x83, 0x7A, 0x08, 0x00, 0x48, 0x89, 0xD7, 0x74, 0x3F, 0x8B, 0xA9, 0x9C, 0x00, 0x00, 0x00};
const uint8_t kKeySig[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x44, 0x89, 0xC0, 0x44, 0x89, 0xC5,
                           0x89, 0x11, 0x44, 0x89, 0x49, 0x04, 0x66, 0xC7, 0x41, 0x09};
// Category hashes (joaat of the names in the game's category table; Kerosene metaped.cpp). Clothes that cover the body:
const uint32_t kCovering[] = {
    0x768BC00Au, 0x3E3E663Eu, 0xC78A7E1Bu, 0xA997270Cu, 0x05028601u, 0xF8B760F6u, 0xB26E035Du, 0x156C4292u,
    0x8BE5B104u, 0x1FA32872u, 0x12E116B2u, 0xDBF778A1u, 0x1B3E549Cu, 0xD0C4E8D3u, 0xC4F25EB5u, 0xB7174333u,
    0x2530336Du, 0x1D36A415u, 0x3F50F104u, 0xCDC8E407u, 0xC18815D6u, 0x690FFEE0u, 0x2CAA4535u, 0x332E92D8u,
    0x70D4BE6Au, 0x0818A780u, 0x7C3C43E7u, 0xB82D0DBAu, 0xAD664D61u, 0x53D302D9u, 0xE06D30CEu, 0xECE2D351u,
    0x9DEBFCC2u, 0x485EE834u, 0x52B16A2Eu, 0x995B4F19u, 0xAC641C9Au, 0x69BE105Fu, 0x58FED40Cu, 0xE067789Fu,
    0xF6DA9DB6u, 0x98647411u, 0x596DBAB8u, 0xF6D4976Du, 0x1D4C528Au, 0xC9A23663u, 0xAED56539u, 0x917311A8u,
    0x49C12CE0u, 0xF5D208E9u, 0xA0E3AB7Fu, 0xDAB87ACEu, 0xFC364CF7u, 0xD7C6BADDu, 0xC694E875u, 0xF861E7CAu,
    0x777EC6EFu, 0x2393DFC8u, 0xABDEF141u, 0x7B420F92u, 0x0F8C1911u, 0x6034E61Eu, 0xEABE0032u, 0xBF41715Du,
    0x8947A41Cu, 0xF8BB65BEu, 0xD61925EEu, 0x67C09EC8u, 0x23858DCEu, 0xDF42DDF8u, 0x12805080u, 0x8E88BCDEu,
    0xF31023B4u, 0xD8814344u
};
// Accessories: hats, masks, glasses, jewellery, bags, holsters...
const uint32_t kAccessories[] = {
    0x9925C067u, 0x1D79B81Cu, 0xF9C3EB12u, 0x119F1244u, 0xFC12C26Eu, 0x6AA98185u, 0x7505EF42u, 0xAD29236Eu,
    0xD06BD5B2u, 0xD49A5421u, 0xBE054C73u, 0x1C1DD8CEu, 0x7A4CDFC3u, 0xBD36AE49u, 0x3599A872u, 0xBCC9A791u,
    0xC721C2ABu, 0x29972BF5u, 0xCDD4AEB5u, 0x1B59D99Eu, 0x589AD0AEu, 0x83258230u, 0x515C25F5u, 0xD252B18Fu,
    0xB8F8D0AEu, 0x2406AF37u, 0x5519B61Au, 0x5FC29285u, 0xFE75E818u, 0xE55253E8u, 0x284F1925u, 0xC9789984u,
    0x357638EAu, 0x7939AA29u, 0x804BC50Du, 0x7B434C9Au, 0xE42FA6F7u, 0x7FE84E9Eu, 0xFA35111Fu, 0x5B72184Au,
    0x1B2AE76Cu, 0x0F334493u, 0x4835F342u, 0x3F7F3587u, 0x35BC0933u, 0x3ABFC3EEu, 0xF833735Au, 0xF463F569u,
    0x3620668Eu, 0x5374A87Eu, 0x98C1C4CEu, 0xAE0CADF3u, 0x2BBA24D3u, 0x71C2EC23u, 0x041E206Du, 0x877A2CF7u,
    0x81332D8Cu, 0x507C807Du, 0x76F0E272u, 0x35C97FE3u, 0x1D59E7C9u, 0x9BD332FBu, 0x2BEF17A5u, 0x3EFBF17Au,
    0xE193801Eu, 0xF6C29CF8u, 0x423D8367u, 0xECA1A362u, 0x95C392B3u, 0x813B3D06u, 0xA0D27180u, 0x874E227Fu,
    0x1C25FCFFu, 0x8D150D40u, 0xB699A081u, 0x5FA93914u, 0xB57E3AA1u, 0x9B20585Au, 0x6A3525F3u, 0xBC87A0F7u,
    0xF8F6EA7Du, 0xB6AA477Fu, 0x36F78B53u, 0x198C9A6Eu, 0xBB96160Du, 0x1ED4D745u, 0x75060BEDu, 0x9899D996u,
    0xA478703Eu, 0x6D7004FEu, 0x3E433B5Fu, 0xEF9F3DC2u, 0x46B0D46Fu, 0x25EDE02Au, 0xBF718B3Au, 0xD2F55047u,
    0x398A31B5u
};
// The person: body layers, head, eyes, teeth, lashes, nails, skin tone, make-up. Never taken off.
constexpr uint32_t kBaseTops = 0x34596CE1u, kBaseBottoms = 0x4E347DC1u, kBodyUppers = 0x3817131Du, kBodyLowers = 0x44925BFDu;
const uint32_t kBodyCats[] = {
    kBaseTops, kBaseBottoms, 0xB094E700u, 0x6EDE472Eu, 0x05DCC7A8u, 0x121D2B2Bu, kBodyUppers, kBodyLowers,
    0xCFDFF07Du, 0x4B894C48u, 0x71D870ADu, 0xA684DF51u, 0xAC82AD6Bu, 0x20AAFA4Du, 0x5E03C64Bu, 0x378AD10Cu,
    0xC43CD230u, 0x61326BC9u, 0xEA24B45Eu, 0x87BBF6B1u, 0x53A7715Fu, 0x96EDAE5Cu, 0x5CA211D2u, 0xC348277Eu,
    0xDE72533Bu, 0x9FA9B61Du, 0xDD786BF7u, 0xF87BA513u, 0xEE602204u, 0x123AA1ABu, 0xB7F3ECA1u, 0xC97C0C01u,
    0x2F8556CDu, 0x38B84C7Du, 0xCDECC238u, 0x3C31D8BFu, 0x2B7F9BC8u, 0x7C50AD43u, 0xBC5D1108u, 0x83A664E7u,
    0xBB5A1E47u, 0x83BC550Au, 0x9F7CE58Fu, 0x8CBFFD53u, 0x424F80A0u
};
const uint32_t kHairCats[] = {0x864B03AEu, 0x7C3689DCu, 0xDCEE8C18u, 0x44D2709Fu, 0xB84DB493u, 0x85DC8364u};

using MetaFn = uint64_t(MS_ABI*)(uint32_t);
struct Slice { const uint32_t* categories; uint32_t count; uint32_t reserved; };
static_assert(sizeof(Slice) == 16, "MetaPed category slice layout");
using RemoveFn = void(MS_ABI*)(uint64_t, const Slice*, void*, uint8_t);
using KeyFn = uint8_t*(MS_ABI*)(uint8_t*, uint32_t, uint32_t, uint32_t);

int g_pieceState = 0;  // 0 unchecked, 1 ready, -1 not available
bool piecesOk() {
    if (!g_pieceState) {
        g_pieceState = check() && same(kMetaRva, kMetaSig, sizeof kMetaSig) && same(kRemoveRva, kRemoveSig, sizeof kRemoveSig) &&
                               same(kKeyRva, kKeySig, sizeof kKeySig) && nativeExists(kWearNative)
                           ? 1 : -1;
        if (g_pieceState < 0 && g_state > 0) g_why = "the game's clothing routines aren't where 1.0.2.1 has them";
    }
    return g_pieceState > 0 && !g_faulted;
}
bool isIn(const uint32_t* b, const uint32_t* e, uint32_t c) { return std::find(b, e, c) != e; }
bool bodyOrHair(uint32_t c) { return isIn(std::begin(kBodyCats), std::end(kBodyCats), c) || isIn(std::begin(kHairCats), std::end(kHairCats), c); }

uint64_t guardedMeta(uint32_t ecs) {
    uint64_t r = 0;
    if (!sehGuard([&]() { r = reinterpret_cast<MetaFn>(g_base + kMetaRva)(ecs); })) {
        g_faulted = true;
        return 0;
    }
    return r;
}
bool guardedRemove(uint64_t ped, const Slice* s) {
    if (!sehGuard([&]() { reinterpret_cast<RemoveFn>(g_base + kRemoveRva)(ped, s, nullptr, kRemoveFlags); })) {
        g_faulted = true;
        return false;
    }
    return true;
}
// 1 built, 0 the model has no gender field, -1 a fault.
int guardedKey(uint64_t ped, uint32_t item, uint8_t* key) {
    int res = 0;
    if (!sehGuard([&]() {
            if (!readable(ped + kModelInfoOff, 8)) { res = 0; return; }
            const uint64_t mi = *reinterpret_cast<const uint64_t*>(ped + kModelInfoOff);
            if (!readable(mi + kGenderOff, 4)) { res = 0; return; }
            const uint32_t h = *reinterpret_cast<const uint32_t*>(mi + kGenderOff);
            const uint32_t gender = h != 0 && h != kGenderOther ? 1u : 0u;
            reinterpret_cast<KeyFn>(g_base + kKeyRva)(key, item, gender, 0);
            key[10] = 0x0F;
            res = 1;
        })) {
        g_faulted = true;
        return -1;
    }
    return res;
}
// The components' categories and definitions. -1 when unreadable now (a rebuild, a fault: nothing switched off).
int guardedList(uint64_t meta, uint32_t* cats, uint64_t* defs) {
    int res = -1;
    if (!sehGuard([&]() {
            if (!readable(meta + kCountOff, 8)) { res = -1; return; }
            const uint32_t count = *reinterpret_cast<const uint32_t*>(meta + kCountOff);
            if (count > kMaxComponents) { res = -1; return; }
            for (uint32_t i = 0; i < count; ++i) {
                const uint64_t blockAt = meta + kBlocksOff + uint64_t(i / 3) * 8;
                if (!readable(blockAt, 8)) { res = -1; return; }
                const uint64_t entry = *reinterpret_cast<const uint64_t*>(blockAt) + uint64_t(i % 3) * kEntrySize;
                if (!readable(entry, 8)) { res = -1; return; }
                const uint64_t def = *reinterpret_cast<const uint64_t*>(entry);
                if (!readable(def + kCatOff, 4)) { res = -1; return; }
                cats[i] = *reinterpret_cast<const uint32_t*>(def + kCatOff);
                defs[i] = def;
            }
            res = int(count);
        })) {
        return -1;
    }
    return res;
}
// The ped's object and its MetaPed object, looked up again every time.
bool objects(Ped p, uint64_t* ped, uint64_t* meta) {
    *ped = *meta = 0;
    if (!piecesOk() || !ENTITY::DOES_ENTITY_EXIST(p)) return false;
    *ped = guardedResolve(p.a, p.b);
    uint32_t ecs = 0;
    if (*ped && readable(*ped + kEcsOff, 4)) memcpy(&ecs, reinterpret_cast<const void*>(*ped + kEcsOff), 4);
    if (ecs) *meta = guardedMeta(ecs);
    return *ped && *meta;
}
struct Comp { uint32_t cat; uint64_t def; };
// What p wears: every component (category, definition). False when it can't be read now.
bool components(Ped p, std::vector<Comp>* out) {
    out->clear();
    uint64_t ped = 0, meta = 0;
    if (!objects(p, &ped, &meta)) return false;
    std::vector<uint32_t> cats(kMaxComponents);  // on the heap: the fibers' stacks are small
    std::vector<uint64_t> defs(kMaxComponents);
    const int n = guardedList(meta, cats.data(), defs.data());
    if (n < 0) return false;
    for (int i = 0; i < n; ++i) out->push_back({cats[size_t(i)], defs[size_t(i)]});
    return true;
}
// Every component in these categories off p.
bool takeOff(Ped p, const std::vector<uint32_t>& cats) {
    uint64_t ped = 0, meta = 0;
    if (cats.empty() || !objects(p, &ped, &meta)) return false;
    const Slice s{cats.data(), uint32_t(cats.size()), 0};
    return guardedRemove(ped, &s);
}
// Worker fiber: one piece (an item of the game's catalog) onto p, for p's body: its key built, its files asked for and
// waited for (4 s at most), then put on by the game's script command. True when the game said it went on.
bool wearItem(Ped p, uint32_t item, const char** why, int waits = 80) {
    *why = "";
    uint64_t ped = 0, meta = 0;
    if (!objects(p, &ped, &meta)) { *why = g_faulted ? "a fault (switched off)" : g_why[0] ? g_why : "the ped can't be read"; return false; }
    alignas(16) uint8_t key[16] = {};
    const int r = guardedKey(ped, item, key);
    uint32_t got = 0;
    memcpy(&got, key, 4);
    if (r <= 0 || got != item) { *why = r < 0 ? "the key builder faulted (switched off)" : "no such piece for this body"; return false; }
    for (int i = 0; i < waits; ++i) {  // v0.12.9: how many 50 ms waits for the files (Random Outfit waits less)
        const int in = guardedResident(key);
        if (in < 0) { *why = "the loader faulted (switched off)"; return false; }
        if (in == 1) break;
        if (i % 20 == 0 && guardedRequest(key) < 0) { *why = "the loader faulted (switched off)"; return false; }
        WAIT(50);
    }
    uint64_t lo = 0;
    uint32_t hi = 0;
    memcpy(&lo, key, 8);
    memcpy(&hi, key + 8, 4);
    if (!ENTITY::DOES_ENTITY_EXIST(p)) { *why = "the ped is gone"; return false; }
    if (!vh::invoke<BOOL>(kWearNative, p, lo, hi, TRUE)) { *why = "the game didn't put it on"; return false; }
    return true;
}

// v0.13.0 (the fursuit, "put the suit on faster"): every piece's files asked for at once, then waited for together (up
// to `waits` x 50 ms), so wearing them after is one quick swap each. Returns how many are in. Worker fiber.
int prefetch(Ped p, const uint32_t* items, int n, int waits) {
    uint64_t ped = 0, meta = 0;
    if (n <= 0 || n > 32 || !objects(p, &ped, &meta)) return 0;
    alignas(16) uint8_t keys[32][16] = {};
    bool good[32] = {}, in[32] = {};
    int count = 0;
    for (int w = 0; w <= waits; ++w) {
        if (w % 10 == 0)
            for (int i = 0; i < n; ++i) {
                if (good[i]) continue;
                uint32_t got = 0;
                if (!exists(p) || !objects(p, &ped, &meta)) return count;
                const int r = guardedKey(ped, items[i], keys[i]);
                if (r < 0) return count;
                memcpy(&got, keys[i], 4);
                good[i] = r > 0 && got == items[i];
            }
        count = 0;
        for (int i = 0; i < n; ++i) {
            if (!good[i]) continue;
            if (!in[i]) {
                const int r = guardedResident(keys[i]);
                if (r < 0) return count;
                in[i] = r == 1;
                if (!in[i] && w % 20 == 0 && guardedRequest(keys[i]) < 0) return count;
            }
            count += in[i] ? 1 : 0;
        }
        if (count >= n) return count;
        WAIT(50);
    }
    return count;
}

// Every piece p wears, with its item, category and, when the game's record next to it holds one, its 12-byte key
// (Kerosene metaped.cpp guardedWorn: entry +8 a record; the key is where its item and the 0xFF that ends every key
// are, within 0x20 bytes). So clothes taken off can be put back exactly.
struct Piece { uint32_t item = 0, cat = 0; uint64_t def = 0, lo = 0; uint32_t hi = 0; bool keyed = false; };
constexpr uint32_t kRecordOff = 0x08, kRecordScan = 0x20;
int guardedWorn(uint64_t meta, Piece* out, uint32_t max) {
    int res = -1;
    if (!sehGuard([&]() {
            if (!readable(meta + kCountOff, 8)) { res = -1; return; }
            const uint32_t count = *reinterpret_cast<const uint32_t*>(meta + kCountOff);
            if (count > kMaxComponents || count > max) { res = -1; return; }
            for (uint32_t i = 0; i < count; ++i) {
                const uint64_t blockAt = meta + kBlocksOff + uint64_t(i / 3) * 8;
                if (!readable(blockAt, 8)) { res = -1; return; }
                const uint64_t entry = *reinterpret_cast<const uint64_t*>(blockAt) + uint64_t(i % 3) * kEntrySize;
                if (!readable(entry, 16)) { res = -1; return; }
                const uint64_t def = *reinterpret_cast<const uint64_t*>(entry);
                if (!readable(def + kItemOff, 8)) { res = -1; return; }
                Piece& w = out[i];
                w = Piece{};
                w.def = def;
                w.item = *reinterpret_cast<const uint32_t*>(def + kItemOff);
                w.cat = *reinterpret_cast<const uint32_t*>(def + kCatOff);
                const uint64_t rec = *reinterpret_cast<const uint64_t*>(entry + kRecordOff);
                if (!w.item || !readable(rec, kRecordScan + 12)) continue;
                for (uint32_t o = 0; o <= kRecordScan; o += 4) {
                    const uint8_t* k = reinterpret_cast<const uint8_t*>(rec + o);
                    uint32_t item = 0;
                    memcpy(&item, k, 4);
                    if (item != w.item || k[11] != 0xFF) continue;
                    memcpy(&w.lo, k, 8);
                    memcpy(&w.hi, k + 8, 4);
                    w.keyed = true;
                    break;
                }
            }
            res = int(count);
        })) {
        return -1;
    }
    return res;
}
bool worn(Ped p, std::vector<Piece>* out) {
    out->clear();
    uint64_t ped = 0, meta = 0;
    if (!objects(p, &ped, &meta)) return false;
    std::vector<Piece> buf(kMaxComponents);
    const int n = guardedWorn(meta, buf.data(), kMaxComponents);
    if (n < 0) return false;
    out->assign(buf.begin(), buf.begin() + n);
    return true;
}
// Worker fiber: a piece back on by its own key (files asked for and waited for, 4 s at most).
bool wearKey(Ped p, uint64_t lo, uint32_t hi, int waits = 80) {
    if (!piecesOk() || !lo) return false;
    alignas(16) uint8_t key[16] = {};
    memcpy(key, &lo, 8);
    memcpy(key + 8, &hi, 4);
    for (int i = 0; i < waits; ++i) {  // v0.12.9: how many 50 ms waits for the files (Random Outfit waits less)
        const int in = guardedResident(key);
        if (in < 0) return false;
        if (in == 1) break;
        if (i % 20 == 0 && guardedRequest(key) < 0) return false;
        WAIT(50);
    }
    return ENTITY::DOES_ENTITY_EXIST(p) && vh::invoke<BOOL>(kWearNative, p, lo, hi, TRUE) != FALSE;
}
// Clothes and accessories: what Suspect Is a Furry takes off and puts back.
bool clothing(uint32_t c) { return isIn(std::begin(kCovering), std::end(kCovering), c) || isIn(std::begin(kAccessories), std::end(kAccessories), c); }
}  // namespace looks
