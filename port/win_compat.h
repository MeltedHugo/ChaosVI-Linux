#pragma once

// Linux compatibility shim for Chaos VI on PengVIn native Linux Mod ABI v1.

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>

#include "vk_compat.h"

#ifndef MS_ABI
#define MS_ABI __attribute__((ms_abi))
#endif

using DWORD = uint32_t;
using WORD = uint16_t;
using BYTE = uint8_t;
using UINT = uint32_t;
using LONG = int32_t;
using ULONGLONG = uint64_t;
using HMODULE = void*;
using HANDLE = void*;
using LPVOID = void*;
using LPCSTR = const char*;
using SOCKET = int;

#ifndef INVALID_SOCKET
#define INVALID_SOCKET (-1)
#endif
#ifndef SOCKET_ERROR
#define SOCKET_ERROR (-1)
#endif
#ifndef MAX_PATH
#define MAX_PATH 1024
#endif

#ifndef _stricmp
#define _stricmp strcasecmp
#endif
#ifndef _strnicmp
#define _strnicmp strncasecmp
#endif
#ifndef _strdup
#define _strdup strdup
#endif

union LARGE_INTEGER {
    int64_t QuadPart;
};

inline bool QueryPerformanceFrequency(LARGE_INTEGER* f) {
    if (f) f->QuadPart = 1000000000LL;
    return true;
}

inline bool QueryPerformanceCounter(LARGE_INTEGER* c) {
    using namespace std::chrono;
    if (c) c->QuadPart = duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
    return true;
}

inline uint64_t __rdtsc() {
    uint32_t lo = 0, hi = 0;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return (uint64_t(hi) << 32) | lo;
}

inline DWORD GetCurrentProcessId() { return static_cast<DWORD>(getpid()); }

// Extra VK codes used by Chaos VI that may not be in vk_compat.h
#ifndef VK_LCONTROL
#define VK_LCONTROL 0xA2
#endif
#ifndef VK_RCONTROL
#define VK_RCONTROL 0xA3
#endif
#ifndef VK_LSHIFT
#define VK_LSHIFT 0xA0
#endif
#ifndef VK_RSHIFT
#define VK_RSHIFT 0xA1
#endif
#ifndef VK_LMENU
#define VK_LMENU 0xA4
#endif
#ifndef VK_RMENU
#define VK_RMENU 0xA5
#endif
#ifndef VK_MENU
#define VK_MENU 0x12
#endif
#ifndef VK_OEM_COMMA
#define VK_OEM_COMMA 0xBC
#endif
#ifndef VK_OEM_PERIOD
#define VK_OEM_PERIOD 0xBE
#endif
#ifndef VK_OEM_MINUS
#define VK_OEM_MINUS 0xBD
#endif
#ifndef VK_OEM_PLUS
#define VK_OEM_PLUS 0xBB
#endif
#ifndef VK_OEM_1
#define VK_OEM_1 0xBA
#endif
#ifndef VK_OEM_2
#define VK_OEM_2 0xBF
#endif
#ifndef VK_OEM_3
#define VK_OEM_3 0xC0
#endif
#ifndef VK_OEM_4
#define VK_OEM_4 0xDB
#endif
#ifndef VK_OEM_5
#define VK_OEM_5 0xDC
#endif
#ifndef VK_OEM_6
#define VK_OEM_6 0xDD
#endif
#ifndef VK_OEM_7
#define VK_OEM_7 0xDE
#endif
#ifndef VK_F13
#define VK_F13 0x7C
#endif
#ifndef VK_F24
#define VK_F24 0x87
#endif
#ifndef VK_NUMLOCK
#define VK_NUMLOCK 0x90
#endif
#ifndef VK_SPACE
#define VK_SPACE 0x20
#endif
#ifndef VK_TAB
#define VK_TAB 0x09
#endif
#ifndef VK_CAPITAL
#define VK_CAPITAL 0x14
#endif

// PengVIn host helpers exposed by port/vh_host.cpp
extern "C" {
bool chaos_pengvin_is_readable(uint64_t addr, size_t len);
bool chaos_pengvin_read(uint64_t addr, void* out, size_t len);
bool chaos_pengvin_write(uint64_t addr, const void* data, size_t len);
bool chaos_pengvin_run_guarded(void (*fn)(uintptr_t), uintptr_t arg);
bool chaos_pengvin_is_key_down(uint8_t vk);
void chaos_pengvin_sync_input(bool menu_open, bool text_input);
const char* chaos_pengvin_mod_dir();
const char* chaos_pengvin_data_dir();
bool chaos_pengvin_format_action(uint32_t action_id, char* out, size_t cap);
bool chaos_pengvin_spawn_worker(void (*fn)(void*), void* user);
uint64_t chaos_pengvin_title_tls_block();
}

template <class Fn>
inline bool sehGuard(Fn&& fn) {
    struct Box {
        Fn& f;
    };
    Box box{fn};
    return chaos_pengvin_run_guarded(
        [](uintptr_t a) { reinterpret_cast<Box*>(a)->f(); },
        reinterpret_cast<uintptr_t>(&box));
}

inline ULONGLONG GetTickCount64() {
    using namespace std::chrono;
    return static_cast<ULONGLONG>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

inline DWORD GetTickCount() { return static_cast<DWORD>(GetTickCount64()); }

inline void Sleep(DWORD ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

inline int closesocket(SOCKET s) { return close(s); }

inline int ioctlsocket(SOCKET s, long cmd, unsigned long* argp) {
    if (cmd == FIONBIO && argp) {
        int flags = fcntl(s, F_GETFL, 0);
        if (flags < 0) return -1;
        if (*argp)
            flags |= O_NONBLOCK;
        else
            flags &= ~O_NONBLOCK;
        return fcntl(s, F_SETFL, flags);
    }
    return -1;
}

inline int WSAGetLastError() { return errno; }
#ifndef WSAEWOULDBLOCK
#define WSAEWOULDBLOCK EWOULDBLOCK
#endif
#ifndef WSAEINPROGRESS
#define WSAEINPROGRESS EINPROGRESS
#endif

// UTF-8 <-> UTF-16/wstring helpers (on Linux wchar_t is 32-bit, so we use UTF-8 std::string internally
// and provide tiny shims where needed).
inline std::string wideToUtf8(const std::wstring& w) {
    std::string out;
    out.reserve(w.size());
    for (wchar_t c : w) {
        uint32_t cp = static_cast<uint32_t>(c);
        if (cp < 0x80) {
            out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
    return out;
}

inline std::wstring utf8ToWide(const std::string& s) {
    std::wstring out;
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        uint32_t cp = 0;
        if (c < 0x80) {
            cp = c;
            i += 1;
        } else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
            cp = ((c & 0x1F) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3F);
            i += 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) {
            cp = ((c & 0x0F) << 12) | ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6) |
                 (static_cast<unsigned char>(s[i + 2]) & 0x3F);
            i += 3;
        } else if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) {
            cp = ((c & 0x07) << 18) | ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 12) |
                 ((static_cast<unsigned char>(s[i + 2]) & 0x3F) << 6) |
                 (static_cast<unsigned char>(s[i + 3]) & 0x3F);
            i += 4;
        } else {
            cp = c;
            i += 1;
        }
        out.push_back(static_cast<wchar_t>(cp));
    }
    return out;
}

inline std::string normPath(const std::string& p) {
    std::string r = p;
    for (char& c : r)
        if (c == '\\') c = '/';
    return r;
}

inline std::string normPathW(const std::wstring& w) { return normPath(wideToUtf8(w)); }

inline FILE* _wfopen(const wchar_t* path, const wchar_t* mode) {
    if (!path || !mode) return nullptr;
    return fopen(normPathW(path).c_str(), wideToUtf8(mode).c_str());
}

inline bool pathExistsW(const std::wstring& w) {
    std::error_code ec;
    return std::filesystem::exists(normPathW(w), ec);
}

inline bool isDirW(const std::wstring& w) {
    std::error_code ec;
    return std::filesystem::is_directory(normPathW(w), ec);
}

inline bool createDirW(const std::wstring& w) {
    std::error_code ec;
    std::filesystem::create_directories(normPathW(w), ec);
    return !ec;
}
