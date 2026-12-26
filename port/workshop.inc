namespace ws {
constexpr const wchar_t* kHost = L"raw.githubusercontent.com";
constexpr const char* kRepo = "/Ghostdudes/Chaos-VI-Workshop/main/";
constexpr size_t kMaxIndex = 8u << 20, kMaxLua = 1u << 20, kMaxSound = 10u << 20, kMaxPack = 50u << 20, kMaxFiles = 256;
bool hasExt(const std::string& f, const char* ext) {
    const size_t n = strlen(ext);
    return f.size() > n && _stricmp(f.c_str() + f.size() - n, ext) == 0;
}
bool isSound(const std::string& f) { return hasExt(f, ".mp3") || hasExt(f, ".ogg") || hasExt(f, ".wav") || hasExt(f, ".flac"); }
size_t maxSize(const std::string& f) { return isSound(f) ? kMaxSound : kMaxLua; }

struct Fx { std::string name, type, category, desc; };
struct File { std::string path, sha; size_t size = 0; };
struct Pack {
    std::string id, name, author, description, version, link, updated;
    std::vector<File> files;
    std::vector<Fx> fx;
};

// ---- a small JSON reader (index.json only) ----
struct J {
    enum T { Null, Bool, Num, Str, Arr, Obj } t = Null;
    std::string s;
    double d = 0;
    std::vector<J> a;
    std::vector<std::pair<std::string, J>> o;
    const J* get(const char* k) const {
        for (const auto& kv : o)
            if (kv.first == k) return &kv.second;
        return nullptr;
    }
    std::string str(const char* k, size_t maxLen) const {
        const J* v = get(k);
        if (!v || v->t != Str) return "";
        std::string r = v->s.substr(0, maxLen);
        for (char& c : r)
            if (uint8_t(c) < 0x20) c = ' ';
        return r;
    }
};
struct Reader {
    const char* p;
    const char* e;
    int depth = 0;
    bool ok = true;
    void skip() {
        while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) ++p;
    }
    bool lit(const char* w) {
        const size_t n = strlen(w);
        if (size_t(e - p) < n || strncmp(p, w, n) != 0) return ok = false;
        p += n;
        return true;
    }
    bool string(std::string& out) {
        if (p >= e || *p != '"') return ok = false;
        for (++p; p < e; ++p) {
            char c = *p;
            if (c == '"') { ++p; return true; }
            if (c != '\\') { out += c; continue; }
            if (++p >= e) break;
            c = *p;
            switch (c) {
            case 'n': case 'r': case 't': case 'b': case 'f': out += ' '; break;
            case 'u': {
                if (e - p < 5) return ok = false;
                unsigned v = unsigned(strtoul(std::string(p + 1, 4).c_str(), nullptr, 16));
                p += 4;
                if (v >= 0xD800 && v < 0xE000) v = '?';  // a surrogate pair half: shown as ?
                if (v < 0x80) out += char(v);
                else if (v < 0x800) { out += char(0xC0 | (v >> 6)); out += char(0x80 | (v & 0x3F)); }
                else { out += char(0xE0 | (v >> 12)); out += char(0x80 | ((v >> 6) & 0x3F)); out += char(0x80 | (v & 0x3F)); }
                break;
            }
            default: out += c; break;
            }
        }
        return ok = false;
    }
    J value() {
        J v;
        skip();
        if (!ok || p >= e || ++depth > 32) { ok = false; return v; }
        if (*p == '{') {
            v.t = J::Obj;
            ++p;
            skip();
            if (p < e && *p == '}') ++p;
            else
                while (ok) {
                    skip();
                    std::string k;
                    if (!string(k)) break;
                    skip();
                    if (p >= e || *p != ':') { ok = false; break; }
                    ++p;
                    J x = value();
                    v.o.emplace_back(std::move(k), std::move(x));
                    skip();
                    if (p < e && *p == ',') { ++p; continue; }
                    if (p < e && *p == '}') { ++p; break; }
                    ok = false;
                }
        } else if (*p == '[') {
            v.t = J::Arr;
            ++p;
            skip();
            if (p < e && *p == ']') ++p;
            else
                while (ok) {
                    v.a.push_back(value());
                    skip();
                    if (p < e && *p == ',') { ++p; continue; }
                    if (p < e && *p == ']') { ++p; break; }
                    ok = false;
                }
        } else if (*p == '"') {
            v.t = J::Str;
            string(v.s);
        } else if (*p == 't') { v.t = J::Bool; v.d = 1; lit("true"); }
        else if (*p == 'f') { v.t = J::Bool; lit("false"); }
        else if (*p == 'n') lit("null");
        else {
            char* end = nullptr;
            v.t = J::Num;
            v.d = strtod(p, &end);
            if (!end || end == p || end > e) ok = false;
            else p = end;
        }
        --depth;
        return v;
    }
};

bool goodId(const std::string& id) {
    if (id.size() < 2 || id.size() > 40 || !(islower(uint8_t(id[0])) || isdigit(uint8_t(id[0])))) return false;
    for (char c : id)
        if (!(islower(uint8_t(c)) || isdigit(uint8_t(c)) || c == '-')) return false;
    return true;
}
bool goodFile(const std::string& f) {
    if (f == "pack.json") return true;
    if (f.size() < 5 || f.size() > 68 || !(hasExt(f, ".lua") || isSound(f)) || f[0] == '.' || f[0] == '-') return false;
    for (char c : f)
        if (!(isalnum(uint8_t(c)) || c == '_' || c == '.' || c == '-')) return false;
    return true;
}
bool goodSha(const std::string& s) {
    if (s.size() != 64) return false;
    for (char c : s)
        if (!isxdigit(uint8_t(c))) return false;
    return true;
}

// index.json -> packs; anything malformed is left out
std::vector<Pack> parseIndex(const std::string& body, std::string& err) {
    std::vector<Pack> out;
    Reader r{body.data(), body.data() + body.size()};
    const J root = r.value();
    const J* packs = root.get("packs");
    if (!r.ok || root.t != J::Obj || !packs || packs->t != J::Arr) {
        err = "the pack list couldn't be read";
        return out;
    }
    for (const J& pj : packs->a) {
        if (pj.t != J::Obj) continue;
        Pack pk;
        pk.id = pj.str("id", 40);
        if (!goodId(pk.id)) continue;
        pk.name = pj.str("name", 48);
        pk.author = pj.str("author", 48);
        pk.description = pj.str("description", 400);
        pk.version = pj.str("version", 16);
        pk.link = pj.str("link", 200);
        pk.updated = pj.str("updated", 10);
        if (pk.name.empty()) pk.name = pk.id;
        bool bad = false, hasJson = false;
        size_t total = 0;
        if (const J* fs = pj.get("files"); fs && fs->t == J::Arr)
            for (const J& fj : fs->a) {
                File f;
                f.path = fj.str("path", 80);
                f.sha = fj.str("sha256", 64);
                const J* sz = fj.get("size");
                const size_t cap = maxSize(f.path);
                f.size = sz && sz->t == J::Num && sz->d >= 0 && sz->d <= double(cap) ? size_t(sz->d) : cap + 1;
                if (!goodFile(f.path) || !goodSha(f.sha) || f.size > cap) bad = true;
                hasJson = hasJson || f.path == "pack.json";
                total += f.size;
                pk.files.push_back(f);
            }
        if (bad || !hasJson || pk.files.size() < 2 || pk.files.size() > kMaxFiles || total > kMaxPack) continue;
        if (const J* fx = pj.get("effects"); fx && fx->t == J::Arr)
            for (const J& ej : fx->a) {
                Fx e;
                e.name = ej.str("name", 64);
                e.type = ej.str("type", 12);
                e.category = ej.str("category", 32);
                e.desc = ej.str("desc", 300);
                if (!e.name.empty()) pk.fx.push_back(e);
            }
        out.push_back(std::move(pk));
    }
    return out;
}

// ---- downloads (on their own thread, via libcurl) ----
struct CurlWriteCtx {
    std::string* out;
    size_t maxBytes;
    bool overflow;
};
size_t curlWriteCb(char* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* ctx = static_cast<CurlWriteCtx*>(userdata);
    const size_t n = size * nmemb;
    if (ctx->out->size() + n > ctx->maxBytes) {
        ctx->overflow = true;
        return 0;
    }
    ctx->out->append(ptr, n);
    return n;
}
int curlAbortCb(void*, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    return g_chatStop.load(std::memory_order_acquire) ? 1 : 0;
}
bool httpGetFrom(const wchar_t* host, const std::string& path, size_t maxBytes, std::string& out, std::string& err) {
    out.clear();
    const std::string url = "https://" + wideToUtf8(host) + path;
    if (maxBytes <= (16u << 20)) {
        uint32_t status = 0;
        char* hostBody = nullptr;
        size_t hostLen = 0;
        const int hrc = vh_host_http_get(url.c_str(), "User-Agent: ChaosVI/1\r\n", 20000u, uint64_t(maxBytes), &status, &hostBody, &hostLen);
        if (hrc != -38 /* -ENOSYS */) {
            if (hostBody) {
                if (hrc == 0 && status == 200) out.assign(hostBody, hostLen);
                free(hostBody);
            }
            if (hrc == -75 /* -EOVERFLOW */) { err = "a file was bigger than the list says"; return false; }
            if (hrc != 0) { err = std::string("couldn't reach GitHub (") + strerror(-hrc) + ")"; return false; }
            if (status != 200) { err = status == 404 ? "not found" : "GitHub answered " + std::to_string(status); return false; }
            return true;
        }
    }

    if (!g_fallbackGithubProxy.exchange(true)) syncBridgeConfig();
    CURL* curl = curl_easy_init();
    if (!curl) { err = "libcurl couldn't start a download"; return false; }
    CurlWriteCtx ctx{&out, maxBytes, false};
    applyBridgeProxy(curl);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "ChaosVI/1");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 20L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, curlAbortCb);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWriteCb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);
    const CURLcode rc = curl_easy_perform(curl);
    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(curl);
    if (ctx.overflow) { err = "a file was bigger than the list says"; return false; }
    if (rc != CURLE_OK) { err = std::string("couldn't reach GitHub (") + curl_easy_strerror(rc) + ")"; return false; }
    if (code != 200) { err = code == 404 ? "not found" : "GitHub answered " + std::to_string(code); return false; }
    return true;
}
bool httpGet(const std::string& path, size_t maxBytes, std::string& out, std::string& err) {
    return httpGetFrom(kHost, path, maxBytes, out, err);
}
std::string sha256(const std::string& d) {
    static constexpr uint32_t K[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t H[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    auto rotr = [](uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); };
    std::vector<uint8_t> msg(d.begin(), d.end());
    uint64_t bitLen = uint64_t(msg.size()) * 8;
    msg.push_back(0x80);
    while ((msg.size() % 64) != 56) msg.push_back(0);
    for (int i = 7; i >= 0; --i) msg.push_back(uint8_t((bitLen >> (i * 8)) & 0xFF));
    for (size_t off = 0; off < msg.size(); off += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = (uint32_t(msg[off + i*4]) << 24) | (uint32_t(msg[off + i*4 + 1]) << 16) |
                   (uint32_t(msg[off + i*4 + 2]) << 8) | uint32_t(msg[off + i*4 + 3]);
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = rotr(w[i-15], 7) ^ rotr(w[i-15], 18) ^ (w[i-15] >> 3);
            uint32_t s1 = rotr(w[i-2], 17) ^ rotr(w[i-2], 19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint32_t a=H[0],b=H[1],c=H[2],e0=H[3],e=H[4],f=H[5],g=H[6],h=H[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t t1 = h + S1 + ch + K[i] + w[i];
            uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + maj;
            h=g; g=f; f=e; e=e0+t1; e0=c; c=b; b=a; a=t1+t2;
        }
        H[0]+=a; H[1]+=b; H[2]+=c; H[3]+=e0; H[4]+=e; H[5]+=f; H[6]+=g; H[7]+=h;
    }
    std::string hex;
    char buf[9];
    for (int i = 0; i < 8; ++i) { snprintf(buf, sizeof buf, "%08x", H[i]); hex += buf; }
    return hex;
}
std::wstring widen(const std::string& s) { return std::wstring(s.begin(), s.end()); }  // ids and file names: ASCII
bool clearFolder(const std::wstring& dir) {
    std::error_code ec;
    std::filesystem::remove_all(normPathW(dir), ec);
    return !std::filesystem::exists(normPathW(dir), ec);
}
bool writeFile(const std::wstring& path, const std::string& data) {
    FILE* fp = _wfopen(path.c_str(), L"wb");
    if (!fp) return false;
    const bool ok = fwrite(data.data(), 1, data.size(), fp) == data.size();
    return fclose(fp) == 0 && ok;
}

// what a job hands back to the UI fiber
std::mutex g_mx;
struct Result {
    bool ready = false;
    int kind = 0;  // 1: the list, 2: an install, 3: the update check
    bool ok = false;
    std::string body, err, id;
} g_res;
std::atomic<bool> g_busy{false};
struct Job {
    int kind = 0;
    Pack pack;
    std::wstring root;  // mods/ChaosVI/effects/
};
void jobMain(Job* job) {
    Result r;
    r.kind = job->kind;
    r.id = job->pack.id;
    if (job->kind == 1) {
        r.ok = httpGet(std::string(kRepo) + "index.json", kMaxIndex, r.body, r.err);
    } else if (job->kind == 3) {
        r.ok = httpGetFrom(L"api.github.com", "/repos/MeltedHugo/ChaosVI-Linux/releases/latest", 1u << 20, r.body, r.err);
    } else {
        const Pack& pk = job->pack;
        const std::wstring tmp = job->root + L".download-" + widen(pk.id), dest = job->root + widen(pk.id);
        clearFolder(tmp);
        r.ok = createDirW(tmp);
        if (!r.ok) r.err = "couldn't make a folder in ChaosVI/effects";
        std::string data;
        for (const File& f : pk.files) {
            if (!r.ok) break;
            if (!httpGet(std::string(kRepo) + "packs/" + pk.id + "/" + f.path, f.size, data, r.err)) { r.ok = false; r.err = f.path + ": " + r.err; break; }
            if (data.size() != f.size || sha256(data) != f.sha) { r.ok = false; r.err = f.path + " didn't match the list (try Refresh)"; break; }
            if (!writeFile(tmp + L"/" + widen(f.path), data)) { r.ok = false; r.err = "couldn't save " + f.path; break; }
        }
        if (r.ok) r.ok = writeFile(tmp + L"/.workshop", "version=" + pk.version + "\n");
        if (r.ok && pathExistsW(dest)) {
            if (!pathExistsW(dest + L"/.workshop")) { r.ok = false; r.err = "a folder of that name that isn't from the Workshop is in the way"; }
            else if (!clearFolder(dest)) { r.ok = false; r.err = "the old version couldn't be removed"; }
        }
        if (r.ok) {
            std::error_code ec;
            std::filesystem::rename(normPathW(tmp), normPathW(dest), ec);
            if (ec) { r.ok = false; r.err = "couldn't move the pack into place (" + ec.message() + ")"; }
        }
        if (!r.ok) clearFolder(tmp);
    }
    delete job;
    {
        std::lock_guard<std::mutex> lk(g_mx);
        g_res = std::move(r);
        g_res.ready = true;
    }
    g_busy = false;
}
std::mutex g_jobThrMx;
std::thread g_jobThread;

bool start(Job* job) {
    std::lock_guard<std::mutex> lk(g_jobThrMx);
    if (g_chatStop.load(std::memory_order_acquire)) {
        delete job;
        return false;
    }
    if (g_busy.exchange(true)) {
        delete job;
        return false;
    }
    if (g_jobThread.joinable()) g_jobThread.join();
    g_jobThread = std::thread([job]() { jobMain(job); });
    return true;
}

void shutdown() {
    std::thread th;
    {
        std::lock_guard<std::mutex> lk(g_jobThrMx);
        th = std::move(g_jobThread);
    }
    if (th.joinable()) th.join();
}

// ---- the pages ----
std::vector<Pack> g_packs;
bool g_loaded = false;          // a list came in this session
double g_fetchedAt = -1e9;
std::string g_status = "Not loaded yet";
KeroMenu g_root = 0;
std::map<std::string, KeroMenu> g_pages;  // pack id -> its page (made once, refilled)
std::vector<std::string> g_text;          // what the info rows show on their right
std::wstring root() { return menu::dataDir() + L"ChaosVI/effects/"; }

void KEROSENE_CALL onText(void* u, char* out, uint32_t n) {
    const size_t k = size_t(reinterpret_cast<intptr_t>(u));
    snprintf(out, n, "%s", k < g_text.size() ? g_text[k].c_str() : "");
}
void KEROSENE_CALL onStatus(void*, char* out, uint32_t n) { snprintf(out, n, "%s", g_busy ? "Working..." : g_status.c_str()); }
void* text(const std::string& s) {
    g_text.push_back(s);
    return reinterpret_cast<void*>(intptr_t(g_text.size() - 1));
}

// where a pack stands in this game: 0 not installed, 1 installed (this version), 2 installed (older or other version),
// 3 a folder of its name that isn't from the Workshop, 4 the same pack name already in by hand (folder in `where`)
int state(const Pack& pk, std::string& have, std::string& where) {
    const std::wstring dir = root() + widen(pk.id);
    if (pathExistsW(dir)) {
        FILE* fp = _wfopen((dir + L"/.workshop").c_str(), L"rb");
        if (!fp) return 3;
        char line[64] = "";
        fgets(line, sizeof line, fp);
        fclose(fp);
        have = line;
        if (have.compare(0, 8, "version=") == 0) have.erase(0, 8);
        while (!have.empty() && (have.back() == '\n' || have.back() == '\r' || have.back() == ' ')) have.pop_back();
        return have == pk.version ? 1 : 2;
    }
    for (const PackInfo& pi : g_packInfo)
        if (pi.folder != pk.id && _stricmp(pi.raw.c_str(), pk.name.c_str()) == 0) {
            where = pi.folder;
            return 4;
        }
    return 0;
}
const Pack* packAt(void* u) {
    const size_t k = size_t(reinterpret_cast<intptr_t>(u));
    return k < g_packs.size() ? &g_packs[k] : nullptr;
}
void build();
void KEROSENE_CALL onInstall(void* u) {
    const Pack* pk = packAt(u);
    if (!pk || g_busy) return;
    Job* job = new Job;
    job->kind = 2;
    job->pack = *pk;
    job->root = root();
    if (start(job)) {
        g_status = "Installing " + pk->name + "...";
        logLine(("chaos: workshop: installing " + pk->id + " v" + pk->version).c_str());
    }
}
void KEROSENE_CALL onRemove(void* u) {
    const Pack* pk = packAt(u);
    if (!pk || g_busy) return;
    const std::wstring dir = root() + widen(pk->id);
    if (!pathExistsW(dir + L"/.workshop")) return;  // never a hand-made pack
    if (clearFolder(dir)) {
        g_status = pk->name + " removed";
        notify(("Chaos VI Workshop: removed " + pk->name).c_str());
        logLine(("chaos: workshop: removed " + pk->id).c_str());
        onReloadEffects(nullptr);
    } else {
        g_status = "Couldn't remove " + pk->name;
        logLine(("chaos: workshop: couldn't remove " + pk->id).c_str());
    }
    build();
}
void fetch() {
    Job* job = new Job;
    job->kind = 1;
    if (start(job)) g_status = "Loading the pack list...";
}
void KEROSENE_CALL onRefresh(void*) {
    if (!g_busy) fetch();
}
// The main menu's Workshop row: the page, and the list fetched if there's none yet (or it's 10 minutes old)
void KEROSENE_CALL onOpen(void*) {
    if (!g_busy && (!g_loaded || g_now - g_fetchedAt > 600.0)) fetch();
    menu::pushPage(g_root);
}

std::string typeWord(const std::string& t) {
    if (t == "instant") return "Instant";
    if (t == "short") return "Short";
    if (t == "long") return "Long";
    if (t == "meta") return "Meta";
    return t;
}
// both pages filled from g_packs and what's on disk now
void build() {
    if (!g_root) return;
    g_text.clear();
    menu::pageReset(g_root);
    menu::add_info(g_root, "Status", "The Chaos VI Workshop: Lua effect packs people made and shared (github.com/Ghostdudes/Chaos-VI-Workshop). "
        "Lua packs can't read or write files, go online or run programs.", onStatus, nullptr);
    menu::add_action(g_root, "Refresh", "Download the pack list again.", onRefresh, nullptr);
    if (!g_packs.empty()) menu::add_header_note(g_root, "Packs", "");
    for (size_t k = 0; k < g_packs.size(); ++k) {
        const Pack& pk = g_packs[k];
        std::string have, where;
        const int st = state(pk, have, where);
        KeroMenu& pg = g_pages[pk.id];
        if (!pg) pg = menu::menu_create(("Workshop: " + pk.name).c_str());
        menu::pageReset(pg);
        const std::string hint = st == 1 ? "Installed" : st == 2 ? "Update" : st == 4 ? "In your game" : "v" + pk.version;
        const std::string about = "by " + pk.author + ". " + pk.description + " (" + std::to_string(pk.fx.size()) +
                                  (pk.fx.size() == 1 ? " effect)" : " effects)");
        menu::add_link_hint(g_root, pk.name.c_str(), about.c_str(), pg, hint.c_str());

        // the pack's own page
        menu::add_info(pg, ("by " + pk.author).c_str(), pk.description.c_str(), onText, text("v" + pk.version));
        menu::add_info(pg, "Updated", ("More from the author: " + pk.link).c_str(), onText, text(pk.updated));
        const std::string inGame = st == 1 ? "Installed" : st == 2 ? "v" + have + " installed" : st == 3 ? "Folder in the way" : st == 4 ? "Installed by hand" : "Not installed";
        const std::string inDesc = st == 3 ? "mods\\ChaosVI\\effects\\" + pk.id + " is there but wasn't installed by the Workshop, so it's left alone. Move or "
                                             "rename it to install this pack."
                                 : st == 4 ? "A pack with this name is already in mods\\ChaosVI\\effects\\" + where + ". Its effects would clash with these, "
                                             "so remove that folder first to install it from here."
                                 : "Packs install to mods\\ChaosVI\\effects\\" + pk.id + ".";
        menu::add_info(pg, "In Your Game", inDesc.c_str(), onText, text(inGame));
        void* idx = reinterpret_cast<void*>(intptr_t(k));
        if (st == 0)
            menu::add_action(pg, "Install", "Download the pack, check every file against the list, and load it (running effects stop).", onInstall, idx);
        else if (st == 2)
            menu::add_action(pg, ("Update to v" + pk.version).c_str(), "Replace the installed version with this one, then load it (running effects stop).", onInstall, idx);
        if (st == 1 || st == 2)
            menu::add_action(pg, "Remove", "Delete this pack's folder and unload its effects (running effects stop). Your weights for it are kept.", onRemove, idx);
        menu::add_header_note(pg, ("Effects (" + std::to_string(pk.fx.size()) + ")").c_str(), "Type");
        for (const Fx& e : pk.fx) {
            const std::string d = (e.desc.empty() ? std::string("No description.") : e.desc) + (e.category.empty() ? "" : "  (" + e.category + ")");
            menu::add_info(pg, e.name.c_str(), d.c_str(), onText, text(typeWord(e.type)));
        }
    }
}
// ---- Check for Updates (Developer Options) ----
std::string g_latest = "Not checked";
void KEROSENE_CALL onLatest(void*, char* out, uint32_t n) { snprintf(out, n, "%s", g_latest.c_str()); }
// "v0.13.10" > "0.13.9": numbers compared part by part
int compareVersions(std::string a, std::string b) {
    if (!a.empty() && (a[0] == 'v' || a[0] == 'V')) a.erase(0, 1);
    if (!b.empty() && (b[0] == 'v' || b[0] == 'V')) b.erase(0, 1);
    const char *p = a.c_str(), *q = b.c_str();
    for (int i = 0; i < 4; ++i) {
        const long x = strtol(p, const_cast<char**>(&p), 10), y = strtol(q, const_cast<char**>(&q), 10);
        if (x != y) return x < y ? -1 : 1;
        if (*p == '.') ++p;
        if (*q == '.') ++q;
    }
    return 0;
}
void KEROSENE_CALL onCheckUpdates(void*) {
    if (g_busy) {
        g_latest = "Busy, try again";
        return;
    }
    Job* job = new Job;
    job->kind = 3;
    if (start(job)) g_latest = "Checking...";
}
void updateResult(const Result& r) {
    if (!r.ok) {
        g_latest = r.err == "not found" ? "No releases yet" : "Couldn't check";
        logLine(("chaos: update check: " + r.err).c_str());
        notify(("Chaos VI: couldn't check for updates (" + r.err + ")").c_str());
        return;
    }
    Reader rd{r.body.data(), r.body.data() + r.body.size()};
    const J root = rd.value();
    const std::string tag = rd.ok ? root.str("tag_name", 24) : "";
    if (tag.empty()) {
        g_latest = "Couldn't check";
        logLine("chaos: update check: the answer had no version");
        return;
    }
    const std::string v = tag[0] == 'v' || tag[0] == 'V' ? tag.substr(1) : tag;
    const int c = compareVersions(v, kVersion);
    g_latest = c > 0 ? v + " is out" : v + " (up to date)";
    notify(c > 0 ? ("Chaos VI " + v + " is out (you have " + kVersion + "): github.com/MeltedHugo/ChaosVI-Linux/releases").c_str()
                 : ("Chaos VI is up to date (" + std::string(kVersion) + ")").c_str());
    logLine(("chaos: update check: latest release " + tag + ", running " + kVersion).c_str());
}
// the UI fiber: a finished job's result taken in
void tick() {
    Result r;
    {
        std::lock_guard<std::mutex> lk(g_mx);
        if (!g_res.ready) return;
        r = std::move(g_res);
        g_res = Result();
    }
    if (r.kind == 3) {
        updateResult(r);
        return;
    }
    if (r.kind == 1) {
        if (!r.ok) {
            g_status = "Couldn't load: " + r.err;
            logLine(("chaos: workshop: list: " + r.err).c_str());
        } else {
            std::string err;
            std::vector<Pack> packs = parseIndex(r.body, err);
            if (!err.empty()) {
                g_status = "Couldn't load: " + err;
                logLine(("chaos: workshop: list: " + err).c_str());
            } else {
                g_packs = std::move(packs);
                g_loaded = true;
                g_fetchedAt = g_now;
                g_status = std::to_string(g_packs.size()) + (g_packs.size() == 1 ? " pack" : " packs");
                char m[96];
                snprintf(m, sizeof m, "chaos: workshop: list: %zu packs", g_packs.size());
                logLine(m);
            }
        }
    } else {
        const Pack* pk = nullptr;
        for (const Pack& p : g_packs)
            if (p.id == r.id) pk = &p;
        const std::string name = pk ? pk->name : r.id;
        if (r.ok) {
            g_status = name + " installed";
            notify(("Chaos VI Workshop: installed " + name).c_str());
            logLine(("chaos: workshop: installed " + r.id).c_str());
            onReloadEffects(nullptr);
        } else {
            g_status = "Install failed: " + r.err;
            notify(("Chaos VI Workshop: " + name + " didn't install: " + r.err).c_str());
            logLine(("chaos: workshop: install " + r.id + " failed: " + r.err).c_str());
        }
    }
    build();
}
void setup(KeroMenu mainPage) {
    g_root = menu::menu_create("Chaos VI Workshop");
    menu::add_action(mainPage, "Workshop", "Browse, install and update Lua effect packs people made and shared. Opening it downloads the "
        "pack list from GitHub.", onOpen, nullptr);
    build();
}
}  // namespace ws
