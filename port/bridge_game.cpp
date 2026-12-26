/*
 * Title-side socket relay helpers for PengVIn's CLONE_NEWNET namespace.
 *
 * Exposes NO generic TCP proxy on 127.0.0.1 inside the title network namespace:
 * outbound allowlisted HTTPS requests connect directly in-process over AF_UNIX to
 * $DIR/proxy.sock via libcurl's CURLOPT_OPENSOCKETFUNCTION, and Twitch/vkcapture/fallback
 * HTTP listeners are started strictly on demand and joined cleanly on shutdown.
 */

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>

static constexpr size_t kSunPathMax = sizeof(static_cast<struct sockaddr_un*>(nullptr)->sun_path);
static constexpr size_t kBridgeDirMax = 88;  // leaves room for "/http-relay.sock" + NUL inside 108-byte sun_path

static std::mutex g_state_mx;
static char g_bridge_dir[kSunPathMax] = {0};
static const char* (*g_ensure_fn)(int vkcapture_wanted) = nullptr;

static std::atomic<bool> g_stop_relays{false};
static int g_stop_pipe[2] = {-1, -1};

static std::atomic<bool> g_vk_started{false};
static pthread_t g_vk_tid{};
static std::atomic<bool> g_http_running{false};
static std::atomic<bool> g_http_thread_joinable{false};
static std::atomic<int> g_http_target_port{0};
static pthread_t g_http_tid{};

static std::mutex g_worker_mx;
static std::condition_variable g_worker_cv;
static std::atomic<int> g_worker_count{0};

static int g_sent_vk = -1;
static int g_sent_tw = -1;
static int g_sent_http = -1;
static int g_sent_gh = -1;
static std::string g_sent_oc_host;
static int g_sent_oc_port = -1;

static bool build_sock_path(char* dst, size_t cap, const char* name) {
    if (!g_bridge_dir[0] || !name) return false;
    const size_t dlen = strlen(g_bridge_dir);
    const size_t nlen = strlen(name);
    const size_t limit = cap < kSunPathMax ? cap : kSunPathMax;
    if (dlen + 1 + nlen >= limit) {
        if (cap > 0) dst[0] = '\0';
        return false;
    }
    memcpy(dst, g_bridge_dir, dlen);
    dst[dlen] = '/';
    memcpy(dst + dlen + 1, name, nlen + 1);
    return true;
}

static int connect_unix_path(const char* path, int nonblock) {
    if (!path || !path[0]) return -1;
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    const size_t plen = strlen(path);
    if (plen >= sizeof(addr.sun_path)) {
        close(fd);
        return -1;
    }
    memcpy(addr.sun_path, path, plen + 1);
    if (connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        close(fd);
        return -1;
    }
    if (nonblock) {
        int flags = fcntl(fd, F_GETFL, 0);
        if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
    return fd;
}

static int listen_abstract_unix(const char* name, int backlog) {
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    addr.sun_path[0] = '\0';
    const size_t nlen = strlen(name);
    if (nlen + 1 > sizeof(addr.sun_path)) {
        close(fd);
        return -1;
    }
    memcpy(addr.sun_path + 1, name, nlen);
    const socklen_t slen = static_cast<socklen_t>(offsetof(struct sockaddr_un, sun_path) + 1 + nlen);
    if (bind(fd, reinterpret_cast<struct sockaddr*>(&addr), slen) != 0 || listen(fd, backlog) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int listen_unix_path(const char* path, int backlog) {
    unlink(path);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    const size_t plen = strlen(path);
    if (plen >= sizeof(addr.sun_path)) {
        close(fd);
        return -1;
    }
    memcpy(addr.sun_path, path, plen + 1);
    if (bind(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0 || listen(fd, backlog) != 0) {
        close(fd);
        unlink(path);
        return -1;
    }
    return fd;
}

static int connect_loopback(uint16_t port) {
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    if (connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int write_all(int fd, const void* buf, size_t len) {
    const unsigned char* p = static_cast<const unsigned char*>(buf);
    size_t off = 0;
    while (off < len) {
        ssize_t w = send(fd, p + off, len - off, MSG_NOSIGNAL);
        if (w <= 0) {
            if (w < 0 && errno == EINTR) continue;
            return -1;
        }
        off += static_cast<size_t>(w);
    }
    return 0;
}

struct fd_pair {
    int a;
    int b;
};

static bool spawn_worker(void* (*fn)(void*), int a, int b) {
    fd_pair* pair = static_cast<fd_pair*>(malloc(sizeof(fd_pair)));
    if (!pair) {
        close(a);
        close(b);
        return false;
    }
    pair->a = a;
    pair->b = b;
    g_worker_count.fetch_add(1, std::memory_order_acq_rel);
    pthread_t th;
    if (pthread_create(&th, nullptr, fn, pair) != 0) {
        if (g_worker_count.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            g_worker_cv.notify_all();
        }
        close(a);
        close(b);
        free(pair);
        return false;
    }
    pthread_detach(th);
    return true;
}

static void relay_tcp_pair(int a, int b, int idle_ms) {
    struct pollfd pfds[3];
    int closed_a = 0, closed_b = 0;
    char buf[16384];
    const int stop_fd = g_stop_pipe[0];
    while (!g_stop_relays.load(std::memory_order_acquire) && !(closed_a && closed_b)) {
        nfds_t nf = 0;
        if (!closed_a) {
            pfds[nf++] = {a, POLLIN, 0};
        }
        if (!closed_b) {
            pfds[nf++] = {b, POLLIN, 0};
        }
        if (nf == 0) break;
        const nfds_t io_nf = nf;
        if (stop_fd >= 0) {
            pfds[nf++] = {stop_fd, POLLIN, 0};
        }
        int r = poll(pfds, nf, idle_ms);
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (r == 0) break;
        if (stop_fd >= 0 && pfds[io_nf].revents != 0) break;
        for (nfds_t i = 0; i < io_nf; ++i) {
            int src = pfds[i].fd;
            int dst = (src == a) ? b : a;
            if (pfds[i].revents & (POLLIN | POLLHUP | POLLERR)) {
                ssize_t n = recv(src, buf, sizeof(buf), 0);
                if (n <= 0) {
                    if (n < 0 && errno == EINTR) continue;
                    if (src == a) {
                        closed_a = 1;
                        shutdown(b, SHUT_WR);
                    } else {
                        closed_b = 1;
                        shutdown(a, SHUT_WR);
                    }
                    continue;
                }
                if (write_all(dst, buf, static_cast<size_t>(n)) != 0) return;
            }
        }
    }
}

static void relay_scm_pair(int a, int b) {
    struct pollfd pfds[3];
    char buf[8192];
    char cbuf[CMSG_SPACE(sizeof(int) * 16)];
    const int stop_fd = g_stop_pipe[0];
    while (!g_stop_relays.load(std::memory_order_acquire)) {
        pfds[0] = {a, POLLIN, 0};
        pfds[1] = {b, POLLIN, 0};
        nfds_t nf = 2;
        if (stop_fd >= 0) pfds[nf++] = {stop_fd, POLLIN, 0};
        int r = poll(pfds, nf, -1);
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (stop_fd >= 0 && pfds[2].revents != 0) break;
        for (int i = 0; i < 2; ++i) {
            int src = (i == 0) ? a : b;
            int dst = (i == 0) ? b : a;
            if (!(pfds[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;

            struct iovec iov = {buf, sizeof(buf)};
            struct msghdr msg{};
            msg.msg_iov = &iov;
            msg.msg_iovlen = 1;
            msg.msg_control = cbuf;
            msg.msg_controllen = sizeof(cbuf);

            ssize_t n = recvmsg(src, &msg, MSG_CMSG_CLOEXEC);
            if (n <= 0) {
                if (n < 0 && errno == EINTR) continue;
                return;
            }

            int send_fds[16];
            int send_fd_count = 0;
            for (struct cmsghdr* cm = CMSG_FIRSTHDR(&msg); cm; cm = CMSG_NXTHDR(&msg, cm)) {
                if (cm->cmsg_level == SOL_SOCKET && cm->cmsg_type == SCM_RIGHTS) {
                    int cnt = static_cast<int>((cm->cmsg_len - CMSG_LEN(0)) / sizeof(int));
                    int* p = reinterpret_cast<int*>(CMSG_DATA(cm));
                    for (int k = 0; k < cnt && send_fd_count < 16; ++k) send_fds[send_fd_count++] = p[k];
                }
            }

            char out_cbuf[CMSG_SPACE(sizeof(int) * 16)];
            struct iovec oiov = {buf, static_cast<size_t>(n)};
            struct msghdr omsg{};
            omsg.msg_iov = &oiov;
            omsg.msg_iovlen = 1;
            if (send_fd_count > 0) {
                size_t fsz = static_cast<size_t>(send_fd_count) * sizeof(int);
                omsg.msg_control = out_cbuf;
                omsg.msg_controllen = CMSG_SPACE(fsz);
                memset(out_cbuf, 0, omsg.msg_controllen);
                struct cmsghdr* ocm = CMSG_FIRSTHDR(&omsg);
                ocm->cmsg_level = SOL_SOCKET;
                ocm->cmsg_type = SCM_RIGHTS;
                ocm->cmsg_len = CMSG_LEN(fsz);
                memcpy(CMSG_DATA(ocm), send_fds, fsz);
            }
            ssize_t sn = sendmsg(dst, &omsg, MSG_NOSIGNAL);
            for (int k = 0; k < send_fd_count; ++k) close(send_fds[k]);
            if (sn <= 0) return;
        }
    }
}

static void* vkcapture_worker(void* arg) {
    fd_pair* p = static_cast<fd_pair*>(arg);
    relay_scm_pair(p->a, p->b);
    close(p->a);
    close(p->b);
    free(p);
    if (g_worker_count.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        g_worker_cv.notify_all();
    }
    return nullptr;
}

static void* game_vkcapture_listener(void* arg) {
    (void)arg;
    int lfd = listen_abstract_unix("/com/obsproject/vkcapture", 8);
    if (lfd < 0) return nullptr;

    char spath[kSunPathMax];
    if (!build_sock_path(spath, sizeof(spath), "vkcapture.sock")) {
        close(lfd);
        return nullptr;
    }

    const int stop_fd = g_stop_pipe[0];
    while (!g_stop_relays.load(std::memory_order_acquire)) {
        struct pollfd pfds[2] = {
            {lfd, POLLIN, 0},
            {stop_fd, POLLIN, 0},
        };
        const nfds_t nf = (stop_fd >= 0) ? 2 : 1;
        const int pr = poll(pfds, nf, 200);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (stop_fd >= 0 && pfds[1].revents != 0) break;
        if (pr == 0 || !(pfds[0].revents & POLLIN)) continue;

        int client = accept4(lfd, nullptr, nullptr, SOCK_CLOEXEC);
        if (client < 0) {
            if (errno == EINTR) continue;
            break;
        }
        int host_fd = -1;
        for (int i = 0; i < 40 && !g_stop_relays.load(std::memory_order_acquire); ++i) {
            host_fd = connect_unix_path(spath, 0);
            if (host_fd >= 0) break;
            usleep(25000);
        }
        if (host_fd < 0) {
            close(client);
            continue;
        }
        spawn_worker(vkcapture_worker, client, host_fd);
    }
    close(lfd);
    return nullptr;
}

static void* tcp_worker(void* arg) {
    fd_pair* p = static_cast<fd_pair*>(arg);
    relay_tcp_pair(p->a, p->b, 60000);
    close(p->a);
    close(p->b);
    free(p);
    if (g_worker_count.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        g_worker_cv.notify_all();
    }
    return nullptr;
}

static void* game_http_listener(void* arg) {
    (void)arg;
    char spath[kSunPathMax];
    if (!build_sock_path(spath, sizeof(spath), "http-relay.sock")) {
        g_http_running.store(false);
        return nullptr;
    }
    int lfd = listen_unix_path(spath, 16);
    if (lfd < 0) {
        g_http_running.store(false);
        return nullptr;
    }

    const int stop_fd = g_stop_pipe[0];
    while (!g_stop_relays.load(std::memory_order_acquire) && g_http_target_port.load() > 0) {
        struct pollfd pfds[2] = {
            {lfd, POLLIN, 0},
            {stop_fd, POLLIN, 0},
        };
        const nfds_t nf = (stop_fd >= 0) ? 2 : 1;
        int pr = poll(pfds, nf, 200);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (stop_fd >= 0 && pfds[1].revents != 0) break;
        if (pr == 0 || !(pfds[0].revents & POLLIN)) continue;

        int host_conn = accept4(lfd, nullptr, nullptr, SOCK_CLOEXEC);
        if (host_conn < 0) continue;
        int port = g_http_target_port.load();
        int game_fd = (port >= 1024 && port <= 65535) ? connect_loopback(static_cast<uint16_t>(port)) : -1;
        if (game_fd < 0) {
            close(host_conn);
            continue;
        }
        spawn_worker(tcp_worker, host_conn, game_fd);
    }
    close(lfd);
    unlink(spath);
    g_http_running.store(false);
    return nullptr;
}

static void ensure_stop_pipe_locked() {
    if (g_stop_pipe[0] < 0 && !g_stop_relays.load(std::memory_order_acquire)) {
        if (pipe2(g_stop_pipe, O_CLOEXEC) != 0) {
            g_stop_pipe[0] = g_stop_pipe[1] = -1;
        }
    }
}

static void ensure_vk_listener_locked(int want) {
    if (want && !g_stop_relays.load(std::memory_order_acquire) && !g_vk_started.exchange(true)) {
        if (pthread_create(&g_vk_tid, nullptr, game_vkcapture_listener, nullptr) != 0) {
            g_vk_started.store(false);
        }
    }
}

static void ensure_http_listener_locked(int http_port) {
    const int normalized = (http_port >= 1024 && http_port <= 65535) ? http_port : 0;
    g_http_target_port.store(normalized);
    if (normalized > 0 && !g_stop_relays.load(std::memory_order_acquire) && !g_http_running.load()) {
        if (g_http_thread_joinable.exchange(false)) {
            pthread_join(g_http_tid, nullptr);
        }
        g_http_running.store(true);
        if (pthread_create(&g_http_tid, nullptr, game_http_listener, nullptr) == 0) {
            g_http_thread_joinable.store(true);
        } else {
            g_http_running.store(false);
        }
    }
}

static bool send_ctrl_cmd_locked(const char* cmd) {
    char spath[kSunPathMax];
    if (!build_sock_path(spath, sizeof(spath), "ctrl.sock")) return false;
    int fd = -1;
    for (int i = 0; i < 40 && !g_stop_relays.load(std::memory_order_acquire); ++i) {
        fd = connect_unix_path(spath, 0);
        if (fd >= 0) break;
        if (errno != ENOENT && errno != ECONNREFUSED) break;
        usleep(25000);
    }
    if (fd < 0) return false;
    const size_t n = strlen(cmd);
    const bool wrote = write_all(fd, cmd, n) == 0;
    char reply[32] = {0};
    if (wrote) {
        struct pollfd pfd = {fd, POLLIN, 0};
        if (poll(&pfd, 1, 2000) > 0) {
            ssize_t ignored = recv(fd, reply, sizeof(reply) - 1, 0);
            (void)ignored;
        }
    }
    close(fd);
    return wrote && strncmp(reply, "OK", 2) == 0;
}

extern "C" void chaos_bridge_register_ensure(const char* (*fn)(int vkcapture_wanted)) {
    try {
        std::lock_guard<std::mutex> lk(g_state_mx);
        g_ensure_fn = fn;
    } catch (...) {
    }
}

extern "C" const char* chaos_bridge_dir(void) {
    return g_bridge_dir;
}

extern "C" int chaos_bridge_connect_twitch(void) {
    try {
        char spath[kSunPathMax];
        if (!build_sock_path(spath, sizeof(spath), "twitch.sock")) return -1;
        for (int i = 0; i < 10 && !g_stop_relays.load(std::memory_order_acquire); ++i) {
            int fd = connect_unix_path(spath, 0);
            if (fd >= 0) return fd;
            if (errno != ENOENT && errno != ECONNREFUSED) break;
            usleep(20000);
        }
        return -1;
    } catch (...) {
        return -1;
    }
}

extern "C" int chaos_bridge_connect_proxy(void) {
    try {
        char spath[kSunPathMax];
        if (!build_sock_path(spath, sizeof(spath), "proxy.sock")) return -1;
        for (int i = 0; i < 15 && !g_stop_relays.load(std::memory_order_acquire); ++i) {
            int fd = connect_unix_path(spath, 1);
            if (fd >= 0) return fd;
            if (errno != ENOENT && errno != ECONNREFUSED) break;
            usleep(20000);
        }
        return -1;
    } catch (...) {
        return -1;
    }
}

extern "C" void chaos_bridge_start_game_relays(const char* dir, int vkcapture_wanted, int http_port) {
    try {
        std::lock_guard<std::mutex> lk(g_state_mx);
        if (!dir || !dir[0] || strlen(dir) > kBridgeDirMax) return;
        g_stop_relays.store(false, std::memory_order_release);
        ensure_stop_pipe_locked();
        snprintf(g_bridge_dir, sizeof(g_bridge_dir), "%s", dir);
        ensure_vk_listener_locked(vkcapture_wanted);
        ensure_http_listener_locked(http_port);
    } catch (...) {
    }
}

extern "C" void chaos_bridge_set_state(int vkcapture_wanted, int twitch_wanted, int http_port,
                                       int github_wanted, const char* owncast_host, int owncast_port) {
    try {
        const char* (*ensure_fn)(int) = nullptr;
        {
            std::lock_guard<std::mutex> lk(g_state_mx);
            if (g_stop_relays.load(std::memory_order_acquire)) return;
            ensure_fn = g_ensure_fn;
        }

        const std::string oc_host = (owncast_host && owncast_host[0]) ? owncast_host : "-";
        const int oc_port = (oc_host != "-" && owncast_port >= 1 && owncast_port <= 65535) ? owncast_port : 0;
        const int hport = (http_port >= 1024 && http_port <= 65535) ? http_port : 0;
        const int vk = vkcapture_wanted ? 1 : 0;
        const int tw = twitch_wanted ? 1 : 0;
        const int gh = github_wanted ? 1 : 0;
        const bool any_wanted = (vk != 0) || (tw != 0) || (hport > 0) || (gh != 0) || (oc_port > 0);

        {
            std::lock_guard<std::mutex> lk(g_state_mx);
            if (!g_bridge_dir[0]) {
                if (!any_wanted || !ensure_fn) return;
            }
        }
        if (!g_bridge_dir[0] && any_wanted && ensure_fn) {
            const char* started_dir = ensure_fn(vk);
            if (!started_dir || !started_dir[0]) return;
        }

        std::lock_guard<std::mutex> lk(g_state_mx);
        if (!g_bridge_dir[0] || g_stop_relays.load(std::memory_order_acquire)) return;

        ensure_vk_listener_locked(vk);
        ensure_http_listener_locked(hport);

        char cmd[512];
        if (g_sent_vk != vk) {
            snprintf(cmd, sizeof(cmd), "VKCAPTURE %d\n", vk);
            if (send_ctrl_cmd_locked(cmd)) g_sent_vk = vk;
        }
        if (g_sent_tw != tw) {
            snprintf(cmd, sizeof(cmd), "TWITCH %d\n", tw);
            if (send_ctrl_cmd_locked(cmd)) g_sent_tw = tw;
        }
        if (g_sent_http != hport) {
            snprintf(cmd, sizeof(cmd), "HTTP %d\n", hport);
            if (send_ctrl_cmd_locked(cmd)) g_sent_http = hport;
        }
        if (g_sent_gh != gh || g_sent_oc_host != oc_host || g_sent_oc_port != oc_port) {
            snprintf(cmd, sizeof(cmd), "PROXY %d %s %d\n", gh, oc_host.c_str(), oc_port);
            if (send_ctrl_cmd_locked(cmd)) {
                g_sent_gh = gh;
                g_sent_oc_host = oc_host;
                g_sent_oc_port = oc_port;
            }
        }
    } catch (...) {
    }
}

extern "C" void chaos_bridge_stop_game_relays(void) {
    try {
        bool join_vk = false;
        pthread_t vk_tid{};
        bool join_http = false;
        pthread_t http_tid{};
        {
            std::lock_guard<std::mutex> lk(g_state_mx);
            g_stop_relays.store(true, std::memory_order_release);
            g_http_target_port.store(0, std::memory_order_release);
            if (g_stop_pipe[1] >= 0) {
                close(g_stop_pipe[1]);
                g_stop_pipe[1] = -1;
            }
            if (g_vk_started.exchange(false)) {
                join_vk = true;
                vk_tid = g_vk_tid;
            }
            if (g_http_thread_joinable.exchange(false)) {
                join_http = true;
                http_tid = g_http_tid;
            }
        }
        if (join_vk) pthread_join(vk_tid, nullptr);
        if (join_http) pthread_join(http_tid, nullptr);

        {
            std::unique_lock<std::mutex> wlk(g_worker_mx);
            g_worker_cv.wait_for(wlk, std::chrono::seconds(2), [] {
                return g_worker_count.load(std::memory_order_acquire) == 0;
            });
        }

        std::lock_guard<std::mutex> lk(g_state_mx);
        if (g_stop_pipe[0] >= 0) {
            close(g_stop_pipe[0]);
            g_stop_pipe[0] = -1;
        }
        g_bridge_dir[0] = '\0';
        g_sent_vk = g_sent_tw = g_sent_http = g_sent_gh = -1;
        g_sent_oc_host.clear();
        g_sent_oc_port = -1;
    } catch (...) {
    }
}
