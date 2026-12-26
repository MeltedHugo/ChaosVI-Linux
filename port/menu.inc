// ---- Chaos VI's own menu (0.10.0) -------------------------------------------------------------------------------
// Chaos VI used to be a Kerosene addon, its pages inside Kerosene's menu. Now it's a plain ViceHook plugin with a menu
// of its own (Ctrl+L), drawn on ViceHook's overlay: the same pages, rows and saved values. The calls keep the shape of
// Kerosene's addon API (menu_create, add_toggle, item_set_saved...) so the page-building code reads as before.
// Saved values go to ChaosVI.ini beside the plugin, as "page/label=value" (the format of Kerosene's values.ini); on
// the first start they're taken from Kerosene's copy (Kerosene\addons\local.chaosvi\values.ini), if there is one.
// Included inside chaos_vi.cpp's anonymous namespace; everything runs on Chaos VI's UI fiber.
using KeroMenu = int;
using KeroItem = int;
using ToggleFn = void (*)(void*, int32_t);
using IntFn = void (*)(void*, int32_t);
using TextFn = void (*)(void*, const char*);
using InfoFn = void (*)(void*, char*, uint32_t);
using ActionFn = void (*)(void*);

HMODULE g_module = nullptr;

namespace menu {
enum class Kind { Header, Toggle, Int, List, Text, Info, Link, Action, Key };  // Key (v0.11.5): a hotkey, set by pressing it
struct Item {
    Kind kind = Kind::Header;
    std::string label, desc;
    void* user = nullptr;
    bool b = false;
    int i = 0, imin = 0, imax = 0, step = 1;
    std::string fmt, text, hint;
    std::vector<std::string> opts;
    int link = 0;
    bool saved = false;
    bool secret = false;
    ToggleFn onToggle = nullptr;
    IntFn onInt = nullptr;
    TextFn onText = nullptr;
    InfoFn onInfo = nullptr;
    ActionFn onAction = nullptr;
    int page = 0;
};
struct Page {
    std::string title;
    std::vector<int> items;
    int sel = 0;  // a place in items
};
std::vector<Page> g_pages;
std::vector<Item> g_items;
std::vector<std::pair<std::string, std::string>> g_ini;  // saved values, as read
bool g_dirty = false;
ULONGLONG g_dirtyAt = 0;

bool g_open = false;
bool g_splashOn = true;  // v0.13.6: the "Chaos VI by Ghostdudes" splash when Chaos Mode comes on (Developer Options)
std::string g_closeKey = "Ctrl+.";  // shown in the keys line at the bottom
KeroItem g_capture = 0;  // the Key row waiting for a key press, or 0
// A hotkey as a number: the virtual key, plus 0x10000 for Ctrl and 0x20000 for Shift.
constexpr int kKeyCtrl = 0x10000, kKeyShift = 0x20000;
std::string keyLabel(int code) {
    if (code == 0) return "Not set";  // v0.14.7: an unbound hotkey
    const DWORD vk = DWORD(code & 0xFFFF);
    std::string s;
    if (code & kKeyCtrl) s += "Ctrl+";
    if (code & kKeyShift) s += "Shift+";
    if (vk >= VK_F1 && vk <= VK_F24) return s + "F" + std::to_string(vk - VK_F1 + 1);
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return s + char(vk);
    switch (vk) {
    case VK_OEM_PERIOD: return s + ".";
    case VK_OEM_COMMA: return s + ",";
    case VK_OEM_MINUS: return s + "-";
    case VK_OEM_PLUS: return s + "=";
    case VK_OEM_1: return s + ";";
    case VK_OEM_2: return s + "/";
    case VK_OEM_3: return s + "`";
    case VK_OEM_4: return s + "[";
    case VK_OEM_5: return s + "\\";
    case VK_OEM_6: return s + "]";
    case VK_OEM_7: return s + "'";
    case VK_SPACE: return s + "Space";
    case VK_TAB: return s + "Tab";
    case VK_RETURN: return s + "Enter";
    case VK_ESCAPE: return s + "Esc";
    case VK_BACK: return s + "Backspace";
    case VK_INSERT: return s + "Insert";
    case VK_DELETE: return s + "Delete";
    case VK_HOME: return s + "Home";
    case VK_END: return s + "End";
    case VK_PRIOR: return s + "PageUp";
    case VK_NEXT: return s + "PageDown";
    case VK_LEFT: return s + "Left";
    case VK_RIGHT: return s + "Right";
    case VK_UP: return s + "Up";
    case VK_DOWN: return s + "Down";
    default: break;
    }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return s + "Num" + std::to_string(vk - VK_NUMPAD0);
    return s + "key " + std::to_string(vk);
}
bool capturing() { return g_capture != 0; }  // v0.11.2: "by Ghostdudes" under the title (Settings > Show Credit)
std::vector<int> g_stack;  // pages, the one shown last
int g_edit = 0;            // the text row being typed into, or 0
std::string g_editBuf;
ULONGLONG g_closedAt = 0;  // the game's keyboard stays blocked a moment after closing, so Esc doesn't pause it

Item* item(KeroItem h) { return h > 0 && h <= int(g_items.size()) ? &g_items[size_t(h - 1)] : nullptr; }
Page& page(KeroMenu m) { return g_pages[size_t(m - 1)]; }
std::string keyOf(const Item& it) { return page(it.page).title + "/" + it.label; }

// ---- saved values ----
std::wstring pluginDir() {
    const char* d = chaos_pengvin_mod_dir();
    if (!d || !*d) return L"./";
    std::string s = d;
    if (!s.empty() && s.back() != '/' && s.back() != '\\') s.push_back('/');
    return utf8ToWide(s);
}
std::wstring dataDir() {
    const char* d = chaos_pengvin_data_dir();
    if (!d || !*d) return pluginDir();
    std::string s = d;
    if (!s.empty() && s.back() != '/' && s.back() != '\\') s.push_back('/');
    return utf8ToWide(s);
}
std::wstring iniPath() { return dataDir() + L"ChaosVI.ini"; }

bool readIni(const std::wstring& path) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return false;
    char line[2048];
    while (fgets(line, sizeof line, f)) {
        std::string s = line;
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        if (s.size() >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF) s.erase(0, 3);
        if (s.empty() || s[0] == '#') continue;
        const size_t eq = s.find('=');
        if (eq == std::string::npos) continue;
        g_ini.emplace_back(s.substr(0, eq), s.substr(eq + 1));
    }
    fclose(f);
    return true;
}

std::string valueText(const Item& it) {
    switch (it.kind) {
    case Kind::Toggle: return it.b ? "1" : "0";
    case Kind::Int: case Kind::List: case Kind::Key: return std::to_string(it.i);
    case Kind::Text: return it.text;
    default: return "";
    }
}

// v0.12.6 (Reload Effects): a page's rows dropped, their saved values kept in g_ini first, so rows made again with the
// same labels get them back (item_set_saved reads g_ini).
void pageReset(int m) {
    if (m < 1 || m > int(g_pages.size())) return;
    for (int h : g_pages[size_t(m - 1)].items) {
        Item& it = g_items[size_t(h - 1)];
        if (it.saved) {
            const std::string k = keyOf(it), v = valueText(it);
            bool found = false;
            for (auto& kv : g_ini)
                if (kv.first == k) kv.second = v, found = true;
            if (!found) g_ini.emplace_back(k, v);
        }
        it.saved = false;
        it.onInt = nullptr;
        it.onToggle = nullptr;
        it.onAction = nullptr;
    }
    g_pages[size_t(m - 1)].items.clear();
    g_pages[size_t(m - 1)].sel = 0;
}
void setOptions(int h, const std::vector<std::string>& opts) {
    if (h < 1 || h > int(g_items.size())) return;
    Item& it = g_items[size_t(h - 1)];
    it.opts = opts;
    it.i = std::min(std::max(it.i, 0), std::max(0, int(opts.size()) - 1));
}

void writeIni() {
    const std::wstring path = iniPath(), tmp = path + L".tmp";
    const std::string tmpUtf8 = normPathW(tmp);
    unlink(tmpUtf8.c_str());
    const int fd = open(tmpUtf8.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return;
    fchmod(fd, 0600);
    FILE* f = fdopen(fd, "wb");
    if (!f) {
        close(fd);
        unlink(tmpUtf8.c_str());
        return;
    }
    fputs("# Chaos VI: saved menu values (page/label=value)\r\n", f);
    std::vector<std::string> written;
    for (const Item& it : g_items) {
        if (!it.saved) continue;
        const std::string k = keyOf(it);
        fprintf(f, "%s=%s\r\n", k.c_str(), valueText(it).c_str());
        written.push_back(k);
    }
    for (const auto& kv : g_ini)  // values for rows this version doesn't have stay as they were
        if (std::find(written.begin(), written.end(), kv.first) == written.end()) fprintf(f, "%s=%s\r\n", kv.first.c_str(), kv.second.c_str());
    if (fclose(f) != 0) {
        unlink(tmpUtf8.c_str());
        return;
    }
    std::error_code ec;
    std::filesystem::rename(tmpUtf8, normPathW(path), ec);
}

// Loads ChaosVI.ini, or Kerosene's saved values for the addon on the first start. Says which in ViceHook.log.
const char* loadSaved() {
    g_ini.clear();
    if (readIni(iniPath())) {
        chmod(normPathW(iniPath()).c_str(), 0600);
        return "ChaosVI.ini";
    }
    if (readIni(pluginDir() + L"ChaosVI.ini")) {
        g_dirty = true;  // migrate settings into host.data_dir() on next save
        g_dirtyAt = GetTickCount64();
        return "ChaosVI.ini (migrated from mod folder to PengVIn data folder)";
    }
    if (readIni(pluginDir() + L"Kerosene\\addons\\local.chaosvi\\values.ini")) {
        g_dirty = true;  // written to ChaosVI.ini a moment later
        g_dirtyAt = GetTickCount64();
        return "Kerosene's saved Chaos VI values (first start as a plugin of its own)";
    }
    return nullptr;
}

void changed(Item& it) {
    if (!it.saved) return;
    g_dirty = true;
    g_dirtyAt = GetTickCount64();
}
void fire(Item& it) {
    switch (it.kind) {
    case Kind::Toggle: if (it.onToggle) it.onToggle(it.user, it.b ? 1 : 0); break;
    case Kind::Int: case Kind::List: case Kind::Key: if (it.onInt) it.onInt(it.user, it.i); break;
    case Kind::Text: if (it.onText) it.onText(it.user, it.text.c_str()); break;
    default: break;
    }
}
void saveTick() {
    if (g_dirty && GetTickCount64() - g_dirtyAt > 500) {
        g_dirty = false;
        writeIni();
    }
}

// ---- building pages (the shape of Kerosene's addon API) ----
KeroMenu menu_create(const char* title) {
    Page p;
    p.title = title ? title : "";
    g_pages.push_back(p);
    return int(g_pages.size());
}
KeroItem addItem(KeroMenu m, Kind k, const char* label, const char* desc) {
    Item it;
    it.kind = k;
    it.label = label ? label : "";
    it.desc = desc ? desc : "";
    it.page = m;
    g_items.push_back(it);
    const int h = int(g_items.size());
    page(m).items.push_back(h);
    return h;
}
void add_header(KeroMenu m, const char* label) { addItem(m, Kind::Header, label, ""); }
KeroItem add_header_note(KeroMenu m, const char* label, const char* note) {
    const int h = addItem(m, Kind::Header, label, "");
    g_items[size_t(h - 1)].hint = note ? note : "";
    return h;
}
KeroItem add_toggle(KeroMenu m, const char* label, const char* desc, int32_t initial, ToggleFn fn, void* user) {
    const KeroItem h = addItem(m, Kind::Toggle, label, desc);
    item(h)->b = initial != 0;
    item(h)->onToggle = fn;
    item(h)->user = user;
    return h;
}
KeroItem add_int(KeroMenu m, const char* label, const char* desc, int32_t initial, int32_t mn, int32_t mx, int32_t step,
                 const char* fmt, IntFn fn, void* user) {
    const KeroItem h = addItem(m, Kind::Int, label, desc);
    Item& it = *item(h);
    it.i = initial;
    it.imin = mn;
    it.imax = mx;
    it.step = std::max(1, int(step));
    it.fmt = fmt ? fmt : "%d";
    it.onInt = fn;
    it.user = user;
    return h;
}
KeroItem add_list(KeroMenu m, const char* label, const char* desc, const char* const* options, uint32_t count, int32_t initial,
                  IntFn fn, void* user) {
    const KeroItem h = addItem(m, Kind::List, label, desc);
    Item& it = *item(h);
    for (uint32_t k = 0; k < count; ++k) it.opts.push_back(options[k] ? options[k] : "");
    it.i = std::min(std::max(int(initial), 0), std::max(0, int(count) - 1));
    it.onInt = fn;
    it.user = user;
    return h;
}
KeroItem add_text_input(KeroMenu m, const char* label, const char* desc, const char* hint, const char* initial, TextFn fn, void* user) {
    const KeroItem h = addItem(m, Kind::Text, label, desc);
    Item& it = *item(h);
    it.hint = hint ? hint : "";
    it.text = initial ? initial : "";
    it.onText = fn;
    it.user = user;
    return h;
}
KeroItem add_info(KeroMenu m, const char* label, const char* desc, InfoFn fn, void* user) {
    const KeroItem h = addItem(m, Kind::Info, label, desc);
    item(h)->onInfo = fn;
    item(h)->user = user;
    return h;
}
KeroItem add_key(KeroMenu m, const char* label, const char* desc, int32_t initial, IntFn fn, void* user) {
    const KeroItem h = addItem(m, Kind::Key, label, desc);
    item(h)->i = initial;
    item(h)->onInt = fn;
    item(h)->user = user;
    return h;
}
KeroItem add_link(KeroMenu m, const char* label, const char* desc, KeroMenu target) {
    const KeroItem h = addItem(m, Kind::Link, label, desc);
    item(h)->link = target;
    return h;
}
// v0.13.6 (Workshop): a link with a word on its right, before the ">"
KeroItem add_link_hint(KeroMenu m, const char* label, const char* desc, KeroMenu target, const char* hint) {
    const KeroItem h = add_link(m, label, desc, target);
    item(h)->hint = hint ? hint : "";
    return h;
}
// v0.14.9: looks like a link, runs code
KeroItem add_link_action(KeroMenu m, const char* label, const char* desc, ActionFn fn, void* user) {
    const KeroItem h = add_link(m, label, desc, 0);
    item(h)->onAction = fn;
    item(h)->user = user;
    return h;
}
KeroItem add_action(KeroMenu m, const char* label, const char* desc, ActionFn fn, void* user) {
    const KeroItem h = addItem(m, Kind::Action, label, desc);
    item(h)->onAction = fn;
    item(h)->user = user;
    return h;
}
// Keep the row's value between sessions: a saved value replaces the one it was made with, and its function hears it.
void item_set_saved(KeroItem h, int32_t on) {
    Item* it = item(h);
    if (!it) return;
    it->saved = on != 0;
    if (!it->saved) return;
    const std::string k = keyOf(*it);
    for (const auto& kv : g_ini) {
        if (kv.first != k) continue;
        const std::string& v = kv.second;
        switch (it->kind) {
        case Kind::Toggle: it->b = v == "1"; break;
        case Kind::Int: it->i = std::min(std::max(int(strtol(v.c_str(), nullptr, 10)), it->imin), it->imax); break;
        case Kind::List: it->i = std::min(std::max(int(strtol(v.c_str(), nullptr, 10)), 0), std::max(0, int(it->opts.size()) - 1)); break;
        case Kind::Text: it->text = v.substr(0, 250); break;
        case Kind::Key: it->i = int(strtol(v.c_str(), nullptr, 10)); if (!(it->i & 0xFFFF)) return; break;
        default: return;
        }
        fire(*it);
        return;
    }
}
void item_set_toggle(KeroItem h, int32_t v) {
    if (Item* it = item(h)) {
        it->b = v != 0;
        changed(*it);
    }
}
void item_set_int(KeroItem h, int32_t v) {
    if (Item* it = item(h)) {
        it->i = std::min(std::max(int(v), it->imin), it->imax);
        changed(*it);
    }
}
void item_set_text(KeroItem h, const char* text) {
    if (Item* it = item(h)) {
        it->text = text ? text : "";
        changed(*it);
    }
}
void item_set_hint(KeroItem h, const char* hint) {
    if (Item* it = item(h)) it->hint = hint ? hint : "";
}
void item_set_secret(KeroItem h, int32_t on) {
    if (Item* it = item(h)) it->secret = on != 0;
}

// ---- moving around ----
constexpr DWORD kPadA = 0xC3, kPadB = 0xC4, kPadUp = 0xCB, kPadDown = 0xCC, kPadLeft = 0xCD, kPadRight = 0xCE;  // VK_GAMEPAD_*

Page& cur() { return page(g_stack.back()); }
void move(int dir) {
    Page& p = cur();
    const int n = int(p.items.size());
    if (n == 0) return;
    for (int k = 0; k < n; ++k) {
        p.sel = (p.sel + dir + n) % n;
        if (item(p.items[size_t(p.sel)])->kind != Kind::Header) return;
    }
}
void settle() {  // the cursor never rests on a header
    Page& p = cur();
    if (!p.items.empty() && item(p.items[size_t(std::min(p.sel, int(p.items.size()) - 1))])->kind == Kind::Header) move(1);
}
void open() {
    if (g_pages.empty()) return;
    g_open = true;
    g_edit = 0;
    if (g_stack.empty()) g_stack.push_back(1);
    settle();
}
void close() {
    if (!g_open) return;
    g_open = false;
    g_edit = 0;
    g_capture = 0;
    g_closedAt = GetTickCount64();
}
bool blocking() { return g_open || GetTickCount64() - g_closedAt < 300; }

void adjust(Item& it, int dir) {
    switch (it.kind) {
    case Kind::Toggle: it.b = !it.b; break;
    case Kind::Int: it.i = std::min(std::max(it.i + dir * it.step, it.imin), it.imax); break;
    case Kind::List: {
        const int n = int(it.opts.size());
        if (n == 0) return;
        it.i = (it.i + dir + n) % n;
        break;
    }
    default: return;
    }
    changed(it);
    fire(it);
}
void back() {
    g_edit = 0;
    g_capture = 0;
    if (g_stack.size() > 1) g_stack.pop_back();
    else close();
}
// v0.13.6 (Workshop): a page opened from code, as a link would
void pushPage(KeroMenu m) {
    if (m < 1 || m > int(g_pages.size())) return;
    g_stack.push_back(m);
    settle();
}
void activate(Item& it, KeroItem h) {
    switch (it.kind) {
    case Kind::Toggle: case Kind::List: adjust(it, 1); break;
    case Kind::Text:
        g_edit = h;
        g_editBuf = it.text;
        break;
    case Kind::Link:
        if (it.onAction) it.onAction(it.user);  // v0.14.9: a link to something that isn't a menu page (Effect Hotkeys)
        else if (it.link > 0 && it.link <= int(g_pages.size())) {
            g_stack.push_back(it.link);
            settle();
        }
        break;
    case Kind::Action: if (it.onAction) it.onAction(it.user); break;
    case Kind::Key: g_capture = h; break;
    default: break;
    }
}

char keyChar(DWORD vk, bool shift) {
    if (vk >= 'A' && vk <= 'Z') return shift ? char(vk) : char(vk - 'A' + 'a');
    if (vk >= '0' && vk <= '9') return shift ? (vk == '2' ? '@' : 0) : char(vk);
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return char('0' + (vk - VK_NUMPAD0));
    if (vk == VK_OEM_MINUS) return shift ? '_' : '-';
    if (vk == VK_OEM_PLUS) return shift ? '+' : '=';
    if (vk == VK_OEM_1) return shift ? ':' : ';';
    if (vk == VK_OEM_2) return shift ? '?' : '/';
    if (vk == VK_OEM_PERIOD && !shift) return '.';
    if (vk == VK_SPACE) return ' ';
    return 0;
}
std::string clipboardText() {
    return {};
}

constexpr int kCapWait = -1, kCapCancel = -2;
int capturePress(DWORD vk, bool ctrl, bool shift, bool repeat) {
    if (repeat || vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL || vk == VK_SHIFT || vk == VK_LSHIFT ||
        vk == VK_RSHIFT || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN)
        return kCapWait;  // still being held together
    if (vk == VK_ESCAPE || vk == kPadB) return kCapCancel;
    if (vk == VK_BACK && !ctrl && !shift) return 0;  // v0.14.7: Backspace clears it (no key)
    if (vk == 0 || (vk >= 0xC3 && vk <= 0xDA)) return kCapWait;  // pad buttons (VK_GAMEPAD_*) aren't hotkeys
    return int(vk) | (ctrl ? kKeyCtrl : 0) | (shift ? kKeyShift : 0);
}

// v0.14.9: a press the open menu uses itself (moving around, or typing into a text row), so no hotkey takes it
bool uses(DWORD vk, bool ctrl, bool shift) {
    if (!g_open || ctrl) return false;
    switch (vk) {
    case VK_UP: case VK_DOWN: case VK_LEFT: case VK_RIGHT: case VK_PRIOR: case VK_NEXT: case VK_RETURN: case VK_BACK: case VK_ESCAPE: return true;
    default: return g_edit && keyChar(vk, shift) != 0;
    }
}

// A key press while the menu is open (Ctrl+L, Ctrl+, and Ctrl+. are handled before this).
void key(DWORD vk, bool ctrl, bool shift, bool repeat) {
    if (g_stack.empty()) return;
    if (g_capture) {  // a Key row waits: this press is the new hotkey
        Item* it = item(g_capture);
        if (!it) { g_capture = 0; return; }
        const int code = capturePress(vk, ctrl, shift, repeat);
        if (code == kCapWait) return;
        g_capture = 0;
        if (code == kCapCancel) return;
        it->i = code;
        changed(*it);
        fire(*it);
        return;
    }
    if (g_edit) {
        Item* it = item(g_edit);
        if (!it) { g_edit = 0; return; }
        if ((vk == VK_RETURN || vk == kPadA) && !repeat) {
            it->text = g_editBuf;
            g_edit = 0;
            changed(*it);
            fire(*it);
        } else if ((vk == VK_ESCAPE || vk == kPadB) && !repeat) {
            g_edit = 0;
        } else if (vk == VK_BACK) {
            if (!g_editBuf.empty()) g_editBuf.pop_back();
        } else if (ctrl && vk == 'V' && !repeat) {
            g_editBuf = (g_editBuf + clipboardText()).substr(0, 250);
        } else if (!ctrl && g_editBuf.size() < 250) {
            if (const char c = keyChar(vk, shift)) g_editBuf += c;
        }
        return;
    }
    Page& p = cur();
    Item* it = p.items.empty() ? nullptr : item(p.items[size_t(std::min(p.sel, int(p.items.size()) - 1))]);
    const KeroItem h = it ? p.items[size_t(std::min(p.sel, int(p.items.size()) - 1))] : 0;
    switch (vk) {
    case VK_UP: case kPadUp: move(-1); break;
    case VK_DOWN: case kPadDown: move(1); break;
    case VK_PRIOR: for (int k = 0; k < 10; ++k) move(-1); break;
    case VK_NEXT: for (int k = 0; k < 10; ++k) move(1); break;
    case VK_LEFT: case kPadLeft: if (it) adjust(*it, -1); break;
    case VK_RIGHT: case kPadRight: if (it) adjust(*it, 1); break;
    case VK_RETURN: case kPadA: if (it && !repeat) activate(*it, h); break;
    case VK_BACK: case VK_ESCAPE: case kPadB: if (!repeat) back(); break;
    default: break;
    }
}

// ---- drawing ----
// Word-wrapped to about `cols` characters a line.
std::vector<std::string> wrap(const std::string& s, size_t cols) {
    std::vector<std::string> lines;
    std::string line, word;
    auto flush = [&] {
        if (line.size() + (line.empty() ? 0 : 1) + word.size() > cols && !line.empty()) {
            lines.push_back(line);
            line.clear();
        }
        if (!word.empty()) line += (line.empty() ? "" : " ") + word;
        word.clear();
    };
    for (char c : s) {
        if (c == ' ') flush();
        else word += c;
    }
    flush();
    if (!line.empty()) lines.push_back(line);
    return lines;
}

void draw() {
    if (!g_open || g_stack.empty()) return;
    Page& p = cur();
    constexpr uint32_t kPink = 0xFF4FA3FF, kBlue = 0x3DA5FFFF, kWhite = 0xFFFFFFFF, kDim = 0xFFFFFF80;
    constexpr int kRows = 16;
    const float x0 = 0.03f, w = 0.27f, rowH = 0.027f, ts = 0.0175f, pad = 0.010f;
    float y = 0.09f;

    // Title: "Chaos VI" in pink; under it, blue, the page (or "by Ghostdudes" on the first page).
    drawRect(x0, y, w, 0.078f, 0x0A0612F0);
    drawRect(x0, y + 0.076f, w, 0.003f, kPink);
    drawText("Chaos VI", x0 + w * 0.5f, y + 0.008f, 0.040f, kPink, 1);
    // (a page called "Chaos VI Effects" shows as "Effects": the full title stays the saved values' key)
    const std::string sub = g_stack.size() == 1 ? "by Ghostdudes" : p.title.rfind("Chaos VI ", 0) == 0 ? p.title.substr(9) : p.title;
    drawText(sub.c_str(), x0 + w * 0.5f, y + 0.052f, 0.017f, kBlue, 1);
    y += 0.080f;

    const int n = int(p.items.size());
    p.sel = n ? std::min(std::max(p.sel, 0), n - 1) : 0;
    const int shown = std::min(n, kRows);
    const int first = std::max(0, std::min(p.sel - kRows / 2, n - kRows));
    drawRect(x0, y, w, rowH * float(shown) + 0.006f, 0x000000D0);
    char buf[300];
    for (int r = 0; r < shown; ++r) {
        const Item& it = *item(p.items[size_t(first + r)]);
        const float ry = y + 0.003f + rowH * float(r);
        if (it.kind == Kind::Header) {
            drawText(it.label.c_str(), x0 + pad, ry + 0.007f, 0.015f, kPink, 0);
            if (!it.hint.empty()) drawText(it.hint.c_str(), x0 + w - pad, ry + 0.007f, 0.015f, kPink, 2);
            drawRect(x0 + pad, ry + rowH - 0.003f, w - 2.f * pad, 0.0015f, 0xFF4FA360);
            continue;
        }
        const bool sel = first + r == p.sel;
        if (sel) drawRect(x0, ry, w, rowH, 0xFF4FA370);
        drawText(it.label.c_str(), x0 + pad, ry + 0.004f, ts, kWhite, 0);
        const float xr = x0 + w - pad;
        switch (it.kind) {
        case Kind::Toggle: {  // a switch: blue with the knob right when on, grey with it left when off
            const float tw = 0.020f, th = 0.014f, ty = ry + (rowH - th) * 0.5f;
            drawRect(xr - tw, ty, tw, th, it.b ? kBlue : 0xFFFFFF40);
            const float kw = 0.0068f, kh = th - 0.004f;
            drawRect(it.b ? xr - kw - 0.0012f : xr - tw + 0.0012f, ty + 0.002f, kw, kh, kWhite);
            break;
        }
        case Kind::Int: {
            char v[64];
            if (it.fmt == "weight") snprintf(v, sizeof v, it.i == 5 ? "Default" : it.i == 0 ? "Off" : "%+d", it.i - 5);
            else if (it.fmt == "metasecs") snprintf(v, sizeof v, it.i ? "%d s" : "Same as Long", it.i);  // v0.11.9
            else snprintf(v, sizeof v, it.fmt.c_str(), it.i);
            snprintf(buf, sizeof buf, sel ? "< %s >" : "%s", v);
            drawText(buf, xr, ry + 0.004f, ts, kWhite, 2);
            break;
        }
        case Kind::List:
            snprintf(buf, sizeof buf, sel ? "< %s >" : "%s", it.opts.empty() ? "" : it.opts[size_t(it.i)].c_str());
            drawText(buf, xr, ry + 0.004f, ts, kWhite, 2);
            break;
        case Kind::Text:
            if (g_edit == p.items[size_t(first + r)]) {
                const std::string shown = it.secret ? std::string(g_editBuf.size(), '*') : g_editBuf;
                snprintf(buf, sizeof buf, "%s_", shown.c_str());
                drawText(buf, xr, ry + 0.004f, ts, kBlue, 2);
            } else {
                const std::string shown = (it.secret && !it.text.empty()) ? "********" : it.text;
                drawText(shown.empty() ? it.hint.c_str() : shown.c_str(), xr, ry + 0.004f, ts, shown.empty() ? kDim : kWhite, 2);
            }
            break;
        case Kind::Info:
            buf[0] = 0;
            if (it.onInfo) it.onInfo(it.user, buf, sizeof buf);
            drawText(buf, xr, ry + 0.004f, ts, kBlue, 2);
            break;
        case Kind::Link:
            drawText(">", xr, ry + 0.004f, ts, kWhite, 2);
            if (!it.hint.empty()) drawText(it.hint.c_str(), xr - 0.014f, ry + 0.004f, ts, kBlue, 2);
            break;
        case Kind::Key:
            if (g_capture == p.items[size_t(first + r)]) drawText("press a key...", xr, ry + 0.004f, ts, kBlue, 2);
            else drawText(keyLabel(it.i).c_str(), xr, ry + 0.004f, ts, kWhite, 2);
            break;
        default: break;
        }
    }
    y += rowH * float(shown) + 0.006f;

    // Under the rows: where you are, then the selected row's description and the keys.
    const Item* it = n ? item(p.items[size_t(p.sel)]) : nullptr;
    std::string desc = it ? it->desc : "";
    if (g_edit) desc = "Type, then Enter to keep it or Esc to leave it as it was. Ctrl+V pastes.";
    if (g_capture) desc = "Press the new key, with Ctrl or Shift if you like. Backspace clears it, Esc keeps the one it has.";
    const std::vector<std::string> lines = wrap(desc, 60);
    const float lh = 0.022f;
    const float boxH = 0.030f + lh * float(lines.size()) + 0.026f;
    drawRect(x0, y + 0.004f, w, boxH, 0x000000D0);
    snprintf(buf, sizeof buf, "%d / %d", n ? p.sel + 1 : 0, n);
    drawText(buf, x0 + w - pad, y + 0.010f, 0.014f, kDim, 2);
    float ly = y + 0.030f;
    for (const std::string& l : lines) {
        drawText(l.c_str(), x0 + pad, ly, 0.0155f, 0xFFFFFFDD, 0);
        ly += lh;
    }
    const std::string keysLine = "Arrows move and change, Enter picks, Backspace goes back, " + g_closeKey + " closes";
    drawText(keysLine.c_str(), x0 + pad, ly + 0.002f, 0.0135f, kDim, 0);
}
}  // namespace menu
