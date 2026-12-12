#ifndef ARC_NET_BINDINGS_H
#define ARC_NET_BINDINGS_H

#include "quickjs.h"

// globalThis.net: the script side of bedrock/net/net.h.
int js_init_net_module(JSContext *ctx);

#endif
