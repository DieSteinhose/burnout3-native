// netcut_preload.c -- checks only: an LD_PRELOAD library for one copy of an online check run (Linux), the network cut
// both ways while a file exists, as a player's Wi-Fi dropping out. It wraps the socket calls the port makes for UDP
// (sendto / recvfrom; send / recv, sendmsg / recvmsg for good measure) and, while the file named by B3_NETCUT_FILE is
// there, drops every UDP datagram: a receive reads it and throws it away (EAGAIN, as if nothing came), a send says it
// went. TCP (the router's port mapping) is left alone. It logs to stderr -- the copy's native_play.log -- when the cut
// begins and ends and how many datagrams it dropped each way, so a check can prove the cut came and where.
// Built by tools/native/online_pkgcheck.sh: cc -shared -fPIC -O2 -o <so> netcut_preload.c -ldl -lpthread
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>

static ssize_t (*real_sendto)(int, const void*, size_t, int, const struct sockaddr*, socklen_t);
static ssize_t (*real_recvfrom)(int, void*, size_t, int, struct sockaddr*, socklen_t*);
static ssize_t (*real_send)(int, const void*, size_t, int);
static ssize_t (*real_recv)(int, void*, size_t, int);
static ssize_t (*real_sendmsg)(int, const struct msghdr*, int);
static ssize_t (*real_recvmsg)(int, struct msghdr*, int);

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_once_t once = PTHREAD_ONCE_INIT;
static const char* cut_file;
static int was_on;
static long n_in, n_out, total_in, total_out;
static double on_since;

static double now_s(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void init(void) {
    real_sendto = dlsym(RTLD_NEXT, "sendto");
    real_recvfrom = dlsym(RTLD_NEXT, "recvfrom");
    real_send = dlsym(RTLD_NEXT, "send");
    real_recv = dlsym(RTLD_NEXT, "recv");
    real_sendmsg = dlsym(RTLD_NEXT, "sendmsg");
    real_recvmsg = dlsym(RTLD_NEXT, "recvmsg");
    cut_file = getenv("B3_NETCUT_FILE");
    fprintf(stderr, "netcut: armed (all UDP dropped both ways while %s exists)\n", cut_file ? cut_file : "(no B3_NETCUT_FILE: never)");
}

static int is_udp(int fd) {
    int t = 0;
    socklen_t l = sizeof t;
    return getsockopt(fd, SOL_SOCKET, SO_TYPE, &t, &l) == 0 && t == SOCK_DGRAM;
}

// the cut's state now, its start and end logged once each
static int cut_on(void) {
    struct stat st;
    const int on = cut_file && stat(cut_file, &st) == 0;
    if (on != was_on) {
        pthread_mutex_lock(&lock);
        if (on != was_on) {
            if (on) {
                on_since = now_s();
                n_in = n_out = 0;
                fprintf(stderr, "netcut: on (the network cut: every UDP datagram dropped both ways)\n");
            } else {
                fprintf(stderr, "netcut: off after %.1f s: %ld received and %ld sent datagrams dropped (in all %ld / %ld)\n",
                        now_s() - on_since, n_in, n_out, total_in, total_out);
            }
            was_on = on;
        }
        pthread_mutex_unlock(&lock);
    }
    return on;
}

static void count(int in) {
    pthread_mutex_lock(&lock);
    if (in) { n_in++; total_in++; } else { n_out++; total_out++; }
    pthread_mutex_unlock(&lock);
}

ssize_t sendto(int fd, const void* b, size_t n, int fl, const struct sockaddr* to, socklen_t tl) {
    pthread_once(&once, init);
    if (cut_on() && is_udp(fd)) { count(0); return (ssize_t)n; }
    return real_sendto(fd, b, n, fl, to, tl);
}

ssize_t recvfrom(int fd, void* b, size_t n, int fl, struct sockaddr* from, socklen_t* fromlen) {
    pthread_once(&once, init);
    const ssize_t r = real_recvfrom(fd, b, n, fl, from, fromlen);
    if (r >= 0 && cut_on() && is_udp(fd)) { count(1); errno = EAGAIN; return -1; }
    return r;
}

ssize_t send(int fd, const void* b, size_t n, int fl) {
    pthread_once(&once, init);
    if (cut_on() && is_udp(fd)) { count(0); return (ssize_t)n; }
    return real_send(fd, b, n, fl);
}

ssize_t recv(int fd, void* b, size_t n, int fl) {
    pthread_once(&once, init);
    const ssize_t r = real_recv(fd, b, n, fl);
    if (r >= 0 && cut_on() && is_udp(fd)) { count(1); errno = EAGAIN; return -1; }
    return r;
}

ssize_t sendmsg(int fd, const struct msghdr* m, int fl) {
    pthread_once(&once, init);
    if (cut_on() && is_udp(fd)) {
        size_t n = 0;
        for (size_t i = 0; i < m->msg_iovlen; i++) n += m->msg_iov[i].iov_len;
        count(0);
        return (ssize_t)n;
    }
    return real_sendmsg(fd, m, fl);
}

ssize_t recvmsg(int fd, struct msghdr* m, int fl) {
    pthread_once(&once, init);
    const ssize_t r = real_recvmsg(fd, m, fl);
    if (r >= 0 && cut_on() && is_udp(fd)) { count(1); errno = EAGAIN; return -1; }
    return r;
}
