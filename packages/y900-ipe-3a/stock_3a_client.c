/* Glibc-side AF_UNIX SEQPACKET client for the standalone Bionic stock-3A
 * worker. Provides timeout-bounded RPC with zero-crash fallback when the
 * worker is disabled (Y900_IPE_STOCK_3A=0) or unavailable. */
#define _POSIX_C_SOURCE 200809L
#include "stock_3a_ipc.h"

#include <errno.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

struct stock_3a_client {
    int fd;
    int timeout_ms;
    uint32_t seq;
};

static int send_exact(int fd, const void *hdr, size_t hlen, const void *pay, size_t plen)
{
    struct iovec iov[2] = {
        { .iov_base = (void *)hdr, .iov_len = hlen },
        { .iov_base = (void *)pay, .iov_len = plen },
    };
    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));
    msg.msg_iov = iov;
    msg.msg_iovlen = plen ? 2 : 1;
    ssize_t n;
    do {
        n = sendmsg(fd, &msg, MSG_NOSIGNAL);
    } while (n < 0 && errno == EINTR);
    return (n == (ssize_t)(hlen + plen)) ? 0 : -errno;
}

static int recv_packet(int fd, int timeout_ms, struct stock_3a_hdr *hdr,
                       void *pay, size_t cap)
{
    struct pollfd pfd = { .fd = fd, .events = POLLIN };
    int pr;
    do {
        pr = poll(&pfd, 1, timeout_ms);
    } while (pr < 0 && errno == EINTR);
    if (pr <= 0)
        return pr == 0 ? -ETIMEDOUT : -errno;

    struct iovec iov[2] = {
        { .iov_base = hdr, .iov_len = sizeof(*hdr) },
        { .iov_base = pay, .iov_len = cap },
    };
    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));
    msg.msg_iov = iov;
    msg.msg_iovlen = cap ? 2 : 1;
    ssize_t n;
    do {
        n = recvmsg(fd, &msg, 0);
    } while (n < 0 && errno == EINTR);
    if (n < (ssize_t)sizeof(*hdr))
        return n < 0 ? -errno : -ECONNRESET;
    if (hdr->magic != STOCK_3A_MAGIC || hdr->version != STOCK_3A_VERSION)
        return -EPROTO;
    if (hdr->payload_len > cap || (size_t)n != sizeof(*hdr) + hdr->payload_len)
        return -EBADMSG;
    return 0;
}

static int rpc(struct stock_3a_client *c, uint16_t cmd,
               const void *req, size_t rlen, struct stock_3a_resp *out)
{
    if (!c || c->fd < 0 || !out)
        return -EINVAL;
    struct stock_3a_hdr h = {
        .magic = STOCK_3A_MAGIC,
        .version = STOCK_3A_VERSION,
        .cmd = cmd,
        .seq = ++c->seq,
        .payload_len = (uint32_t)rlen,
    };
    int rc = send_exact(c->fd, &h, sizeof(h), req, rlen);
    if (rc)
        return rc;
    struct stock_3a_hdr rh;
    memset(&rh, 0, sizeof(rh));
    memset(out, 0, sizeof(*out));
    rc = recv_packet(c->fd, c->timeout_ms, &rh, out, sizeof(*out));
    if (rc)
        return rc;
    if (rh.seq != h.seq || rh.payload_len != sizeof(*out))
        return -EPROTO;
    return out->status;
}

struct stock_3a_client *stock_3a_connect(const char *sock_path, int timeout_ms)
{
    const char *en = getenv("Y900_IPE_STOCK_3A");
    if (!en || !en[0] || strcmp(en, "0") == 0 ||
        strcmp(en, "off") == 0 || strcmp(en, "OFF") == 0 ||
        strcmp(en, "false") == 0 || strcmp(en, "FALSE") == 0)
        return NULL;
    if (!sock_path || !sock_path[0])
        return NULL;
    struct sockaddr_un addr;
    if (strlen(sock_path) >= sizeof(addr.sun_path))
        return NULL;
    int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return NULL;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strcpy(addr.sun_path, sock_path);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close(fd);
        return NULL;
    }
    struct stock_3a_client *c = calloc(1, sizeof(*c));
    if (!c) {
        close(fd);
        return NULL;
    }
    c->fd = fd;
    c->timeout_ms = timeout_ms > 0 ? timeout_ms : 50;
    return c;
}

void stock_3a_set_timeout(struct stock_3a_client *c, int timeout_ms)
{
    if (!c)
        return;
    c->timeout_ms = timeout_ms > 0 ? timeout_ms : 50;
}

int stock_3a_init(struct stock_3a_client *c, const struct stock_3a_init_req *req,
                  struct stock_3a_resp *out)
{
    return rpc(c, STOCK_3A_CMD_INIT, req, sizeof(*req), out);
}

int stock_3a_process(struct stock_3a_client *c, const struct stock_3a_stats_req *req,
                     struct stock_3a_resp *out)
{
    return rpc(c, STOCK_3A_CMD_PROCESS, req, sizeof(*req), out);
}

void stock_3a_close(struct stock_3a_client *c)
{
    if (!c)
        return;
    if (c->fd >= 0) {
        struct stock_3a_hdr h = {
            .magic = STOCK_3A_MAGIC,
            .version = STOCK_3A_VERSION,
            .cmd = STOCK_3A_CMD_CLOSE,
            .seq = ++c->seq,
            .payload_len = 0,
        };
        (void)send_exact(c->fd, &h, sizeof(h), NULL, 0);
        close(c->fd);
    }
    free(c);
}
