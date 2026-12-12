#ifndef ARC_NET_H
#define ARC_NET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// net module: connections and packets, nothing else. It does not know what
// the packets mean. One transport so far: TCP, with every packet preceded by
// its length (4 bytes, little-endian), so what one side sends as a packet the
// other receives as the same packet, in order.
//
// Nothing here blocks. net_poll does all the work that has become possible
// (accepting, finishing connects, reading, writing) and reports what happened.
// The functions may be called from any thread; calls are serialised inside.

#define NET_MAX_PACKET (4u * 1024u * 1024u)   // a longer packet is refused on send and closes the connection on receive
#define NET_WARN_PENDING (1024u * 1024u)       // first backlog warning; each later one at twice the last

typedef enum {
    NET_EVENT_ACCEPT = 1,   // id: the new connection; listener: who accepted it
    NET_EVENT_CONNECT = 2,  // id: a net_connect that is now open
    NET_EVENT_DATA = 3,     // id; data and size: one packet
    NET_EVENT_CLOSE = 4,    // id: closed by the other side, failed, or broke the packet rules; the id is gone
    NET_EVENT_WARNING = 5,  // id; size: bytes waiting to be sent on it
} Net_Event_Type;

typedef struct {
    Net_Event_Type type;
    int id;
    int listener;
    const uint8_t *data;  // valid until the next net_poll
    uint32_t size;
} Net_Event;

void net_init(void);
void net_shutdown(void);  // closes everything

// Ids are positive and never reused within a run. A negative result is a failure.
int net_listen(const char *address, int port);   // port 0: any free port, see net_port
int net_port(int listener);                      // the port a listener is bound to, or -1
int net_connect(const char *address, int port);  // the connection opens (or closes) in a later net_poll

// Queues one packet. False if the connection does not exist or is closed, or the packet is too long.
bool net_send(int connection, const void *data, size_t size);
// Closes a listener or a connection; nothing more is reported for it. Packets not yet sent are dropped.
void net_close(int id);

// Fills events[0..max) and returns how many. Call again while it returns max.
int net_poll(Net_Event *events, int max);

#endif
