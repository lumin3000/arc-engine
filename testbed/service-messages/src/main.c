#include "bedrock/engine_main.h"
#include "bindings/diag_bindings.h"
#include "bindings/engine_bindings.h"
#include "bindings/loader_buffer.h"
#include "serialize.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static void service_messages_register_bindings(JSContext *js_ctx) {
  js_init_loader_module(js_ctx);
  js_init_diag_module(js_ctx);
  js_init_engine_module(js_ctx);
}

// Verify qjs_seri_unpack rejects malformed TYPE_REF indices (id <= 0,
// id == ref_count, id > ref_count) and invalid ancestor references without
// out-of-bounds reads under ASan.
static JSValue js_seri_check_malformed_bounds(JSContext *ctx,
                                              JSValueConst this_val,
                                              int argc,
                                              JSValueConst *argv) {
  (void)this_val;
  (void)argc;
  (void)argv;

  // Case 1: One marked empty object (stored at ref id=1, so ref_count == 2),
  // followed by an extended TYPE_REF requesting id=2 (== ref_count, 1 past valid).
  {
    uint8_t payload[] = {
        COMBINE_TYPE(TYPE_TABLE_MARK, 0),
        COMBINE_TYPE(TYPE_BOOLEAN, TYPE_BOOLEAN_NIL),
        COMBINE_TYPE(TYPE_REF, EXTEND_NUMBER),
        COMBINE_TYPE(TYPE_NUMBER, TYPE_NUMBER_BYTE),
        2,
    };
    uint8_t buf[4 + sizeof(payload)];
    int32_t len = (int32_t)sizeof(payload);
    memcpy(buf, &len, 4);
    memcpy(buf + 4, payload, sizeof(payload));

    JSValue *vals = NULL;
    int count = 0;
    int rc = qjs_seri_unpack(ctx, buf, &vals, &count);
    if (rc == 0) {
      for (int i = 0; i < count; i++) JS_FreeValue(ctx, vals[i]);
      free(vals);
      return JS_ThrowInternalError(
          ctx, "malformed ref id == ref_count (2) unexpectedly succeeded");
    }
  }

  // Case 2: Extended TYPE_REF requesting id=1 when no marked table exists (ref_count == 0).
  {
    uint8_t payload[] = {
        COMBINE_TYPE(TYPE_REF, EXTEND_NUMBER),
        COMBINE_TYPE(TYPE_NUMBER, TYPE_NUMBER_BYTE),
        1,
    };
    uint8_t buf[4 + sizeof(payload)];
    int32_t len = (int32_t)sizeof(payload);
    memcpy(buf, &len, 4);
    memcpy(buf + 4, payload, sizeof(payload));

    JSValue *vals = NULL;
    int count = 0;
    int rc = qjs_seri_unpack(ctx, buf, &vals, &count);
    if (rc == 0) {
      for (int i = 0; i < count; i++) JS_FreeValue(ctx, vals[i]);
      free(vals);
      return JS_ThrowInternalError(
          ctx, "malformed ref id=1 with empty ref_table unexpectedly succeeded");
    }
  }

  // Case 3: Ancestor TYPE_REF at top level (depth == 0).
  {
    uint8_t payload[] = {
        COMBINE_TYPE(TYPE_REF, 0),
    };
    uint8_t buf[4 + sizeof(payload)];
    int32_t len = (int32_t)sizeof(payload);
    memcpy(buf, &len, 4);
    memcpy(buf + 4, payload, sizeof(payload));

    JSValue *vals = NULL;
    int count = 0;
    int rc = qjs_seri_unpack(ctx, buf, &vals, &count);
    if (rc == 0) {
      for (int i = 0; i < count; i++) JS_FreeValue(ctx, vals[i]);
      free(vals);
      return JS_ThrowInternalError(
          ctx, "malformed ancestor ref at depth 0 unexpectedly succeeded");
    }
  }

  return JS_TRUE;
}

static void register_seri_test_bindings(JSContext *ctx) {
  JSValue global = JS_GetGlobalObject(ctx);
  JSValue obj = JS_NewObject(ctx);
  JS_SetPropertyStr(
      ctx, obj, "checkMalformedBounds",
      JS_NewCFunction(ctx, js_seri_check_malformed_bounds, "checkMalformedBounds", 0));
  JS_SetPropertyStr(ctx, global, "seriTest", obj);
  JS_FreeValue(ctx, global);
}

int main(int argc, char *argv[]) {
  Engine_Config cfg = {
      .window_title = "service-messages",
      .window_w = 640,
      .window_h = 360,
      .default_run_mode = "full",
      .disable_default_camera_controls = true,
      .register_main_js_bindings = service_messages_register_bindings,
      .register_render_js_bindings = service_messages_register_bindings,
      .on_register_js_bindings = register_seri_test_bindings,
  };
  Arc_Engine *eng = arc_engine_create(&cfg, argc, argv);
  if (!eng) return 1;
  return arc_engine_run(eng);
}
