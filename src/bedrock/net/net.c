#include "net.h"

#include "../../log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32) || defined(__EMSCRIPTEN__)

// No transport on this platform yet: every call fails cleanly.
void net_init(void) {}
void net_shutdown(void) {}
int net_listen(const char *address, int port) { (void)address; (void)port; return -1; }
int net_port(int listener) { (void)listener; return -1; }
int net_connect(const char *address, int port) { (void)address; (void)port; return -1; }
bool net_send(int connection, const void *data, size_t size) { (void)connection; (void)data; (void)size; return false; }
void net_close(int id) { (void)id; }
int net_poll(Net_Event *events, int max) { (void)events; (void)max; return 0; }

#else

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

#define MAX_SOCKETS 1024
#define HEADER 4

enum { FREE = 0, LISTENING, CONNECTING, OPEN, DEAD /* closed, CLOSE event not yet reported */ };

typedef struct {
  int id;
  int fd;
  int state;
  int listener;       // for accepted connections not yet reported: who accepted them
  bool accept_pending;
  uint8_t *in;        // bytes received and not yet turned into packets
  size_t in_size, in_cap;
  uint8_t *out;       // bytes queued for sending
  size_t out_size, out_cap, out_sent;
  size_t warn_at;
  bool warn_pending;
} Sock;

static struct {
  pthread_mutex_t lock;
  Sock socks[MAX_SOCKETS];
  int next_id;
  uint8_t *arena;     // packets handed out by the last net_poll
  size_t arena_size, arena_cap;
} N = {.lock = PTHREAD_MUTEX_INITIALIZER, .next_id = 1};

static Sock *find(int id) {
  if (id <= 0) return NULL;
  for (int i = 0; i < MAX_SOCKETS; i++)
    if (N.socks[i].state != FREE && N.socks[i].id == id) return &N.socks[i];
  return NULL;
}

static Sock *alloc_sock(int fd, int state) {
  for (int i = 0; i < MAX_SOCKETS; i++)
    if (N.socks[i].state == FREE) {
      Sock *s = &N.socks[i];
      memset(s, 0, sizeof(*s));
      s->id = N.next_id++;
      s->fd = fd;
      s->state = state;
      s->warn_at = NET_WARN_PENDING;
      return s;
    }
  return NULL;
}

static void release(Sock *s) {
  if (s->fd >= 0) close(s->fd);
  free(s->in);
  free(s->out);
  memset(s, 0, sizeof(*s));
}

// The connection is over; its CLOSE event goes out with the next poll.
static void kill_sock(Sock *s) {
  if (s->fd >= 0) close(s->fd);
  s->fd = -1;
  s->state = DEAD;
}

static void prepare(int fd) {
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
  int on = 1;
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
#ifdef SO_NOSIGPIPE
  setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
}

static struct addrinfo *resolve(const char *address, int port, bool passive) {
  char service[16];
  snprintf(service, sizeof(service), "%d", port);
  struct addrinfo hints = {.ai_family = AF_UNSPEC, .ai_socktype = SOCK_STREAM, .ai_flags = passive ? AI_PASSIVE : 0};
  struct addrinfo *res = NULL;
  if (getaddrinfo(address && address[0] ? address : NULL, service, &hints, &res) != 0) return NULL;
  return res;
}

void net_init(void) {
#ifndef SO_NOSIGPIPE
  signal(SIGPIPE, SIG_IGN);
#endif
}

void net_shutdown(void) {
  pthread_mutex_lock(&N.lock);
  for (int i = 0; i < MAX_SOCKETS; i++)
    if (N.socks[i].state != FREE) release(&N.socks[i]);
  free(N.arena);
  N.arena = NULL;
  N.arena_size = N.arena_cap = 0;
  pthread_mutex_unlock(&N.lock);
}

int net_listen(const char *address, int port) {
  struct addrinfo *res = resolve(address, port, true);
  if (!res) return -1;
  int fd = -1;
  for (struct addrinfo *a = res; a && fd < 0; a = a->ai_next) {
    fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
    if (fd < 0) continue;
    int on = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    if (bind(fd, a->ai_addr, a->ai_addrlen) != 0 || listen(fd, 64) != 0) {
      close(fd);
      fd = -1;
    }
  }
  freeaddrinfo(res);
  if (fd < 0) return -1;
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
  pthread_mutex_lock(&N.lock);
  Sock *s = alloc_sock(fd, LISTENING);
  const int id = s ? s->id : -1;
  pthread_mutex_unlock(&N.lock);
  if (!s) close(fd);
  return id;
}

int net_port(int listener) {
  pthread_mutex_lock(&N.lock);
  Sock *s = find(listener);
  int port = -1;
  if (s && s->state == LISTENING) {
    struct sockaddr_storage addr;
    socklen_t len = sizeof(addr);
    if (getsockname(s->fd, (struct sockaddr *)&addr, &len) == 0)
      port = ntohs(addr.ss_family == AF_INET6 ? ((struct sockaddr_in6 *)&addr)->sin6_port
                                              : ((struct sockaddr_in *)&addr)->sin_port);
  }
  pthread_mutex_unlock(&N.lock);
  return port;
}

int net_connect(const char *address, int port) {
  struct addrinfo *res = resolve(address, port, false);
  if (!res) return -1;
  int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
  if (fd < 0) {
    freeaddrinfo(res);
    return -1;
  }
  prepare(fd);
  const int rc = connect(fd, res->ai_addr, res->ai_addrlen);
  const int err = errno;
  freeaddrinfo(res);
  if (rc != 0 && err != EINPROGRESS) {
    close(fd);
    return -1;
  }
  pthread_mutex_lock(&N.lock);
  Sock *s = alloc_sock(fd, CONNECTING);
  const int id = s ? s->id : -1;
  pthread_mutex_unlock(&N.lock);
  if (!s) close(fd);
  return id;
}

bool net_send(int connection, const void *data, size_t size) {
  if (size > NET_MAX_PACKET) return false;
  pthread_mutex_lock(&N.lock);
  Sock *s = find(connection);
  bool ok = s && (s->state == OPEN || s->state == CONNECTING);
  if (ok) {
    // Bytes already sent are dropped from the front before the queue grows.
    if (s->out_sent > 0 && s->out_sent == s->out_size) s->out_sent = s->out_size = 0;
    const size_t need = s->out_size + HEADER + size;
    if (need > s->out_cap) {
      if (s->out_sent > 0) {
        memmove(s->out, s->out + s->out_sent, s->out_size - s->out_sent);
        s->out_size -= s->out_sent;
        s->out_sent = 0;
      }
      size_t cap = s->out_cap ? s->out_cap : 4096;
      while (cap < s->out_size + HEADER + size) cap *= 2;
      s->out = realloc(s->out, cap);
      s->out_cap = cap;
    }
    uint8_t *p = s->out + s->out_size;
    p[0] = (uint8_t)size;
    p[1] = (uint8_t)(size >> 8);
    p[2] = (uint8_t)(size >> 16);
    p[3] = (uint8_t)(size >> 24);
    memcpy(p + HEADER, data, size);
    s->out_size += HEADER + size;
    const size_t pending = s->out_size - s->out_sent;
    if (pending >= s->warn_at) {
      s->warn_at *= 2;
      s->warn_pending = true;
    }
  }
  pthread_mutex_unlock(&N.lock);
  return ok;
}

void net_close(int id) {
  pthread_mutex_lock(&N.lock);
  Sock *s = find(id);
  if (s) release(s);
  pthread_mutex_unlock(&N.lock);
}

// Copies a packet into the arena of this poll and returns its offset there.
static size_t arena_put(const uint8_t *data, size_t size) {
  if (N.arena_size + size > N.arena_cap) {
    size_t cap = N.arena_cap ? N.arena_cap : 65536;
    while (cap < N.arena_size + size) cap *= 2;
    N.arena = realloc(N.arena, cap);
    N.arena_cap = cap;
  }
  memcpy(N.arena + N.arena_size, data, size);
  N.arena_size += size;
  return N.arena_size - size;
}

static void flush(Sock *s) {
  while (s->state == OPEN && s->out_sent < s->out_size) {
#ifdef MSG_NOSIGNAL
    const ssize_t n = send(s->fd, s->out + s->out_sent, s->out_size - s->out_sent, MSG_NOSIGNAL);
#else
    const ssize_t n = send(s->fd, s->out + s->out_sent, s->out_size - s->out_sent, 0);
#endif
    if (n > 0) {
      s->out_sent += (size_t)n;
    } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
      break;
    } else {
      kill_sock(s);
    }
  }
  if (s->state == OPEN && s->out_sent == s->out_size) {
    s->out_sent = s->out_size = 0;
    s->warn_at = NET_WARN_PENDING;
  }
}

static void receive(Sock *s) {
  for (;;) {
    if (s->in_cap - s->in_size < 65536) {
      s->in_cap = s->in_cap ? s->in_cap * 2 : 131072;
      s->in = realloc(s->in, s->in_cap);
    }
    const ssize_t n = recv(s->fd, s->in + s->in_size, s->in_cap - s->in_size, 0);
    if (n > 0) {
      s->in_size += (size_t)n;
      // Leave what has arrived to be parsed before reading without bound.
      if (s->in_size >= 2 * NET_MAX_PACKET) return;
      continue;
    }
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return;
    // 0: the other side closed. Packets already complete are still delivered first.
    close(s->fd);
    s->fd = -1;
    return;
  }
}

int net_poll(Net_Event *events, int max) {
  pthread_mutex_lock(&N.lock);
  N.arena_size = 0;
  int count = 0;
  // Offsets into the arena are stored first: the arena may move while it grows.
  static size_t offsets[4096];
  if (max > 4096) max = 4096;

  for (int i = 0; i < MAX_SOCKETS && count < max; i++) {
    Sock *s = &N.socks[i];
    if (s->state == LISTENING) {
      for (;;) {
        const int fd = accept(s->fd, NULL, NULL);
        if (fd < 0) break;
        prepare(fd);
        Sock *c = alloc_sock(fd, OPEN);
        if (!c) {
          close(fd);
          break;
        }
        c->listener = s->id;
        c->accept_pending = true;
      }
    }
  }

  for (int i = 0; i < MAX_SOCKETS && count < max; i++) {
    Sock *s = &N.socks[i];
    if (s->state == FREE || s->state == LISTENING) continue;

    if (s->accept_pending) {
      s->accept_pending = false;
      events[count++] = (Net_Event){.type = NET_EVENT_ACCEPT, .id = s->id, .listener = s->listener};
      if (count == max) break;
    }
    if (s->state == CONNECTING) {
      struct pollfd p = {.fd = s->fd, .events = POLLOUT};
      if (poll(&p, 1, 0) > 0) {
        int err = 0;
        socklen_t len = sizeof(err);
        getsockopt(s->fd, SOL_SOCKET, SO_ERROR, &err, &len);
        if (err == 0 && !(p.revents & (POLLERR | POLLHUP))) {
          s->state = OPEN;
          events[count++] = (Net_Event){.type = NET_EVENT_CONNECT, .id = s->id};
          if (count == max) break;
        } else {
          kill_sock(s);
        }
      }
    }
    if (s->state == OPEN) {
      flush(s);
      if (s->state == OPEN) receive(s);
    }
    // Whole packets that have arrived, also from a connection that has just closed.
    size_t at = 0;
    bool broken = false;
    while (s->in_size - at >= HEADER && count < max) {
      const uint8_t *p = s->in + at;
      const uint32_t size = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
      if (size > NET_MAX_PACKET) {
        LOG_ERROR("[net] connection %d announced a packet of %u bytes; closing it\n", s->id, size);
        broken = true;
        break;
      }
      if (s->in_size - at < HEADER + (size_t)size) break;
      offsets[count] = arena_put(p + HEADER, size);
      events[count++] = (Net_Event){.type = NET_EVENT_DATA, .id = s->id, .size = size};
      at += HEADER + size;
    }
    if (at > 0) {
      memmove(s->in, s->in + at, s->in_size - at);
      s->in_size -= at;
    }
    if (count == max) break;
    if (broken) kill_sock(s);
    if (s->state == OPEN && s->fd < 0) s->state = DEAD;  // closed by the other side, all its packets delivered
    if (s->state == OPEN && s->warn_pending) {
      s->warn_pending = false;
      events[count++] = (Net_Event){.type = NET_EVENT_WARNING, .id = s->id, .size = (uint32_t)(s->out_size - s->out_sent)};
      if (count == max) break;
    }
    if (s->state == DEAD) {
      events[count++] = (Net_Event){.type = NET_EVENT_CLOSE, .id = s->id};
      release(s);
    }
  }

  for (int i = 0; i < count; i++)
    if (events[i].type == NET_EVENT_DATA) events[i].data = N.arena + offsets[i];
  pthread_mutex_unlock(&N.lock);
  return count;
}

#endif
