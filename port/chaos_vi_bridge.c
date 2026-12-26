/*
 * Host-network namespace bridge for Chaos VI under PengVIn.
 *
 * PengVIn spawns this helper in the host network namespace via host.programs().start()
 * with network = true. It stays dormant except for $DIR/ctrl.sock (0600 inside 0700 dir)
 * and --vkcapture when requested, enabling individual relays strictly on demand:
 *
 *   vkcapture.sock  -> host @/com/obsproject/vkcapture (SCM_RIGHTS DMA-BUF fds)
 *   twitch.sock     -> irc.chat.twitch.tv:6667 (public IP validation, timeout, cap)
 *   http-relay.sock <- host 127.0.0.1:<port> (single configured fallback port)
 *   proxy.sock      -> HTTPS CONNECT allowlist ONLY:
 *                      api.github.com:443, raw.githubusercontent.com:443,
 *                      plus explicitly configured Owncast host:port.
 *
 * Exits cleanly when stdin (keepalive pipe from PengVIn / libchaos_vi.so) hits EOF.
 */

#define _GNU_SOURCE
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

#define CONNECT_TIMEOUT_MS 10000
#define HTTP_IDLE_TIMEOUT_MS 60000
#define PROXY_IDLE_TIMEOUT_MS 120000
#define TWITCH_IDLE_TIMEOUT_MS 360000
#define CTRL_IO_TIMEOUT_MS 2000

#define MAX_TOTAL_CONNS 32
#define MAX_VK_CONNS 8
#define MAX_HTTP_CONNS 16
#define MAX_TWITCH_CONNS 4
#define MAX_PROXY_CONNS 16

#define BRIDGE_SUN_PATH_MAX (sizeof(((struct sockaddr_un *)0)->sun_path))
#define BRIDGE_DIR_MAX 88

static char g_dir[BRIDGE_SUN_PATH_MAX];
static atomic_int g_stop_all = 0;
static atomic_int g_active_total = 0;
static atomic_int g_active_vk = 0;
static atomic_int g_active_http = 0;
static atomic_int g_active_twitch = 0;
static atomic_int g_active_proxy = 0;

static pthread_mutex_t g_cfg_mx = PTHREAD_MUTEX_INITIALIZER;
static int g_allow_github = 0;
static char g_owncast_host[256] = {0};
static uint16_t g_owncast_port = 0;
static int g_owncast_allow_private = 0;

struct svc_ctrl {
    pthread_mutex_t mx;
    int running;
    int stop_pipe[2];
    int param;
    pthread_t tid;
};

static struct svc_ctrl g_svc_vk = {.mx = PTHREAD_MUTEX_INITIALIZER, .stop_pipe = {-1, -1}};
static struct svc_ctrl g_svc_tw = {.mx = PTHREAD_MUTEX_INITIALIZER, .stop_pipe = {-1, -1}};
static struct svc_ctrl g_svc_ht = {.mx = PTHREAD_MUTEX_INITIALIZER, .stop_pipe = {-1, -1}};
static struct svc_ctrl g_svc_px = {.mx = PTHREAD_MUTEX_INITIALIZER, .stop_pipe = {-1, -1}};

static int sock_path(char *dst, size_t cap, const char *name) {
    size_t dlen = strlen(g_dir);
    size_t nlen = strlen(name);
    size_t max_cap = cap < BRIDGE_SUN_PATH_MAX ? cap : BRIDGE_SUN_PATH_MAX;
    if (dlen + 1 + nlen >= max_cap) {
        if (cap > 0) dst[0] = '\0';
        return -1;
    }
    memcpy(dst, g_dir, dlen);
    dst[dlen] = '/';
    memcpy(dst + dlen + 1, name, nlen + 1);
    return 0;
}

static int verify_private_dir(const char *path) {
    struct stat st;
    if (lstat(path, &st) != 0) return 0;
    if (!S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) return 0;
    if (st.st_uid != geteuid()) return 0;
    if ((st.st_mode & 0777) != 0700) {
        if (chmod(path, 0700) != 0) return 0;
    }
    return 1;
}

static int peer_uid_matches(int fd) {
    struct ucred cred;
    socklen_t len = sizeof(cred);
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0) return 0;
    return cred.uid == geteuid();
}

static int set_nonblock(int fd, int on) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return -1;
    return fcntl(fd, F_SETFL, on ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK));
}

static int write_all(int fd, const void *buf, size_t len) {
    const uint8_t *p = (const uint8_t *)buf;
    size_t off = 0;
    while (off < len) {
        ssize_t w = send(fd, p + off, len - off, MSG_NOSIGNAL);
        if (w < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                struct pollfd pfd = {.fd = fd, .events = POLLOUT};
                if (poll(&pfd, 1, 5000) <= 0) return -1;
                continue;
            }
            return -1;
        }
        if (w == 0) return -1;
        off += (size_t)w;
    }
    return 0;
}

static int try_acquire_slot(atomic_int *sub, int sub_cap) {
    int tot = atomic_load(&g_active_total);
    while (tot < MAX_TOTAL_CONNS) {
        if (atomic_compare_exchange_weak(&g_active_total, &tot, tot + 1)) {
            int s = atomic_load(sub);
            while (s < sub_cap) {
                if (atomic_compare_exchange_weak(sub, &s, s + 1)) return 1;
            }
            atomic_fetch_sub(&g_active_total, 1);
            return 0;
        }
    }
    return 0;
}

static void release_slot(atomic_int *sub) {
    atomic_fetch_sub(sub, 1);
    atomic_fetch_sub(&g_active_total, 1);
}

static int listen_unix_path(const char *path, int backlog) {
    unlink(path);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    if (strlen(path) >= sizeof(addr.sun_path)) {
        close(fd);
        return -1;
    }
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);
    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close(fd);
        return -1;
    }
    chmod(path, 0600);
    if (listen(fd, backlog) != 0) {
        close(fd);
        unlink(path);
        return -1;
    }
    return fd;
}

static int connect_unix_path(const char *path) {
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    if (strlen(path) >= sizeof(addr.sun_path)) {
        close(fd);
        return -1;
    }
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int connect_abstract_unix(const char *name) {
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    addr.sun_path[0] = '\0';
    size_t nlen = strlen(name);
    if (nlen + 1 > sizeof(addr.sun_path)) {
        close(fd);
        return -1;
    }
    memcpy(addr.sun_path + 1, name, nlen);
    socklen_t slen = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + 1 + nlen);
    if (connect(fd, (struct sockaddr *)&addr, slen) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int listen_host_loopback(uint16_t port) {
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(fd, 16) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int is_ipv4_allowed(uint32_t ip_host, int allow_private) {
    uint8_t b0 = (uint8_t)(ip_host >> 24);
    uint8_t b1 = (uint8_t)(ip_host >> 16);
    if (b0 == 0) return 0;                  /* 0.0.0.0/8 */
    if ((ip_host & 0xF0000000u) == 0xE0000000u) return 0; /* 224.0.0.0/4 multicast */
    if ((ip_host & 0xF0000000u) == 0xF0000000u) return 0; /* 240.0.0.0/4 reserved */
    if (allow_private) return 1;
    if (b0 == 127) return 0;                /* 127.0.0.0/8 loopback */
    if (b0 == 10) return 0;                 /* 10.0.0.0/8 */
    if (b0 == 172 && b1 >= 16 && b1 <= 31) return 0; /* 172.16.0.0/12 */
    if (b0 == 192 && b1 == 168) return 0;   /* 192.168.0.0/16 */
    if (b0 == 169 && b1 == 254) return 0;   /* 169.254.0.0/16 link-local */
    if (b0 == 100 && (b1 >= 64 && b1 <= 127)) return 0; /* 100.64.0.0/10 CGNAT */
    if ((ip_host & 0xFFFFFF00u) == 0xC0000000u) return 0; /* 192.0.0.0/24 */
    if ((ip_host & 0xFFFFFF00u) == 0xC0000200u) return 0; /* 192.0.2.0/24 TEST-NET-1 */
    if ((ip_host & 0xFFFE0000u) == 0xC6120000u) return 0; /* 198.18.0.0/15 benchmark */
    if ((ip_host & 0xFFFFFF00u) == 0xC6336400u) return 0; /* 198.51.100.0/24 TEST-NET-2 */
    if ((ip_host & 0xFFFFFF00u) == 0xCB007100u) return 0; /* 203.0.113.0/24 TEST-NET-3 */
    return 1;
}

static int is_allowed_remote_sa(const struct sockaddr *sa, int allow_private) {
    if (!sa) return 0;
    if (sa->sa_family == AF_INET) {
        const struct sockaddr_in *sin = (const struct sockaddr_in *)sa;
        return is_ipv4_allowed(ntohl(sin->sin_addr.s_addr), allow_private);
    }
    if (sa->sa_family == AF_INET6) {
        const struct sockaddr_in6 *sin6 = (const struct sockaddr_in6 *)sa;
        const uint8_t *b = sin6->sin6_addr.s6_addr;
        if (IN6_IS_ADDR_UNSPECIFIED(&sin6->sin6_addr) || IN6_IS_ADDR_MULTICAST(&sin6->sin6_addr)) {
            return 0;
        }
        if (IN6_IS_ADDR_V4MAPPED(&sin6->sin6_addr)) {
            uint32_t v4 = ((uint32_t)b[12] << 24) | ((uint32_t)b[13] << 16) |
                          ((uint32_t)b[14] << 8) | (uint32_t)b[15];
            return is_ipv4_allowed(v4, allow_private);
        }
        /* Reject ::/96 IPv4-compatible addresses as well. */
        int all_zero_96 = 1;
        for (int i = 0; i < 12; ++i) {
            if (b[i] != 0) {
                all_zero_96 = 0;
                break;
            }
        }
        if (all_zero_96) return 0;
        if (allow_private) return 1;
        if (IN6_IS_ADDR_LOOPBACK(&sin6->sin6_addr)) return 0;
        if (IN6_IS_ADDR_LINKLOCAL(&sin6->sin6_addr)) return 0;
        if (IN6_IS_ADDR_SITELOCAL(&sin6->sin6_addr)) return 0;
        if ((b[0] & 0xFE) == 0xFC) return 0; /* fc00::/7 ULA */
        return 1;
    }
    return 0;
}

static int connect_host_validated(const char *host, const char *port, int allow_private, int timeout_ms) {
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo *res = NULL;
    if (getaddrinfo(host, port, &hints, &res) != 0 || !res) return -1;

    int out_fd = -1;
    for (struct addrinfo *a = res; a != NULL; a = a->ai_next) {
        if (!is_allowed_remote_sa(a->ai_addr, allow_private)) continue;

        int fd = socket(a->ai_family, a->ai_socktype | SOCK_CLOEXEC, a->ai_protocol);
        if (fd < 0) continue;
        if (set_nonblock(fd, 1) != 0) {
            close(fd);
            continue;
        }
        int rc = connect(fd, a->ai_addr, a->ai_addrlen);
        if (rc != 0 && errno != EINPROGRESS) {
            close(fd);
            continue;
        }
        if (rc != 0) {
            struct pollfd pfd = {.fd = fd, .events = POLLOUT};
            int pr = poll(&pfd, 1, timeout_ms);
            if (pr <= 0) {
                close(fd);
                continue;
            }
            int so_err = 0;
            socklen_t slen = sizeof(so_err);
            if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &slen) != 0 || so_err != 0) {
                close(fd);
                continue;
            }
        }
        set_nonblock(fd, 0);
        out_fd = fd;
        break;
    }
    freeaddrinfo(res);
    return out_fd;
}

struct relay_fds {
    int a;
    int b;
    int idle_timeout_ms;
    atomic_int *slot_counter;
};

static void relay_tcp_pair(int a, int b, int idle_timeout_ms) {
    struct pollfd pfds[2];
    int closed_a = 0, closed_b = 0;
    char buf[16384];

    while (!atomic_load(&g_stop_all) && !(closed_a && closed_b)) {
        nfds_t nf = 0;
        if (!closed_a) {
            pfds[nf].fd = a;
            pfds[nf].events = POLLIN;
            pfds[nf].revents = 0;
            ++nf;
        }
        if (!closed_b) {
            pfds[nf].fd = b;
            pfds[nf].events = POLLIN;
            pfds[nf].revents = 0;
            ++nf;
        }
        if (nf == 0) break;

        int r = poll(pfds, nf, idle_timeout_ms);
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (r == 0) break; /* idle timeout */

        for (nfds_t i = 0; i < nf; ++i) {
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
                if (write_all(dst, buf, (size_t)n) != 0) return;
            }
        }
    }
}

/* ---- Service A: vkcapture SCM_RIGHTS FD relay ---- */
static void relay_scm_pair(int a, int b) {
    struct pollfd pfds[2];
    char buf[8192];
    char cbuf[CMSG_SPACE(sizeof(int) * 16)];

    while (!atomic_load(&g_stop_all)) {
        pfds[0].fd = a;
        pfds[0].events = POLLIN;
        pfds[0].revents = 0;
        pfds[1].fd = b;
        pfds[1].events = POLLIN;
        pfds[1].revents = 0;
        int r = poll(pfds, 2, -1);
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }
        for (int i = 0; i < 2; ++i) {
            int src = (i == 0) ? a : b;
            int dst = (i == 0) ? b : a;
            if (!(pfds[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;

            struct iovec iov = {.iov_base = buf, .iov_len = sizeof(buf)};
            struct msghdr msg;
            memset(&msg, 0, sizeof(msg));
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
            for (struct cmsghdr *cm = CMSG_FIRSTHDR(&msg); cm; cm = CMSG_NXTHDR(&msg, cm)) {
                if (cm->cmsg_level == SOL_SOCKET && cm->cmsg_type == SCM_RIGHTS) {
                    int cnt = (int)((cm->cmsg_len - CMSG_LEN(0)) / sizeof(int));
                    int *p = (int *)CMSG_DATA(cm);
                    for (int k = 0; k < cnt && send_fd_count < 16; ++k) {
                        send_fds[send_fd_count++] = p[k];
                    }
                }
            }

            char out_cbuf[CMSG_SPACE(sizeof(int) * 16)];
            struct iovec oiov = {.iov_base = buf, .iov_len = (size_t)n};
            struct msghdr omsg;
            memset(&omsg, 0, sizeof(omsg));
            omsg.msg_iov = &oiov;
            omsg.msg_iovlen = 1;
            if (send_fd_count > 0) {
                size_t fsz = (size_t)send_fd_count * sizeof(int);
                omsg.msg_control = out_cbuf;
                omsg.msg_controllen = CMSG_SPACE(fsz);
                memset(out_cbuf, 0, omsg.msg_controllen);
                struct cmsghdr *ocm = CMSG_FIRSTHDR(&omsg);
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

static void *vkcapture_worker(void *arg) {
    struct relay_fds *r = (struct relay_fds *)arg;
    relay_scm_pair(r->a, r->b);
    close(r->a);
    close(r->b);
    free(r);
    release_slot(&g_active_vk);
    return NULL;
}

static void *vkcapture_server(void *arg) {
    struct svc_ctrl *svc = (struct svc_ctrl *)arg;
    char spath[BRIDGE_SUN_PATH_MAX];
    if (sock_path(spath, sizeof(spath), "vkcapture.sock") != 0) return NULL;
    int lfd = listen_unix_path(spath, 8);
    if (lfd < 0) return NULL;

    int stop_fd = svc->stop_pipe[0];
    while (!atomic_load(&g_stop_all)) {
        struct pollfd pfds[2] = {
            {.fd = lfd, .events = POLLIN},
            {.fd = stop_fd, .events = POLLIN},
        };
        int pr = poll(pfds, 2, -1);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pfds[1].revents) break;
        if (!(pfds[0].revents & POLLIN)) continue;

        int cfd = accept4(lfd, NULL, NULL, SOCK_CLOEXEC);
        if (cfd < 0) continue;
        if (!peer_uid_matches(cfd) || !try_acquire_slot(&g_active_vk, MAX_VK_CONNS)) {
            close(cfd);
            continue;
        }
        int host_fd = connect_abstract_unix("/com/obsproject/vkcapture");
        if (host_fd < 0) {
            close(cfd);
            release_slot(&g_active_vk);
            continue;
        }
        struct relay_fds *r = (struct relay_fds *)malloc(sizeof(*r));
        if (!r) {
            close(cfd);
            close(host_fd);
            release_slot(&g_active_vk);
            continue;
        }
        r->a = cfd;
        r->b = host_fd;
        r->idle_timeout_ms = -1;
        r->slot_counter = &g_active_vk;
        pthread_t th;
        if (pthread_create(&th, NULL, vkcapture_worker, r) == 0) pthread_detach(th);
        else {
            close(cfd);
            close(host_fd);
            free(r);
            release_slot(&g_active_vk);
        }
    }
    close(lfd);
    unlink(spath);
    return NULL;
}

/* ---- Generic relay worker (HTTP + Twitch) ---- */
static void *tcp_relay_worker(void *arg) {
    struct relay_fds *r = (struct relay_fds *)arg;
    relay_tcp_pair(r->a, r->b, r->idle_timeout_ms);
    close(r->a);
    close(r->b);
    atomic_int *slot = r->slot_counter;
    free(r);
    release_slot(slot);
    return NULL;
}

/* ---- Service B: Host 127.0.0.1:<port> fallback HTTP/WebSocket relay (single configured port) ---- */
static void *http_server(void *arg) {
    struct svc_ctrl *svc = (struct svc_ctrl *)arg;
    uint16_t port = (uint16_t)svc->param;
    if (port < 1024) return NULL;

    int lfd = listen_host_loopback(port);
    if (lfd < 0) return NULL;

    char relay_sock[BRIDGE_SUN_PATH_MAX];
    if (sock_path(relay_sock, sizeof(relay_sock), "http-relay.sock") != 0) {
        close(lfd);
        return NULL;
    }

    int stop_fd = svc->stop_pipe[0];
    while (!atomic_load(&g_stop_all)) {
        struct pollfd pfds[2] = {
            {.fd = lfd, .events = POLLIN},
            {.fd = stop_fd, .events = POLLIN},
        };
        int pr = poll(pfds, 2, -1);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pfds[1].revents) break;
        if (!(pfds[0].revents & POLLIN)) continue;

        int host_client = accept4(lfd, NULL, NULL, SOCK_CLOEXEC);
        if (host_client < 0) continue;
        if (!try_acquire_slot(&g_active_http, MAX_HTTP_CONNS)) {
            close(host_client);
            continue;
        }
        int game_fd = connect_unix_path(relay_sock);
        if (game_fd < 0) {
            close(host_client);
            release_slot(&g_active_http);
            continue;
        }
        struct relay_fds *r = (struct relay_fds *)malloc(sizeof(*r));
        if (!r) {
            close(host_client);
            close(game_fd);
            release_slot(&g_active_http);
            continue;
        }
        r->a = host_client;
        r->b = game_fd;
        r->idle_timeout_ms = HTTP_IDLE_TIMEOUT_MS;
        r->slot_counter = &g_active_http;
        pthread_t th;
        if (pthread_create(&th, NULL, tcp_relay_worker, r) == 0) pthread_detach(th);
        else {
            close(host_client);
            close(game_fd);
            free(r);
            release_slot(&g_active_http);
        }
    }
    close(lfd);
    return NULL;
}

/* ---- Service C: Twitch IRC relay (strictly irc.chat.twitch.tv:6667, public IPs only) ---- */
static void *twitch_connect_worker(void *arg) {
    int cfd = (int)(intptr_t)arg;
    int tw = connect_host_validated("irc.chat.twitch.tv", "6667", 0, CONNECT_TIMEOUT_MS);
    if (tw < 0) {
        close(cfd);
        release_slot(&g_active_twitch);
        return NULL;
    }
    relay_tcp_pair(cfd, tw, TWITCH_IDLE_TIMEOUT_MS);
    close(cfd);
    close(tw);
    release_slot(&g_active_twitch);
    return NULL;
}

static void *twitch_server(void *arg) {
    struct svc_ctrl *svc = (struct svc_ctrl *)arg;
    char spath[BRIDGE_SUN_PATH_MAX];
    if (sock_path(spath, sizeof(spath), "twitch.sock") != 0) return NULL;
    int lfd = listen_unix_path(spath, 8);
    if (lfd < 0) return NULL;

    int stop_fd = svc->stop_pipe[0];
    while (!atomic_load(&g_stop_all)) {
        struct pollfd pfds[2] = {
            {.fd = lfd, .events = POLLIN},
            {.fd = stop_fd, .events = POLLIN},
        };
        int pr = poll(pfds, 2, -1);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pfds[1].revents) break;
        if (!(pfds[0].revents & POLLIN)) continue;

        int cfd = accept4(lfd, NULL, NULL, SOCK_CLOEXEC);
        if (cfd < 0) continue;
        if (!peer_uid_matches(cfd) || !try_acquire_slot(&g_active_twitch, MAX_TWITCH_CONNS)) {
            close(cfd);
            continue;
        }
        pthread_t th;
        if (pthread_create(&th, NULL, twitch_connect_worker, (void *)(intptr_t)cfd) == 0) {
            pthread_detach(th);
        } else {
            close(cfd);
            release_slot(&g_active_twitch);
        }
    }
    close(lfd);
    unlink(spath);
    return NULL;
}

/* ---- Service D: Strictly allowlisted HTTP CONNECT proxy (over $DIR/proxy.sock ONLY) ---- */
static int host_has_suffix_ci(const char *host, const char *suffix) {
    size_t hl = strlen(host), sl = strlen(suffix);
    if (hl < sl) return 0;
    return strcasecmp(host + (hl - sl), suffix) == 0;
}

static int host_is_explicit_private(const char *host) {
    struct in_addr v4;
    struct in6_addr v6;
    if (inet_pton(AF_INET, host, &v4) == 1) return 1;
    if (inet_pton(AF_INET6, host, &v6) == 1) return 1;
    if (strcasecmp(host, "localhost") == 0) return 1;
    if (host_has_suffix_ci(host, ".localhost") || host_has_suffix_ci(host, ".local") ||
        host_has_suffix_ci(host, ".lan") || host_has_suffix_ci(host, ".home") ||
        host_has_suffix_ci(host, ".internal")) {
        return 1;
    }
    if (!strchr(host, '.')) return 1; /* single-label LAN host */
    return 0;
}

static int allow_proxy_target(const char *host, uint16_t port, int *out_allow_private) {
    if (!host || !host[0] || strlen(host) >= 255 || port == 0) return 0;
    for (const char *p = host; *p; ++p) {
        unsigned char c = (unsigned char)*p;
        if (c <= 32 || c >= 127 || c == '/' || c == '\\' || c == '@') return 0;
    }

    int ok = 0;
    int priv = 0;
    pthread_mutex_lock(&g_cfg_mx);
    if (g_allow_github && port == 443 &&
        (strcasecmp(host, "api.github.com") == 0 || strcasecmp(host, "raw.githubusercontent.com") == 0)) {
        ok = 1;
        priv = 0;
    } else if (g_owncast_port != 0 && g_owncast_host[0] != '\0' && port == g_owncast_port &&
               strcasecmp(host, g_owncast_host) == 0) {
        ok = 1;
        priv = g_owncast_allow_private;
    }
    pthread_mutex_unlock(&g_cfg_mx);
    if (ok && out_allow_private) *out_allow_private = priv;
    return ok;
}

static int parse_connect_host_port(const char *target, char *host_out, size_t host_cap, uint16_t *port_out) {
    if (!target || !target[0]) return 0;
    const char *port_sep = NULL;
    if (target[0] == '[') {
        const char *rb = strchr(target + 1, ']');
        if (!rb || rb[1] != ':') return 0;
        size_t hlen = (size_t)(rb - (target + 1));
        if (hlen == 0 || hlen >= host_cap) return 0;
        memcpy(host_out, target + 1, hlen);
        host_out[hlen] = '\0';
        port_sep = rb + 1;
    } else {
        const char *c1 = strchr(target, ':');
        if (!c1 || strchr(c1 + 1, ':') != NULL) return 0;
        size_t hlen = (size_t)(c1 - target);
        if (hlen == 0 || hlen >= host_cap) return 0;
        memcpy(host_out, target, hlen);
        host_out[hlen] = '\0';
        port_sep = c1;
    }
    if (!port_sep || port_sep[0] != ':' || !isdigit((unsigned char)port_sep[1])) return 0;
    char *end = NULL;
    long p = strtol(port_sep + 1, &end, 10);
    if (!end || *end != '\0' || p < 1 || p > 65535) return 0;
    *port_out = (uint16_t)p;
    return 1;
}

static void *proxy_connect_worker(void *arg) {
    int cfd = (int)(intptr_t)arg;
    char buf[4096];
    size_t len = 0;
    char *hdr_end = NULL;

    while (len + 1 < sizeof(buf)) {
        struct pollfd pfd = {.fd = cfd, .events = POLLIN};
        int pr = poll(&pfd, 1, CONNECT_TIMEOUT_MS);
        if (pr <= 0) {
            if (pr < 0 && errno == EINTR) continue;
            goto fail;
        }
        ssize_t n = recv(cfd, buf + len, sizeof(buf) - 1 - len, 0);
        if (n <= 0) goto fail;
        len += (size_t)n;
        buf[len] = '\0';
        hdr_end = strstr(buf, "\r\n\r\n");
        if (hdr_end) break;
    }
    if (!hdr_end) goto fail;

    if (strncasecmp(buf, "CONNECT ", 8) != 0) {
        static const char bad[] = "HTTP/1.1 405 Method Not Allowed\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        write_all(cfd, bad, sizeof(bad) - 1);
        goto fail;
    }
    char *sp = strchr(buf + 8, ' ');
    char *eol = strstr(buf + 8, "\r\n");
    if (!sp || !eol || sp > eol) goto fail;
    *sp = '\0';

    char host[256];
    uint16_t port = 0;
    if (!parse_connect_host_port(buf + 8, host, sizeof(host), &port)) {
        static const char bad[] = "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        write_all(cfd, bad, sizeof(bad) - 1);
        goto fail;
    }

    int allow_private = 0;
    if (!allow_proxy_target(host, port, &allow_private)) {
        static const char deny[] = "HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        write_all(cfd, deny, sizeof(deny) - 1);
        goto fail;
    }

    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%u", (unsigned)port);
    int remote = connect_host_validated(host, port_str, allow_private, CONNECT_TIMEOUT_MS);
    if (remote < 0) {
        static const char gw[] = "HTTP/1.1 502 Bad Gateway\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        write_all(cfd, gw, sizeof(gw) - 1);
        goto fail;
    }

    static const char ok_reply[] = "HTTP/1.1 200 Connection Established\r\n\r\n";
    if (write_all(cfd, ok_reply, sizeof(ok_reply) - 1) != 0) {
        close(remote);
        goto fail;
    }
    size_t consumed = (size_t)((hdr_end + 4) - buf);
    if (len > consumed) {
        if (write_all(remote, buf + consumed, len - consumed) != 0) {
            close(remote);
            goto fail;
        }
    }

    relay_tcp_pair(cfd, remote, PROXY_IDLE_TIMEOUT_MS);
    close(remote);
fail:
    close(cfd);
    release_slot(&g_active_proxy);
    return NULL;
}

static void *proxy_server(void *arg) {
    struct svc_ctrl *svc = (struct svc_ctrl *)arg;
    char spath[BRIDGE_SUN_PATH_MAX];
    if (sock_path(spath, sizeof(spath), "proxy.sock") != 0) return NULL;
    int lfd = listen_unix_path(spath, 16);
    if (lfd < 0) return NULL;

    int stop_fd = svc->stop_pipe[0];
    while (!atomic_load(&g_stop_all)) {
        struct pollfd pfds[2] = {
            {.fd = lfd, .events = POLLIN},
            {.fd = stop_fd, .events = POLLIN},
        };
        int pr = poll(pfds, 2, -1);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pfds[1].revents) break;
        if (!(pfds[0].revents & POLLIN)) continue;

        int cfd = accept4(lfd, NULL, NULL, SOCK_CLOEXEC);
        if (cfd < 0) continue;
        if (!peer_uid_matches(cfd) || !try_acquire_slot(&g_active_proxy, MAX_PROXY_CONNS)) {
            close(cfd);
            continue;
        }
        pthread_t th;
        if (pthread_create(&th, NULL, proxy_connect_worker, (void *)(intptr_t)cfd) == 0) {
            pthread_detach(th);
        } else {
            close(cfd);
            release_slot(&g_active_proxy);
        }
    }
    close(lfd);
    unlink(spath);
    return NULL;
}

/* ---- Dynamic service controller ---- */
static void svc_stop(struct svc_ctrl *svc) {
    pthread_mutex_lock(&svc->mx);
    if (svc->running) {
        if (svc->stop_pipe[1] >= 0) {
            char x = 1;
            ssize_t ignored = write(svc->stop_pipe[1], &x, 1);
            (void)ignored;
        }
        pthread_t tid = svc->tid;
        pthread_mutex_unlock(&svc->mx);
        pthread_join(tid, NULL);
        pthread_mutex_lock(&svc->mx);
        svc->running = 0;
        if (svc->stop_pipe[0] >= 0) {
            close(svc->stop_pipe[0]);
            svc->stop_pipe[0] = -1;
        }
        if (svc->stop_pipe[1] >= 0) {
            close(svc->stop_pipe[1]);
            svc->stop_pipe[1] = -1;
        }
    }
    pthread_mutex_unlock(&svc->mx);
}

static int svc_ensure(struct svc_ctrl *svc, int want, int param, void *(*fn)(void *)) {
    pthread_mutex_lock(&svc->mx);
    if (!want || (svc->running && svc->param != param)) {
        if (svc->running) {
            if (svc->stop_pipe[1] >= 0) {
                char x = 1;
                ssize_t ignored = write(svc->stop_pipe[1], &x, 1);
                (void)ignored;
            }
            pthread_t tid = svc->tid;
            pthread_mutex_unlock(&svc->mx);
            pthread_join(tid, NULL);
            pthread_mutex_lock(&svc->mx);
            svc->running = 0;
            if (svc->stop_pipe[0] >= 0) {
                close(svc->stop_pipe[0]);
                svc->stop_pipe[0] = -1;
            }
            if (svc->stop_pipe[1] >= 0) {
                close(svc->stop_pipe[1]);
                svc->stop_pipe[1] = -1;
            }
        }
    }
    int ok = 1;
    if (want && !svc->running && !atomic_load(&g_stop_all)) {
        if (pipe2(svc->stop_pipe, O_CLOEXEC) != 0) {
            ok = 0;
        } else {
            svc->param = param;
            if (pthread_create(&svc->tid, NULL, fn, svc) == 0) {
                svc->running = 1;
            } else {
                close(svc->stop_pipe[0]);
                close(svc->stop_pipe[1]);
                svc->stop_pipe[0] = svc->stop_pipe[1] = -1;
                ok = 0;
            }
        }
    }
    pthread_mutex_unlock(&svc->mx);
    return ok;
}

static void handle_ctrl_cmd(const char *line, char *reply, size_t rcap) {
    char cmd[32] = {0};
    char arg1[256] = {0};
    char arg2[256] = {0};
    long a0 = 0;

    if (sscanf(line, "VKCAPTURE %ld", &a0) == 1) {
        svc_ensure(&g_svc_vk, a0 != 0, 1, vkcapture_server);
        snprintf(reply, rcap, "OK\n");
    } else if (sscanf(line, "TWITCH %ld", &a0) == 1) {
        svc_ensure(&g_svc_tw, a0 != 0, 1, twitch_server);
        snprintf(reply, rcap, "OK\n");
    } else if (sscanf(line, "HTTP %ld", &a0) == 1) {
        if (a0 <= 0) {
            svc_stop(&g_svc_ht);
            snprintf(reply, rcap, "OK\n");
        } else if (a0 >= 1024 && a0 <= 65535) {
            svc_ensure(&g_svc_ht, 1, (int)a0, http_server);
            snprintf(reply, rcap, "OK\n");
        } else {
            snprintf(reply, rcap, "ERR\n");
        }
    } else if (sscanf(line, "PROXY %ld %255s %255s", &a0, arg1, arg2) == 3) {
        char *end = NULL;
        long oport = strtol(arg2, &end, 10);
        int has_oc = (strcmp(arg1, "-") != 0 && oport >= 1 && oport <= 65535 && end && *end == '\0');
        pthread_mutex_lock(&g_cfg_mx);
        g_allow_github = (a0 != 0);
        if (has_oc) {
            snprintf(g_owncast_host, sizeof(g_owncast_host), "%s", arg1);
            g_owncast_port = (uint16_t)oport;
            g_owncast_allow_private = host_is_explicit_private(g_owncast_host);
        } else {
            g_owncast_host[0] = '\0';
            g_owncast_port = 0;
            g_owncast_allow_private = 0;
        }
        pthread_mutex_unlock(&g_cfg_mx);
        svc_ensure(&g_svc_px, (a0 != 0) || has_oc, 1, proxy_server);
        snprintf(reply, rcap, "OK\n");
    } else {
        (void)cmd;
        snprintf(reply, rcap, "ERR\n");
    }
}

static void *ctrl_server(void *arg) {
    (void)arg;
    char spath[BRIDGE_SUN_PATH_MAX];
    if (sock_path(spath, sizeof(spath), "ctrl.sock") != 0) return NULL;
    int lfd = listen_unix_path(spath, 8);
    if (lfd < 0) return NULL;

    while (!atomic_load(&g_stop_all)) {
        struct pollfd pfd = {.fd = lfd, .events = POLLIN};
        int pr = poll(&pfd, 1, 250);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pr == 0 || !(pfd.revents & POLLIN)) continue;

        int cfd = accept4(lfd, NULL, NULL, SOCK_CLOEXEC);
        if (cfd < 0) continue;
        if (!peer_uid_matches(cfd)) {
            close(cfd);
            continue;
        }

        char buf[640];
        size_t len = 0;
        while (len + 1 < sizeof(buf)) {
            struct pollfd cpfd = {.fd = cfd, .events = POLLIN};
            if (poll(&cpfd, 1, CTRL_IO_TIMEOUT_MS) <= 0) break;
            ssize_t n = recv(cfd, buf + len, sizeof(buf) - 1 - len, 0);
            if (n <= 0) break;
            len += (size_t)n;
            if (memchr(buf, '\n', len) != NULL) break;
        }
        buf[len] = '\0';
        char *nl = strpbrk(buf, "\r\n");
        if (nl) *nl = '\0';
        char reply[32] = "ERR\n";
        if (buf[0]) handle_ctrl_cmd(buf, reply, sizeof(reply));
        write_all(cfd, reply, strlen(reply));
        close(cfd);
    }
    close(lfd);
    unlink(spath);
    return NULL;
}

int main(int argc, char **argv) {
    if (argc < 2 || strlen(argv[1]) > BRIDGE_DIR_MAX) return 2;
    int start_vk = 0;
    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--vkcapture") == 0) start_vk = 1;
    }

    umask(0077);
    signal(SIGPIPE, SIG_IGN);
    snprintf(g_dir, sizeof(g_dir), "%s", argv[1]);
    if (!verify_private_dir(g_dir)) return 3;

    pthread_t ctrl_tid;
    if (pthread_create(&ctrl_tid, NULL, ctrl_server, NULL) != 0) return 4;
    if (start_vk) svc_ensure(&g_svc_vk, 1, 1, vkcapture_server);

    char tmp[64];
    for (;;) {
        ssize_t n = read(STDIN_FILENO, tmp, sizeof(tmp));
        if (n == 0) break;
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) break;
    }

    atomic_store(&g_stop_all, 1);
    svc_stop(&g_svc_vk);
    svc_stop(&g_svc_tw);
    svc_stop(&g_svc_ht);
    svc_stop(&g_svc_px);
    pthread_join(ctrl_tid, NULL);
    _exit(0);
}
