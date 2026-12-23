// Owncast chat voting client for Chaos VI (via host CONNECT proxy on PengVIn).
// Included inside chaos_vi.cpp's anonymous namespace after workshop.inc (uses ws::J / ws::Reader).

std::string ocUrlEncode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size() * 3);
    for (unsigned char c : s) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
            c == '~') {
            out += char(c);
        } else {
            out += '%';
            out += hex[(c >> 4) & 0xF];
            out += hex[c & 0xF];
        }
    }
    return out;
}

std::string ocStripHtml(const std::string& html) {
    std::string out;
    out.reserve(html.size());
    bool inTag = false;
    for (size_t i = 0; i < html.size(); ++i) {
        const char c = html[i];
        if (c == '<') {
            inTag = true;
            continue;
        }
        if (c == '>') {
            inTag = false;
            out += ' ';
            continue;
        }
        if (inTag) continue;
        if (c == '&') {
            if (html.compare(i, 6, "&nbsp;") == 0) { out += ' '; i += 5; continue; }
            if (html.compare(i, 5, "&amp;") == 0) { out += '&'; i += 4; continue; }
            if (html.compare(i, 4, "&lt;") == 0) { out += '<'; i += 3; continue; }
            if (html.compare(i, 4, "&gt;") == 0) { out += '>'; i += 3; continue; }
            if (html.compare(i, 6, "&quot;") == 0) { out += '"'; i += 5; continue; }
            if (html.compare(i, 5, "&#39;") == 0) { out += '\''; i += 4; continue; }
        }
        out += c;
    }
    return out;
}

void ocProcessMsg(const ws::J& msg) {
    if (msg.t != ws::J::Obj) return;
    if (const ws::J* ev = msg.get("eventData"); ev && ev->t == ws::J::Obj) {
        ocProcessMsg(*ev);
        return;
    }
    const std::string type = msg.str("type", 24);
    if (!type.empty() && type != "CHAT") return;
    if (const ws::J* vis = msg.get("visible"); vis && vis->t == ws::J::Bool && vis->d == 0.0) return;

    std::string text = msg.str("rawBody", 512);
    if (text.empty()) text = ocStripHtml(msg.str("body", 1024));
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' || text.back() == '\n'))
        text.pop_back();
    size_t i = 0;
    while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\r' || text[i] == '\n' || text[i] == '#')) ++i;
    if (text.size() - i != 1 || text[i] < '1' || text[i] > '8') return;

    std::string uid;
    if (const ws::J* u = msg.get("user"); u && u->t == ws::J::Obj) {
        uid = u->str("id", 64);
        if (uid.empty()) uid = u->str("displayName", 64);
    }
    if (uid.empty()) uid = msg.str("userId", 64);
    if (uid.empty()) return;

    std::lock_guard<std::mutex> lock(g_chatMx);
    if (g_chatIn.size() < 5000) g_chatIn.emplace_back("oc:" + uid, text[i] - '0');
}

bool ocHttpJson(const std::string& url, const char* method, const std::string& body, const std::string& bearer, long& httpCode,
                std::string& out) {
    out.clear();
    httpCode = 0;
    CURL* curl = curl_easy_init();
    if (!curl) return false;
    ws::CurlWriteCtx ctx{&out, 1u << 20, false};
    applyBridgeProxy(curl);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "ChaosVI/1");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, ws::curlWriteCb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);

    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Accept: application/json");
    if (!bearer.empty()) {
        const std::string auth = "Authorization: Bearer " + bearer;
        headers = curl_slist_append(headers, auth.c_str());
    }
    if (strcmp(method, "POST") == 0) {
        headers = curl_slist_append(headers, "Content-Type: application/json");
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, long(body.size()));
    }
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

    const CURLcode rc = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return rc == CURLE_OK && !ctx.overflow;
}

std::string ocWsUrl(const std::string& baseUrl, const std::string& token) {
    std::string u = baseUrl;
    if (u.rfind("https://", 0) == 0) u.replace(0, 8, "wss://");
    else if (u.rfind("http://", 0) == 0) u.replace(0, 7, "ws://");
    return u + "/ws?accessToken=" + ocUrlEncode(token);
}

void owncastSession() {
    std::string baseUrl, token;
    {
        std::lock_guard<std::mutex> lock(g_chatMx);
        baseUrl = g_owncastUrl;
        token = g_owncastToken;
    }
    const int gen = g_owncastGen;
    auto keepGoing = [&] { return chatAlive() && g_owncastWanted && gen == g_owncastGen; };
    g_owncastState = 1;

    // Mode 1: Access Token configured -> poll Owncast's official Integration REST API (/api/integrations/chat).
    if (!token.empty()) {
        std::unordered_set<std::string> seen;
        std::deque<std::string> seenOrder;
        bool seeded = false;
        const std::string apiUrl = baseUrl + "/api/integrations/chat";
        while (keepGoing()) {
            long code = 0;
            std::string body;
            if (!ocHttpJson(apiUrl, "GET", "", token, code, body)) {
                g_owncastState = keepGoing() ? 3 : 0;
                return;
            }
            if (code == 401 || code == 403) {
                g_owncastState = keepGoing() ? 4 : 0;
                return;
            }
            if (code != 200) {
                g_owncastState = keepGoing() ? 3 : 0;
                return;
            }
            ws::Reader r{body.data(), body.data() + body.size()};
            const ws::J root = r.value();
            if (!r.ok || root.t != ws::J::Arr) {
                g_owncastState = keepGoing() ? 3 : 0;
                return;
            }
            g_owncastState = 2;
            for (const ws::J& msg : root.a) {
                if (msg.t != ws::J::Obj) continue;
                const std::string id = msg.str("id", 64);
                if (id.empty()) continue;
                if (seen.count(id)) continue;
                seen.insert(id);
                seenOrder.push_back(id);
                if (seenOrder.size() > 2000) {
                    seen.erase(seenOrder.front());
                    seenOrder.pop_front();
                }
                if (seeded) ocProcessMsg(msg);
            }
            seeded = true;
            const int waitMs = g_optCount > 0 ? 750 : 1500;
            for (int t = 0; t < waitMs && keepGoing(); t += 150) Sleep(150);
        }
        g_owncastState = 0;
        return;
    }

    // Mode 2: No Access Token -> register anonymous chat client & connect over WebSocket (/ws?accessToken=...).
    long regCode = 0;
    std::string regBody;
    if (!ocHttpJson(baseUrl + "/api/chat/register", "POST", "{\"displayName\":\"ChaosVI\"}", "", regCode, regBody)) {
        g_owncastState = keepGoing() ? 3 : 0;
        return;
    }
    if (regCode == 401 || regCode == 403) {
        g_owncastState = keepGoing() ? 4 : 0;
        return;
    }
    if (regCode < 200 || regCode >= 300) {
        g_owncastState = keepGoing() ? 3 : 0;
        return;
    }
    ws::Reader rr{regBody.data(), regBody.data() + regBody.size()};
    const ws::J regJson = rr.value();
    const std::string wsToken = (rr.ok && regJson.t == ws::J::Obj) ? regJson.str("accessToken", 512) : "";
    if (wsToken.empty()) {
        g_owncastState = keepGoing() ? 4 : 0;
        return;
    }

    CURL* curl = curl_easy_init();
    if (!curl) {
        g_owncastState = keepGoing() ? 3 : 0;
        return;
    }
    const std::string wsUrl = ocWsUrl(baseUrl, wsToken);
    applyBridgeProxy(curl);
    curl_easy_setopt(curl, CURLOPT_URL, wsUrl.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "ChaosVI/1");
    curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECT_ONLY, 2L);

    if (curl_easy_perform(curl) != CURLE_OK) {
        curl_easy_cleanup(curl);
        g_owncastState = keepGoing() ? 3 : 0;
        return;
    }

    g_owncastState = 2;
    std::string msgBuf;
    char chunk[4096];
    std::unordered_set<std::string> seen;
    std::deque<std::string> seenOrder;

    while (keepGoing()) {
        size_t nread = 0;
        const struct curl_ws_frame* meta = nullptr;
        const CURLcode rc = curl_ws_recv(curl, chunk, sizeof chunk, &nread, &meta);
        if (rc == CURLE_AGAIN) {
            curl_socket_t sock = CURL_SOCKET_BAD;
            curl_easy_getinfo(curl, CURLINFO_ACTIVESOCKET, &sock);
            if (sock != CURL_SOCKET_BAD) {
                fd_set r;
                FD_ZERO(&r);
                FD_SET(sock, &r);
                timeval tv{0, 250000};
                if (select(int(sock) + 1, &r, nullptr, nullptr, &tv) < 0 && errno != EINTR) break;
            } else {
                Sleep(100);
            }
            continue;
        }
        if (rc != CURLE_OK) break;
        if (!meta) continue;
        if (meta->flags & CURLWS_CLOSE) break;
        if (meta->flags & (CURLWS_TEXT | CURLWS_CONT)) {
            if (msgBuf.size() + nread <= 65536) msgBuf.append(chunk, nread);
            if (meta->bytesleft == 0 && !(meta->flags & CURLWS_CONT)) {
                ws::Reader mr{msgBuf.data(), msgBuf.data() + msgBuf.size()};
                const ws::J mj = mr.value();
                msgBuf.clear();
                if (mr.ok && mj.t == ws::J::Obj) {
                    const std::string id = mj.str("id", 64);
                    if (id.empty() || !seen.count(id)) {
                        if (!id.empty()) {
                            seen.insert(id);
                            seenOrder.push_back(id);
                            if (seenOrder.size() > 2000) {
                                seen.erase(seenOrder.front());
                                seenOrder.pop_front();
                            }
                        }
                        ocProcessMsg(mj);
                    }
                }
            }
        }
    }

    curl_easy_cleanup(curl);
    g_owncastState = keepGoing() ? 3 : 0;
}

void owncastThread() {
    while (chatAlive()) {
        if (!g_owncastWanted) {
            g_owncastState = 0;
            Sleep(250);
            continue;
        }
        const int gen = g_owncastGen;
        owncastSession();
        for (int i = 0; i < 20 && (g_owncastState == 3 || g_owncastState == 4) && chatAlive() && gen == g_owncastGen; ++i)
            Sleep(250);
    }
    g_owncastState = 0;
    g_owncastRunning = false;
}

void KEROSENE_CALL onOwncast(void*, int32_t v) {
    g_owncastOn = v != 0;
    voteCancel();
    updateChatWanted();
}

void KEROSENE_CALL onOwncastUrl(void*, const char* text) {
    std::string in = text ? text : "";
    while (!in.empty() && (in.front() == ' ' || in.front() == '\t')) in.erase(in.begin());
    while (!in.empty() && (in.back() == ' ' || in.back() == '\t' || in.back() == '/')) in.pop_back();
    std::string clean;
    for (char c : in) {
        if (uint8_t(c) >= 33 && uint8_t(c) < 127 && c != '"' && c != '\\') clean += c;
        if (clean.size() >= 240) break;
    }
    if (!clean.empty()) {
        auto startsWithCI = [&](const char* pfx) {
            const size_t n = strlen(pfx);
            return clean.size() >= n && _strnicmp(clean.c_str(), pfx, n) == 0;
        };
        if (startsWithCI("https://")) clean.replace(0, 8, "https://");
        else if (startsWithCI("http://")) clean.replace(0, 7, "http://");
        else clean = "https://" + clean;
        while (!clean.empty() && clean.back() == '/') clean.pop_back();
    }
    {
        std::lock_guard<std::mutex> lock(g_chatMx);
        g_owncastUrl = clean;
    }
    ++g_owncastGen;
    updateChatWanted();
    if (g_owncastUrlItem) menu::item_set_text(g_owncastUrlItem, clean.c_str());
}

void KEROSENE_CALL onOwncastToken(void*, const char* text) {
    std::string in = text ? text : "";
    while (!in.empty() && (in.front() == ' ' || in.front() == '\t')) in.erase(in.begin());
    while (!in.empty() && (in.back() == ' ' || in.back() == '\t')) in.pop_back();
    std::string clean;
    for (char c : in) {
        if (uint8_t(c) >= 33 && uint8_t(c) < 127) clean += c;
        if (clean.size() >= 240) break;
    }
    {
        std::lock_guard<std::mutex> lock(g_chatMx);
        g_owncastToken = clean;
    }
    ++g_owncastGen;
    updateChatWanted();
    if (g_owncastTokenItem) menu::item_set_text(g_owncastTokenItem, clean.c_str());
}

void KEROSENE_CALL onOwncastStatus(void*, char* out, uint32_t cap) {
    std::string url, tok;
    {
        std::lock_guard<std::mutex> lock(g_chatMx);
        url = g_owncastUrl;
        tok = g_owncastToken;
    }
    if (!g_owncastOn) snprintf(out, cap, "off");
    else if (url.empty()) snprintf(out, cap, "set Owncast URL");
    else if (g_owncastState == 2)
        snprintf(out, cap, "connected (%s, %d votes)", tok.empty() ? "ws" : "api", int(g_votes.size()));
    else if (g_owncastState == 4) snprintf(out, cap, "needs access token");
    else if (g_owncastState == 3) snprintf(out, cap, "can't connect, retrying");
    else snprintf(out, cap, "connecting");
}
