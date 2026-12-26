/*
 * Title-side socket relay helpers for PengVIn's CLONE_NEWNET namespace.
 *
 * Exposes NO generic TCP proxy on 127.0.0.1 inside the title network namespace:
 * outbound allowlisted HTTPS requests connect directly in-process over AF_UNIX to
 * $DIR/proxy.sock via libcurl's CURLOPT_OPENSOCKETFUNCTION, and Twitch/vkcapture/fallback
 * HTTP listeners are started strictly on demand.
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
#include <mutex>
#include <string>

static std::mutex g_state_mx;
static char g_bridge_dir[256] = {0};
static const char* (*g_ensure_fn)(int vkcapture_wanted) = nullptr;

static std::atomic<bool> g_vk_started{false};
static std::atomic<bool> g_http_running{false};
static std::atomic<int> g_http_target_port{0};
static pthread_t g_http_tid{};

static int g_sent_vk = -1;
static int g_sent_tw = -1;
static int g_sent_http = -1;
static int g_sent_gh = -1;
static std::string g_sent_oc_host;
static int g_sent_oc_port = -1;

extern "C" void chaos_bridge_register_ensure(const char* (*fn)(int vkcapture_wanted)) {
    std::lock_guard<std::mutex> lk(g_state_mx);
    g_ensure_fn = fn;
}

extern "C" const char* chaos_bridge_dir(void) {
    return g_bridge_dir;
}

static int connect_unix_path(const char* path, int nonblock) {
    if (!path || !path[0]) return -1;
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (strlen(path) >= sizeof(addr.sun_path)) {
        close(fd);
        return -1;
    }
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);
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

extern "C" int chaos_bridge_connect_twitch(void) {
    if (!g_bridge_dir[0]) return -1;
    char spath[300];
    snprintf(spath, sizeof(spath), "%s/twitch.sock", g_bridge_dir);
    for (int i = 0; i < 10; ++i) {
        int fd = connect_unix_path(spath, 0);
        if (fd >= 0) return fd;
        if (errno != ENOENT && errno != ECONNREFUSED) break;
        usleep(20000);
    }
    return -1;
}

extern "C" int chaos_bridge_connect_proxy(void) {
    if (!g_bridge_dir[0]) return -1;
    char spath[300];
    snprintf(spath, sizeof(spath), "%s/proxy.sock", g_bridge_dir);
    for (int i = 0; i < 15; ++i) {
        int fd = connect_unix_path(spath, 1);
        if (fd >= 0) return fd;
        if (errno != ENOENT && errno != ECONNREFUSED) break;
        usleep(20000);
    }
    return -1;
}

static int listen_abstract_unix(const char* name, int backlog) {
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    addr.sun_path[0] = '\0';
    size_t nlen = strlen(name);
    if (nlen + 1 > sizeof(addr.sun_path)) {
        close(fd);
        return -1;
    }
    memcpy(addr.sun_path + 1, name, nlen);
    socklen_t slen = static_cast<socklen_t>(offsetof(struct sockaddr_un, sun_path) + 1 + nlen);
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
    if (strlen(path) >= sizeof(addr.sun_path)) {
        close(fd);
        return -1;
    }
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);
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

static void relay_tcp_pair(int a, int b, int idle_ms) {
    struct pollfd pfds[2];
    int closed_a = 0, closed_b = 0;
    char buf[16384];
    while (!(closed_a && closed_b)) {
        nfds_t nf = 0;
        if (!closed_a) pfds[nf++] = {a, POLLIN, 0};
        if (!closed_b) pfds[nf++] = {b, POLLIN, 0};
        if (nf == 0) break;
        int r = poll(pfds, nf, idle_ms);
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (r == 0) break;
        for (nfds_t i = 0; i < nf; ++i) {
            int src = pfds[i].fd;
            int dst = (src == a) ? b : a;
            if (pfds[i].revents & (POLLIN | POLLHUP | POLLERR)) {
                ssize_t n = recv(src, buf, sizeof(buf), 0);
                if (n <= 0) {
                    if (n < 0 && errno == EINTR) continue;
                    if (src == a) { closed_a = 1; shutdown(b, SHUT_WR); }
                    else { closed_b = 1; shutdown(a, SHUT_WR); }
                    continue;
                }
                if (write_all(dst, buf, static_cast<size_t>(n)) != 0) return;
            }
        }
    }
}

static void relay_scm_pair(int a, int b) {
    struct pollfd pfds[2];
    char buf[8192];
    char cbuf[CMSG_SPACE(sizeof(int) * 16)];
    for (;;) {
        pfds[0] = {a, POLLIN, 0};
        pfds[1] = {b, POLLIN, 0};
        int r = poll(pfds, 2, -1);
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }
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
    return nullptr;
}

static void* game_vkcapture_listener(void* arg) {
    (void)arg;
    int lfd = listen_abstract_unix("/com/obsproject/vkcapture", 8);
    if (lfd < 0) return nullptr;

    char spath[300];
    snprintf(spath, sizeof(spath), "%s/vkcapture.sock", g_bridge_dir);

    for (;;) {
        int client = accept4(lfd, nullptr, nullptr, SOCK_CLOEXEC);
        if (client < 0) {
            if (errno == EINTR) continue;
            break;
        }
        int host_fd = -1;
        for (int i = 0; i < 40; ++i) {
            host_fd = connect_unix_path(spath, 0);
            if (host_fd >= 0) break;
            usleep(25000);
        }
        if (host_fd < 0) { close(client); continue; }
        fd_pair* pair = static_cast<fd_pair*>(malloc(sizeof(fd_pair)));
        if (!pair) { close(client); close(host_fd); continue; }
        pair->a = client;
        pair->b = host_fd;
        pthread_t th;
        if (pthread_create(&th, nullptr, vkcapture_worker, pair) == 0) pthread_detach(th);
        else { close(client); close(host_fd); free(pair); }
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
    return nullptr;
}

static void* game_http_listener(void* arg) {
    (void)arg;
    char spath[300];
    snprintf(spath, sizeof(spath), "%s/http-relay.sock", g_bridge_dir);
    int lfd = listen_unix_path(spath, 16);
    if (lfd < 0) { g_http_running.store(false); return nullptr; }

    while (g_http_target_port.load() > 0) {
        struct pollfd pfd = {lfd, POLLIN, 0};
        int pr = poll(&pfd, 1, 200);
        if (pr < 0) { if (errno == EINTR) continue; break; }
        if (pr == 0 || !(pfd.revents & POLLIN)) continue;

        int host_conn = accept4(lfd, nullptr, nullptr, SOCK_CLOEXEC);
        if (host_conn < 0) continue;
        int port = g_http_target_port.load();
        int game_fd = (port >= 1024 && port <= 65535) ? connect_loopback(static_cast<uint16_t>(port)) : -1;
        if (game_fd < 0) { close(host_conn); continue; }
        fd_pair* pair = static_cast<fd_pair*>(malloc(sizeof(fd_pair)));
        if (!pair) { close(host_conn); close(game_fd); continue; }
        pair->a = host_conn;
        pair->b = game_fd;
        pthread_t th;
        if (pthread_create(&th, nullptr, tcp_worker, pair) == 0) pthread_detach(th);
        else { close(host_conn); close(game_fd); free(pair); }
    }
    close(lfd);
    unlink(spath);
    g_http_running.store(false);
    return nullptr;
}

static void ensure_vk_listener_locked(int want) {
    if (want && !g_vk_started.exchange(true)) {
        pthread_t th;
        if (pthread_create(&th, nullptr, game_vkcapture_listener, nullptr) == 0) pthread_detach(th);
        else g_vk_started.store(false);
    }
}

static void ensure_http_listener_locked(int http_port) {
    int normalized = (http_port >= 1024 && http_port <= 65535) ? http_port : 0;
    g_http_target_port.store(normalized);
    if (normalized > 0 && !g_http_running.load()) {
        g_http_running.store(true);
        if (pthread_create(&g_http_tid, nullptr, game_http_listener, nullptr) == 0) pthread_detach(g_http_tid);
        else g_http_running.store(false);
    }
}

static bool send_ctrl_cmd_locked(const char* cmd) {
    if (!g_bridge_dir[0]) return false;
    char spath[300];
    snprintf(spath, sizeof(spath), "%s/ctrl.sock", g_bridge_dir);
    int fd = -1;
    for (int i = 0; i < 40; ++i) {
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

extern "C" void chaos_bridge_start_game_relays(const char* dir, int vkcapture_wanted, int http_port) {
    std::lock_guard<std::mutex> lk(g_state_mx);
    if (!dir || !dir[0] || strlen(dir) >= sizeof(g_bridge_dir)) return;
    snprintf(g_bridge_dir, sizeof(g_bridge_dir), "%s", dir);
    ensure_vk_listener_locked(vkcapture_wanted);
    ensure_http_listener_locked(http_port);
}

extern "C" void chaos_bridge_set_state(int vkcapture_wanted, int twitch_wanted, int http_port,
                                       int github_wanted, const char* owncast_host, int owncast_port) {
    const char* (*ensure_fn)(int) = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_state_mx);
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
    if (!g_bridge_dir[0]) return;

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
}
