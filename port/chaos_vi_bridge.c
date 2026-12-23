// Host-side network & obs-vkcapture bridge for Chaos VI on PengVIn.
// Launched by PengVIn's ProgramsApi (with network = true) in the host network namespace.
// Exits automatically when stdin (keepalive pipe from the game) hits EOF.

#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

static char g_dir[256];

static void close_fds(const int* fds, int count) {
    for (int i = 0; i < count; ++i) {
        if (fds[i] >= 0) close(fds[i]);
    }
}

static int send_all_with_fds(int fd, const uint8_t* buf, size_t len, const int* fds, int nfds) {
    size_t sent = 0;
    while (sent < len || (sent == 0 && nfds > 0)) {
        struct iovec iov;
        iov.iov_base = (void*)(buf + sent);
        iov.iov_len = len - sent;

        struct msghdr msg;
        memset(&msg, 0, sizeof(msg));
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;

        char cbuf[CMSG_SPACE(sizeof(int) * 32)];
        if (nfds > 0) {
            int n = nfds > 32 ? 32 : nfds;
            memset(cbuf, 0, sizeof(cbuf));
            msg.msg_control = cbuf;
            msg.msg_controllen = CMSG_SPACE(sizeof(int) * (size_t)n);
            struct cmsghdr* cmsg = CMSG_FIRSTHDR(&msg);
            cmsg->cmsg_level = SOL_SOCKET;
            cmsg->cmsg_type = SCM_RIGHTS;
            cmsg->cmsg_len = CMSG_LEN(sizeof(int) * (size_t)n);
            memcpy(CMSG_DATA(cmsg), fds, sizeof(int) * (size_t)n);
            nfds = 0; // send control data once
        }

        ssize_t r = sendmsg(fd, &msg, MSG_NOSIGNAL);
        if (r < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (r == 0) return -1;
        sent += (size_t)r;
    }
    return 0;
}

static void relay_scm_pair(int a, int b) {
    uint8_t buf[16384];
    char cbuf[CMSG_SPACE(sizeof(int) * 32)];
    struct pollfd pfds[2];
    pfds[0].fd = a;
    pfds[0].events = POLLIN;
    pfds[1].fd = b;
    pfds[1].events = POLLIN;

    for (;;) {
        int pr = poll(pfds, 2, -1);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        for (int i = 0; i < 2; ++i) {
            if (pfds[i].revents & (POLLERR | POLLNVAL)) goto done;
            if (pfds[i].revents & POLLIN) {
                int src = pfds[i].fd;
                int dst = pfds[1 - i].fd;
                struct iovec iov;
                iov.iov_base = buf;
                iov.iov_len = sizeof(buf);
                struct msghdr msg;
                memset(&msg, 0, sizeof(msg));
                msg.msg_iov = &iov;
                msg.msg_iovlen = 1;
                msg.msg_control = cbuf;
                msg.msg_controllen = sizeof(cbuf);

                ssize_t n = recvmsg(src, &msg, MSG_CMSG_CLOEXEC);
                if (n <= 0) {
                    if (n < 0 && errno == EINTR) continue;
                    goto done;
                }
                int fds[32];
                int nfds = 0;
                for (struct cmsghdr* c = CMSG_FIRSTHDR(&msg); c; c = CMSG_NXTHDR(&msg, c)) {
                    if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) {
                        size_t data_len = c->cmsg_len - CMSG_LEN(0);
                        int count = (int)(data_len / sizeof(int));
                        const int* ptr = (const int*)CMSG_DATA(c);
                        for (int k = 0; k < count && nfds < 32; ++k) {
                            fds[nfds++] = ptr[k];
                        }
                    }
                }
                int ok = send_all_with_fds(dst, buf, (size_t)n, fds, nfds);
                close_fds(fds, nfds);
                if (ok < 0) goto done;
            } else if (pfds[i].revents & POLLHUP) {
                goto done;
            }
        }
    }
done:
    close(a);
    close(b);
}

static void relay_tcp_pair(int a, int b) {
    uint8_t buf[16384];
    struct pollfd pfds[2];
    pfds[0].fd = a;
    pfds[0].events = POLLIN;
    pfds[1].fd = b;
    pfds[1].events = POLLIN;

    for (;;) {
        int pr = poll(pfds, 2, -1);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        for (int i = 0; i < 2; ++i) {
            if (pfds[i].revents & (POLLERR | POLLNVAL)) goto done;
            if (pfds[i].revents & POLLIN) {
                int src = pfds[i].fd;
                int dst = pfds[1 - i].fd;
                ssize_t n = recv(src, buf, sizeof(buf), 0);
                if (n <= 0) {
                    if (n < 0 && errno == EINTR) continue;
                    goto done;
                }
                size_t sent = 0;
                while (sent < (size_t)n) {
                    ssize_t r = send(dst, buf + sent, (size_t)n - sent, MSG_NOSIGNAL);
                    if (r < 0) {
                        if (errno == EINTR) continue;
                        goto done;
                    }
                    if (r == 0) goto done;
                    sent += (size_t)r;
                }
            } else if (pfds[i].revents & POLLHUP) {
                goto done;
            }
        }
    }
done:
    close(a);
    close(b);
}

static int listen_unix_path(const char* path) {
    unlink(path);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);
    if (bind(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    chmod(path, 0600);
    if (listen(fd, 16) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int connect_unix_path(const char* path) {
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);
    if (connect(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int connect_abstract_unix(const char* name) {
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    size_t nlen = strlen(name);
    if (nlen + 1 >= sizeof(addr.sun_path)) {
        close(fd);
        return -1;
    }
    addr.sun_path[0] = '\0';
    memcpy(addr.sun_path + 1, name, nlen);
    socklen_t len = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + 1 + nlen);
    if (connect(fd, (struct sockaddr*)&addr, len) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

struct PairArgs {
    int a;
    int b;
};

static void* scm_worker(void* arg) {
    struct PairArgs* p = (struct PairArgs*)arg;
    int a = p->a, b = p->b;
    free(p);
    relay_scm_pair(a, b);
    return NULL;
}

static void* tcp_worker(void* arg) {
    struct PairArgs* p = (struct PairArgs*)arg;
    int a = p->a, b = p->b;
    free(p);
    relay_tcp_pair(a, b);
    return NULL;
}

static void spawn_detached(void* (*fn)(void*), void* arg) {
    pthread_t th;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&th, &attr, fn, arg) != 0) {
        free(arg);
    }
    pthread_attr_destroy(&attr);
}

// --- Service A: obs-vkcapture relay ($DIR/vkcapture.sock -> host @/com/obsproject/vkcapture) ---
static void* vkcapture_server(void* unused) {
    (void)unused;
    char path[320];
    snprintf(path, sizeof(path), "%s/vkcapture.sock", g_dir);
    int srv = listen_unix_path(path);
    if (srv < 0) return NULL;
    for (;;) {
        int cli = accept4(srv, NULL, NULL, SOCK_CLOEXEC);
        if (cli < 0) {
            if (errno == EINTR) continue;
            break;
        }
        int obs = connect_abstract_unix("/com/obsproject/vkcapture");
        if (obs < 0) {
            close(cli);
            continue;
        }
        struct PairArgs* p = (struct PairArgs*)malloc(sizeof(struct PairArgs));
        if (!p) {
            close(cli);
            close(obs);
            continue;
        }
        p->a = cli;
        p->b = obs;
        spawn_detached(scm_worker, p);
    }
    close(srv);
    return NULL;
}

// --- Service B: HTTP/WS ballot relay (host 127.0.0.1:<port> -> $DIR/http-9091.sock) ---
static void* http_server(void* arg) {
    int port = (int)(intptr_t)arg;
    int srv = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (srv < 0) return NULL;
    int one = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sa.sin_port = htons((uint16_t)port);
    if (bind(srv, (struct sockaddr*)&sa, sizeof(sa)) < 0 || listen(srv, 16) < 0) {
        close(srv);
        return NULL;
    }
    char path[320];
    snprintf(path, sizeof(path), "%s/http-%d.sock", g_dir, port);
    for (;;) {
        int cli = accept4(srv, NULL, NULL, SOCK_CLOEXEC);
        if (cli < 0) {
            if (errno == EINTR) continue;
            break;
        }
        int game = connect_unix_path(path);
        if (game < 0) {
            close(cli);
            continue;
        }
        struct PairArgs* p = (struct PairArgs*)malloc(sizeof(struct PairArgs));
        if (!p) {
            close(cli);
            close(game);
            continue;
        }
        p->a = cli;
        p->b = game;
        spawn_detached(tcp_worker, p);
    }
    close(srv);
    return NULL;
}

// --- Service C: Twitch IRC relay ($DIR/twitch.sock -> irc.chat.twitch.tv:6667) ---
static void* twitch_connect_worker(void* arg) {
    int cli = (int)(intptr_t)arg;
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo* res = NULL;
    if (getaddrinfo("irc.chat.twitch.tv", "6667", &hints, &res) != 0 || !res) {
        close(cli);
        return NULL;
    }
    int upstream = -1;
    for (struct addrinfo* a = res; a; a = a->ai_next) {
        int s = socket(a->ai_family, a->ai_socktype | SOCK_CLOEXEC, a->ai_protocol);
        if (s < 0) continue;
        if (connect(s, a->ai_addr, a->ai_addrlen) == 0) {
            upstream = s;
            break;
        }
        close(s);
    }
    freeaddrinfo(res);
    if (upstream < 0) {
        close(cli);
        return NULL;
    }
    relay_tcp_pair(cli, upstream);
    return NULL;
}

static void* twitch_server(void* unused) {
    (void)unused;
    char path[320];
    snprintf(path, sizeof(path), "%s/twitch.sock", g_dir);
    int srv = listen_unix_path(path);
    if (srv < 0) return NULL;
    for (;;) {
        int cli = accept4(srv, NULL, NULL, SOCK_CLOEXEC);
        if (cli < 0) {
            if (errno == EINTR) continue;
            break;
        }
        pthread_t th;
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        if (pthread_create(&th, &attr, twitch_connect_worker, (void*)(intptr_t)cli) != 0) {
            close(cli);
        }
        pthread_attr_destroy(&attr);
    }
    close(srv);
    return NULL;
}

// --- Service D: Outbound HTTP CONNECT proxy ($DIR/proxy.sock -> host TCP connect) ---
static void send_http_err(int cli, const char* status) {
    char msg[128];
    int n = snprintf(msg, sizeof(msg), "HTTP/1.1 %s\r\nConnection: close\r\n\r\n", status);
    if (n > 0) send(cli, msg, (size_t)n, MSG_NOSIGNAL);
    close(cli);
}

static void* proxy_connect_worker(void* arg) {
    int cli = (int)(intptr_t)arg;
    char req[4096];
    size_t used = 0;
    char* header_end = NULL;
    struct pollfd pfd;
    pfd.fd = cli;
    pfd.events = POLLIN;

    while (used < sizeof(req) - 1) {
        int pr = poll(&pfd, 1, 5000);
        if (pr <= 0) {
            if (pr < 0 && errno == EINTR) continue;
            close(cli);
            return NULL;
        }
        ssize_t n = recv(cli, req + used, sizeof(req) - 1 - used, 0);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            close(cli);
            return NULL;
        }
        used += (size_t)n;
        req[used] = '\0';
        header_end = strstr(req, "\r\n\r\n");
        if (header_end) break;
    }
    if (!header_end) {
        send_http_err(cli, "400 Bad Request");
        return NULL;
    }

    if (strncmp(req, "CONNECT ", 8) != 0) {
        send_http_err(cli, "405 Method Not Allowed");
        return NULL;
    }
    const char* tstart = req + 8;
    const char* tend = strchr(tstart, ' ');
    const char* line_end = strstr(req, "\r\n");
    if (!tend || !line_end || tend > line_end || tend == tstart || (size_t)(tend - tstart) >= 300) {
        send_http_err(cli, "400 Bad Request");
        return NULL;
    }
    char target[304];
    size_t tlen = (size_t)(tend - tstart);
    memcpy(target, tstart, tlen);
    target[tlen] = '\0';

    char host[256];
    char port[16];
    if (target[0] == '[') {
        const char* rb = strstr(target, "]:");
        if (!rb || rb == target + 1 || (size_t)(rb - (target + 1)) >= sizeof(host)) {
            send_http_err(cli, "400 Bad Request");
            return NULL;
        }
        size_t hlen = (size_t)(rb - (target + 1));
        memcpy(host, target + 1, hlen);
        host[hlen] = '\0';
        snprintf(port, sizeof(port), "%s", rb + 2);
    } else {
        const char* colon = strrchr(target, ':');
        if (!colon || colon == target || (size_t)(colon - target) >= sizeof(host)) {
            send_http_err(cli, "400 Bad Request");
            return NULL;
        }
        size_t hlen = (size_t)(colon - target);
        memcpy(host, target, hlen);
        host[hlen] = '\0';
        snprintf(port, sizeof(port), "%s", colon + 1);
    }

    if (!port[0]) {
        send_http_err(cli, "400 Bad Request");
        return NULL;
    }
    for (const char* p = port; *p; ++p) {
        if (*p < '0' || *p > '9') {
            send_http_err(cli, "400 Bad Request");
            return NULL;
        }
    }
    long pnum = strtol(port, NULL, 10);
    if (pnum < 1 || pnum > 65535) {
        send_http_err(cli, "400 Bad Request");
        return NULL;
    }

    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo* res = NULL;
    if (getaddrinfo(host, port, &hints, &res) != 0 || !res) {
        send_http_err(cli, "502 Bad Gateway");
        return NULL;
    }

    int upstream = -1;
    for (struct addrinfo* a = res; a; a = a->ai_next) {
        int s = socket(a->ai_family, a->ai_socktype | SOCK_CLOEXEC, a->ai_protocol);
        if (s < 0) continue;
        if (connect(s, a->ai_addr, a->ai_addrlen) == 0) {
            upstream = s;
            break;
        }
        close(s);
    }
    freeaddrinfo(res);
    if (upstream < 0) {
        send_http_err(cli, "502 Bad Gateway");
        return NULL;
    }

    const char* ok = "HTTP/1.1 200 Connection Established\r\n\r\n";
    size_t ok_len = strlen(ok);
    size_t sent = 0;
    while (sent < ok_len) {
        ssize_t r = send(cli, ok + sent, ok_len - sent, MSG_NOSIGNAL);
        if (r <= 0) {
            if (r < 0 && errno == EINTR) continue;
            close(cli);
            close(upstream);
            return NULL;
        }
        sent += (size_t)r;
    }

    const char* extra = header_end + 4;
    size_t extra_len = used - (size_t)(extra - req);
    size_t esent = 0;
    while (esent < extra_len) {
        ssize_t r = send(upstream, extra + esent, extra_len - esent, MSG_NOSIGNAL);
        if (r <= 0) {
            if (r < 0 && errno == EINTR) continue;
            close(cli);
            close(upstream);
            return NULL;
        }
        esent += (size_t)r;
    }

    relay_tcp_pair(cli, upstream);
    return NULL;
}

static void* proxy_server(void* unused) {
    (void)unused;
    char path[320];
    snprintf(path, sizeof(path), "%s/proxy.sock", g_dir);
    int srv = listen_unix_path(path);
    if (srv < 0) return NULL;
    for (;;) {
        int cli = accept4(srv, NULL, NULL, SOCK_CLOEXEC);
        if (cli < 0) {
            if (errno == EINTR) continue;
            break;
        }
        pthread_t th;
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        if (pthread_create(&th, &attr, proxy_connect_worker, (void*)(intptr_t)cli) != 0) {
            close(cli);
        }
        pthread_attr_destroy(&attr);
    }
    close(srv);
    return NULL;
}

int main(int argc, char** argv) {
    signal(SIGPIPE, SIG_IGN);
    if (argc < 2 || !argv[1][0]) return 1;
    snprintf(g_dir, sizeof(g_dir), "%s", argv[1]);
    mkdir(g_dir, 0700);

    pthread_t th_vk, th_tw, th_px, th_h1, th_h2, th_h3;
    pthread_create(&th_vk, NULL, vkcapture_server, NULL);
    pthread_create(&th_tw, NULL, twitch_server, NULL);
    pthread_create(&th_px, NULL, proxy_server, NULL);
    pthread_create(&th_h1, NULL, http_server, (void*)(intptr_t)9091);
    pthread_create(&th_h2, NULL, http_server, (void*)(intptr_t)9092);
    pthread_create(&th_h3, NULL, http_server, (void*)(intptr_t)9093);

    // Block until keepalive pipe (stdin) closes when PengVIn exits.
    char buf[64];
    for (;;) {
        ssize_t n = read(STDIN_FILENO, buf, sizeof(buf));
        if (n == 0) break;
        if (n < 0 && errno != EINTR) break;
    }

    char path[320];
    snprintf(path, sizeof(path), "%s/vkcapture.sock", g_dir);
    unlink(path);
    snprintf(path, sizeof(path), "%s/twitch.sock", g_dir);
    unlink(path);
    snprintf(path, sizeof(path), "%s/proxy.sock", g_dir);
    unlink(path);
    _exit(0);
}
