// Game-side (isolated netns) relays for Chaos VI + obs-vkcapture on PengVIn.
// 1. Binds abstract @/com/obsproject/vkcapture inside the game netns and forwards
//    bytes + SCM_RIGHTS DMA-BUF fds to $DIR/vkcapture.sock (handled by host chaos-vi-bridge).
// 2. Binds $DIR/http-{9091,9092,9093}.sock and forwards to 127.0.0.1:<port> inside the game netns.

#include <arpa/inet.h>
#include <atomic>
#include <errno.h>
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

static char g_bridge_dir[256] = {};
static std::atomic<int> g_proxy_port{0};

extern "C" const char* chaos_bridge_dir() {
    return g_bridge_dir[0] ? g_bridge_dir : nullptr;
}

extern "C" int chaos_bridge_proxy_port() {
    return g_proxy_port.load();
}

extern "C" int chaos_bridge_connect_twitch() {
    if (!g_bridge_dir[0]) return -1;
    char path[320];
    snprintf(path, sizeof(path), "%s/twitch.sock", g_bridge_dir);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct sockaddr_un addr {};
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);
    if (connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static void close_fds(const int* fds, int count) {
    for (int i = 0; i < count; ++i) {
        if (fds[i] >= 0) close(fds[i]);
    }
}

static int send_all_with_fds(int fd, const uint8_t* buf, size_t len, const int* fds, int nfds) {
    size_t sent = 0;
    while (sent < len || (sent == 0 && nfds > 0)) {
        struct iovec iov {};
        iov.iov_base = const_cast<uint8_t*>(buf + sent);
        iov.iov_len = len - sent;

        struct msghdr msg {};
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;

        char cbuf[CMSG_SPACE(sizeof(int) * 32)];
        if (nfds > 0) {
            int n = nfds > 32 ? 32 : nfds;
            memset(cbuf, 0, sizeof(cbuf));
            msg.msg_control = cbuf;
            msg.msg_controllen = CMSG_SPACE(sizeof(int) * static_cast<size_t>(n));
            struct cmsghdr* cmsg = CMSG_FIRSTHDR(&msg);
            cmsg->cmsg_level = SOL_SOCKET;
            cmsg->cmsg_type = SCM_RIGHTS;
            cmsg->cmsg_len = CMSG_LEN(sizeof(int) * static_cast<size_t>(n));
            memcpy(CMSG_DATA(cmsg), fds, sizeof(int) * static_cast<size_t>(n));
            nfds = 0;
        }

        ssize_t r = sendmsg(fd, &msg, MSG_NOSIGNAL);
        if (r < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (r == 0) return -1;
        sent += static_cast<size_t>(r);
    }
    return 0;
}

static void relay_scm_pair(int a, int b) {
    uint8_t buf[16384];
    char cbuf[CMSG_SPACE(sizeof(int) * 32)];
    struct pollfd pfds[2] = {
        {a, POLLIN, 0},
        {b, POLLIN, 0},
    };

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
                struct iovec iov { buf, sizeof(buf) };
                struct msghdr msg {};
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
                        int count = static_cast<int>(data_len / sizeof(int));
                        const int* ptr = reinterpret_cast<const int*>(CMSG_DATA(c));
                        for (int k = 0; k < count && nfds < 32; ++k) {
                            fds[nfds++] = ptr[k];
                        }
                    }
                }
                int ok = send_all_with_fds(dst, buf, static_cast<size_t>(n), fds, nfds);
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
    struct pollfd pfds[2] = {
        {a, POLLIN, 0},
        {b, POLLIN, 0},
    };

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
                while (sent < static_cast<size_t>(n)) {
                    ssize_t r = send(dst, buf + sent, static_cast<size_t>(n) - sent, MSG_NOSIGNAL);
                    if (r < 0) {
                        if (errno == EINTR) continue;
                        goto done;
                    }
                    if (r == 0) goto done;
                    sent += static_cast<size_t>(r);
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

struct PairArgs {
    int a;
    int b;
};

static void* scm_worker(void* arg) {
    auto* p = static_cast<PairArgs*>(arg);
    int a = p->a, b = p->b;
    delete p;
    relay_scm_pair(a, b);
    return nullptr;
}

static void* tcp_worker(void* arg) {
    auto* p = static_cast<PairArgs*>(arg);
    int a = p->a, b = p->b;
    delete p;
    relay_tcp_pair(a, b);
    return nullptr;
}

static void spawn_detached(void* (*fn)(void*), void* arg) {
    pthread_t th;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&th, &attr, fn, arg) != 0) {
        delete static_cast<PairArgs*>(arg);
    }
    pthread_attr_destroy(&attr);
}

static int connect_unix_path(const char* path) {
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct sockaddr_un addr {};
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);
    if (connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

// Listen on abstract @/com/obsproject/vkcapture in the game's netns -> forward to $DIR/vkcapture.sock
static void* game_vkcapture_listener(void*) {
    int srv = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (srv < 0) return nullptr;
    struct sockaddr_un addr {};
    addr.sun_family = AF_UNIX;
    const char* name = "/com/obsproject/vkcapture";
    size_t nlen = strlen(name);
    addr.sun_path[0] = '\0';
    memcpy(addr.sun_path + 1, name, nlen);
    socklen_t len = static_cast<socklen_t>(offsetof(struct sockaddr_un, sun_path) + 1 + nlen);
    if (bind(srv, reinterpret_cast<struct sockaddr*>(&addr), len) < 0 || listen(srv, 8) < 0) {
        close(srv);
        return nullptr;
    }
    char host_sock[320];
    snprintf(host_sock, sizeof(host_sock), "%s/vkcapture.sock", g_bridge_dir);
    for (;;) {
        int cli = accept4(srv, nullptr, nullptr, SOCK_CLOEXEC);
        if (cli < 0) {
            if (errno == EINTR) continue;
            break;
        }
        int host = connect_unix_path(host_sock);
        if (host < 0) {
            close(cli);
            continue;
        }
        spawn_detached(scm_worker, new PairArgs{cli, host});
    }
    close(srv);
    return nullptr;
}

// Listen on $DIR/http-<port>.sock -> forward to 127.0.0.1:<port> inside game netns
static void* game_http_listener(void* arg) {
    int port = static_cast<int>(reinterpret_cast<intptr_t>(arg));
    char path[320];
    snprintf(path, sizeof(path), "%s/http-%d.sock", g_bridge_dir, port);
    unlink(path);
    int srv = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (srv < 0) return nullptr;
    struct sockaddr_un addr {};
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);
    if (bind(srv, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        close(srv);
        return nullptr;
    }
    chmod(path, 0600);
    if (listen(srv, 16) < 0) {
        close(srv);
        return nullptr;
    }
    for (;;) {
        int cli = accept4(srv, nullptr, nullptr, SOCK_CLOEXEC);
        if (cli < 0) {
            if (errno == EINTR) continue;
            break;
        }
        int local = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (local < 0) {
            close(cli);
            continue;
        }
        struct sockaddr_in sa {};
        sa.sin_family = AF_INET;
        sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        sa.sin_port = htons(static_cast<uint16_t>(port));
        if (connect(local, reinterpret_cast<struct sockaddr*>(&sa), sizeof(sa)) < 0) {
            close(local);
            close(cli);
            continue;
        }
        spawn_detached(tcp_worker, new PairArgs{cli, local});
    }
    close(srv);
    return nullptr;
}

// Listen on 127.0.0.1:0 inside game netns -> forward to $DIR/proxy.sock (host CONNECT proxy)
static void* game_proxy_listener(void*) {
    int srv = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (srv < 0) return nullptr;
    struct sockaddr_in sa {};
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sa.sin_port = 0;
    if (bind(srv, reinterpret_cast<struct sockaddr*>(&sa), sizeof(sa)) < 0 || listen(srv, 16) < 0) {
        close(srv);
        return nullptr;
    }
    socklen_t slen = sizeof(sa);
    if (getsockname(srv, reinterpret_cast<struct sockaddr*>(&sa), &slen) == 0) {
        g_proxy_port.store(ntohs(sa.sin_port));
    }
    char host_sock[320];
    snprintf(host_sock, sizeof(host_sock), "%s/proxy.sock", g_bridge_dir);
    for (;;) {
        int cli = accept4(srv, nullptr, nullptr, SOCK_CLOEXEC);
        if (cli < 0) {
            if (errno == EINTR) continue;
            break;
        }
        int host = connect_unix_path(host_sock);
        if (host < 0) {
            close(cli);
            continue;
        }
        spawn_detached(tcp_worker, new PairArgs{cli, host});
    }
    g_proxy_port.store(0);
    close(srv);
    return nullptr;
}

extern "C" void chaos_bridge_start_game_relays(const char* dir) {
    if (!dir || !dir[0]) return;
    snprintf(g_bridge_dir, sizeof(g_bridge_dir), "%s", dir);
    mkdir(g_bridge_dir, 0700);

    pthread_t th;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_create(&th, &attr, game_vkcapture_listener, nullptr);
    pthread_create(&th, &attr, game_proxy_listener, nullptr);
    pthread_create(&th, &attr, game_http_listener, reinterpret_cast<void*>(static_cast<intptr_t>(9091)));
    pthread_create(&th, &attr, game_http_listener, reinterpret_cast<void*>(static_cast<intptr_t>(9092)));
    pthread_create(&th, &attr, game_http_listener, reinterpret_cast<void*>(static_cast<intptr_t>(9093)));
    pthread_attr_destroy(&attr);
}
