#include "net_bindings.h"
#include "bedrock/net/net.h"

// net.listen(address, port) -> listener id, or -1
static JSValue js_listen(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  int32_t port;
  if (argc != 2 || JS_ToInt32(ctx, &port, argv[1])) return JS_ThrowTypeError(ctx, "net.listen(address, port)");
  const char *address = JS_ToCString(ctx, argv[0]);
  if (!address) return JS_EXCEPTION;
  const int id = net_listen(address, port);
  JS_FreeCString(ctx, address);
  return JS_NewInt32(ctx, id);
}

// net.connect(address, port) -> connection id, or -1; "connect" or "close" follows from net.poll
static JSValue js_connect(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  int32_t port;
  if (argc != 2 || JS_ToInt32(ctx, &port, argv[1])) return JS_ThrowTypeError(ctx, "net.connect(address, port)");
  const char *address = JS_ToCString(ctx, argv[0]);
  if (!address) return JS_EXCEPTION;
  const int id = net_connect(address, port);
  JS_FreeCString(ctx, address);
  return JS_NewInt32(ctx, id);
}

static JSValue js_port(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  int32_t id;
  if (argc != 1 || JS_ToInt32(ctx, &id, argv[0])) return JS_ThrowTypeError(ctx, "net.port(listener)");
  return JS_NewInt32(ctx, net_port(id));
}

// net.send(connection, bytes) -> false if the connection is gone or the packet too long.
// bytes: an ArrayBuffer or a typed array (its own range of the buffer).
static JSValue js_send(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  int32_t id;
  if (argc != 2 || JS_ToInt32(ctx, &id, argv[0])) return JS_ThrowTypeError(ctx, "net.send(connection, bytes)");
  size_t size = 0, offset = 0;
  uint8_t *bytes = NULL;
  if (JS_IsArrayBuffer(argv[1])) {
    bytes = JS_GetArrayBuffer(ctx, &size, argv[1]);
    if (!bytes) return JS_EXCEPTION;
  } else {
    size_t element;
    JSValue buffer = JS_GetTypedArrayBuffer(ctx, argv[1], &offset, &size, &element);
    if (JS_IsException(buffer)) return JS_EXCEPTION;
    size_t whole;
    bytes = JS_GetArrayBuffer(ctx, &whole, buffer);
    JS_FreeValue(ctx, buffer);
    if (!bytes) return JS_EXCEPTION;
  }
  return JS_NewBool(ctx, net_send(id, bytes + offset, size));
}

static JSValue js_close(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  int32_t id;
  if (argc != 1 || JS_ToInt32(ctx, &id, argv[0])) return JS_ThrowTypeError(ctx, "net.close(id)");
  net_close(id);
  return JS_UNDEFINED;
}

// net.poll() -> array of events, in order:
//   {type: "accept", id, listener}   {type: "connect", id}   {type: "data", id, data: ArrayBuffer}
//   {type: "close", id}              {type: "warning", id, pending}
static JSValue js_poll(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val; (void)argc; (void)argv;
  static const char *const names[] = {"", "accept", "connect", "data", "close", "warning"};
  JSValue list = JS_NewArray(ctx);
  uint32_t n = 0;
  Net_Event events[256];
  for (;;) {
    const int count = net_poll(events, 256);
    for (int i = 0; i < count; i++) {
      const Net_Event *e = &events[i];
      JSValue obj = JS_NewObject(ctx);
      JS_SetPropertyStr(ctx, obj, "type", JS_NewString(ctx, names[e->type]));
      JS_SetPropertyStr(ctx, obj, "id", JS_NewInt32(ctx, e->id));
      if (e->type == NET_EVENT_ACCEPT) JS_SetPropertyStr(ctx, obj, "listener", JS_NewInt32(ctx, e->listener));
      if (e->type == NET_EVENT_DATA) JS_SetPropertyStr(ctx, obj, "data", JS_NewArrayBufferCopy(ctx, e->data, e->size));
      if (e->type == NET_EVENT_WARNING) JS_SetPropertyStr(ctx, obj, "pending", JS_NewUint32(ctx, e->size));
      JS_SetPropertyUint32(ctx, list, n++, obj);
    }
    if (count < 256) break;
  }
  return list;
}

int js_init_net_module(JSContext *ctx) {
  JSValue global = JS_GetGlobalObject(ctx);
  JSValue obj = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, obj, "listen", JS_NewCFunction(ctx, js_listen, "listen", 2));
  JS_SetPropertyStr(ctx, obj, "connect", JS_NewCFunction(ctx, js_connect, "connect", 2));
  JS_SetPropertyStr(ctx, obj, "port", JS_NewCFunction(ctx, js_port, "port", 1));
  JS_SetPropertyStr(ctx, obj, "send", JS_NewCFunction(ctx, js_send, "send", 2));
  JS_SetPropertyStr(ctx, obj, "close", JS_NewCFunction(ctx, js_close, "close", 1));
  JS_SetPropertyStr(ctx, obj, "poll", JS_NewCFunction(ctx, js_poll, "poll", 0));
  JS_SetPropertyStr(ctx, obj, "MAX_PACKET", JS_NewUint32(ctx, NET_MAX_PACKET));
  JS_SetPropertyStr(ctx, global, "net", obj);
  JS_FreeValue(ctx, global);
  return 0;
}
