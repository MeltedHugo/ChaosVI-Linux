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
    const bool isHttps = _strnicmp(url.c_str(), "https://", 8) == 0;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "ChaosVI/1");
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, isHttps ? "https" : "http,https");
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, isHttps ? "https" : "http,https");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, bearer.empty() ? 1L : 0L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 3L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, ws::curlAbortCb);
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

std::string ocWsPath(const std::string& baseUrl, const std::string& token, std::string& hostOut) {
    size_t pos = baseUrl.find("://");
    pos = (pos == std::string::npos) ? 0 : pos + 3;
    const size_t slash = baseUrl.find('/', pos);
    hostOut = (slash == std::string::npos) ? baseUrl.substr(pos) : baseUrl.substr(pos, slash - pos);
    std::string path = (slash == std::string::npos) ? "" : baseUrl.substr(slash);
    while (!path.empty() && path.back() == '/') path.pop_back();
    return path + "/ws?accessToken=" + ocUrlEncode(token);
}

bool ocCurlWaitSock(CURL* curl, bool waitWrite) {
    curl_socket_t sock = CURL_SOCKET_BAD;
    curl_easy_getinfo(curl, CURLINFO_ACTIVESOCKET, &sock);
    if (sock == CURL_SOCKET_BAD) {
        Sleep(50);
        return true;
    }
    pollfd pfd{int(sock), short(waitWrite ? POLLOUT : POLLIN), 0};
    const int r = poll(&pfd, 1, 250);
    return r >= 0 || errno == EINTR;
}

template <class KeepFn>
bool ocCurlSendAll(CURL* curl, const void* data, size_t len, KeepFn&& keepGoing) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    size_t sentTotal = 0;
    while (sentTotal < len && keepGoing()) {
        size_t n = 0;
        const CURLcode rc = curl_easy_send(curl, p + sentTotal, len - sentTotal, &n);
        if (rc == CURLE_AGAIN) {
            if (!ocCurlWaitSock(curl, true)) return false;
            continue;
        }
        if (rc != CURLE_OK || n == 0) return false;
        sentTotal += n;
    }
    return sentTotal == len;
}

template <class KeepFn>
int ocCurlRecvSome(CURL* curl, std::string& buf, KeepFn&& keepGoing, bool allowIdleBreak = false) {
    char tmp[4096];
    const uint64_t t0 = GetTickCount64();
    while (keepGoing()) {
        size_t n = 0;
        const CURLcode rc = curl_easy_recv(curl, tmp, sizeof tmp, &n);
        if (rc == CURLE_AGAIN) {
            if (allowIdleBreak && GetTickCount64() - t0 >= 45000ull) return 2;
            if (!ocCurlWaitSock(curl, false)) return -1;
            continue;
        }
        if (rc != CURLE_OK || n == 0) return -1;
        buf.append(tmp, n);
        return 1;
    }
    return 0;
}

template <class KeepFn>
bool ocWsSendPong(CURL* curl, const std::string& payload, KeepFn&& keepGoing) {
    if (payload.size() > 125) return true;
    uint8_t frame[131];
    frame[0] = 0x8A;
    frame[1] = uint8_t(0x80 | payload.size());
    const uint32_t t = GetTickCount();
    frame[2] = uint8_t(t & 0xFF);
    frame[3] = uint8_t((t >> 8) & 0xFF);
    frame[4] = uint8_t((t >> 16) & 0xFF);
    frame[5] = uint8_t((t >> 24) & 0xFF);
    for (size_t i = 0; i < payload.size(); ++i) frame[6 + i] = uint8_t(payload[i]) ^ frame[2 + (i & 3)];
    return ocCurlSendAll(curl, frame, 6 + payload.size(), keepGoing);
}

template <class KeepFn>
bool ocWsSendPing(CURL* curl, KeepFn&& keepGoing) {
    uint8_t frame[6];
    frame[0] = 0x89;
    frame[1] = 0x80;
    const uint32_t t = GetTickCount();
    frame[2] = uint8_t(t & 0xFF);
    frame[3] = uint8_t((t >> 8) & 0xFF);
    frame[4] = uint8_t((t >> 16) & 0xFF);
    frame[5] = uint8_t((t >> 24) & 0xFF);
    return ocCurlSendAll(curl, frame, sizeof frame, keepGoing);
}

void owncastSession() {
    syncBridgeConfig();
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
    std::string hostHeader;
    const std::string wsPath = ocWsPath(baseUrl, wsToken, hostHeader);
    const bool isHttps = _strnicmp(baseUrl.c_str(), "https://", 8) == 0;
    applyBridgeProxy(curl);
    curl_easy_setopt(curl, CURLOPT_URL, baseUrl.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "ChaosVI/1");
    curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, isHttps ? "https" : "http,https");
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 0L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, ws::curlAbortCb);
    curl_easy_setopt(curl, CURLOPT_CONNECT_ONLY, 1L);

    if (curl_easy_perform(curl) != CURLE_OK) {
        curl_easy_cleanup(curl);
        g_owncastState = keepGoing() ? 3 : 0;
        return;
    }

    uint8_t nonce[16];
    const uint32_t seed = GetTickCount();
    for (int i = 0; i < 16; ++i) nonce[i] = uint8_t((seed >> ((i & 3) * 8)) ^ (i * 37));
    const std::string wsKey = base64(nonce, sizeof nonce);
    const std::string upgradeReq = "GET " + wsPath + " HTTP/1.1\r\nHost: " + hostHeader +
                                   "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " + wsKey +
                                   "\r\nSec-WebSocket-Version: 13\r\nUser-Agent: ChaosVI/1\r\n\r\n";

    std::string rawBuf;
    bool upgraded = ocCurlSendAll(curl, upgradeReq.data(), upgradeReq.size(), keepGoing);
    while (upgraded && keepGoing()) {
        const size_t hdrEnd = rawBuf.find("\r\n\r\n");
        if (hdrEnd != std::string::npos) {
            const size_t lineEnd = rawBuf.find("\r\n");
            const std::string statusLine = rawBuf.substr(0, lineEnd);
            upgraded = statusLine.find(" 101 ") != std::string::npos;
            rawBuf.erase(0, hdrEnd + 4);
            break;
        }
        if (rawBuf.size() > 8192 || ocCurlRecvSome(curl, rawBuf, keepGoing) <= 0) {
            upgraded = false;
            break;
        }
    }
    if (!upgraded) {
        curl_easy_cleanup(curl);
        g_owncastState = keepGoing() ? 3 : 0;
        return;
    }

    g_owncastState = 2;
    std::string msgBuf;
    std::unordered_set<std::string> seen;
    std::deque<std::string> seenOrder;
    uint64_t lastPing = GetTickCount64();

    auto recvWs = [&](size_t need) -> bool {
        while (rawBuf.size() < need && keepGoing()) {
            const size_t before = rawBuf.size();
            const int r = ocCurlRecvSome(curl, rawBuf, keepGoing, true);
            if (r <= 0) return false;
            if (r == 2 || GetTickCount64() - lastPing >= 45000ull) {
                if (!ocWsSendPing(curl, keepGoing)) return false;
                lastPing = GetTickCount64();
            } else if (rawBuf.size() > before) {
                lastPing = GetTickCount64();
            }
        }
        return rawBuf.size() >= need && keepGoing();
    };

    while (keepGoing()) {
        if (!recvWs(2)) goto ws_done;
        if (!keepGoing() || rawBuf.size() < 2) break;
        const uint8_t b0 = uint8_t(rawBuf[0]), b1 = uint8_t(rawBuf[1]);
        const bool fin = (b0 & 0x80) != 0;
        const int opcode = b0 & 0x0F;
        const bool masked = (b1 & 0x80) != 0;
        uint64_t plen = b1 & 0x7F;
        size_t off = 2;
        if (plen == 126) {
            if (!recvWs(off + 2)) goto ws_done;
            plen = (uint64_t(uint8_t(rawBuf[off])) << 8) | uint64_t(uint8_t(rawBuf[off + 1]));
            off += 2;
        } else if (plen == 127) {
            if (!recvWs(off + 8)) goto ws_done;
            plen = 0;
            for (int k = 0; k < 8; ++k) plen = (plen << 8) | uint64_t(uint8_t(rawBuf[off + k]));
            off += 8;
        }
        if (plen > 262144) break;
        const size_t need = off + (masked ? 4 : 0) + size_t(plen);
        if (!recvWs(need)) goto ws_done;
        std::string payload = rawBuf.substr(off + (masked ? 4 : 0), size_t(plen));
        if (masked) {
            for (size_t i = 0; i < payload.size(); ++i) payload[i] = char(uint8_t(payload[i]) ^ uint8_t(rawBuf[off + (i & 3)]));
        }
        rawBuf.erase(0, need);

        if (opcode == 0x8) break;
        if (opcode == 0x9) {
            if (!ocWsSendPong(curl, payload, keepGoing)) break;
            continue;
        }
        if (opcode == 0xA) continue;
        if (opcode == 0x1 || opcode == 0x0) {
            if (opcode == 0x1) msgBuf.clear();
            if (msgBuf.size() + payload.size() <= 65536) msgBuf.append(payload);
            if (fin) {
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

ws_done:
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
