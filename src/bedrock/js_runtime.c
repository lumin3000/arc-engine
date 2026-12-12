
#include "js_runtime.h"
#include "js_runtime_internal.h"
#include "engine_main.h"
#include "engine_module.h"
#include "engine_state.h"
#include "../log.h"
#include "jtask.h"
#include "jtask_api.h"
#include "jtask_host.h"
#include "gfx/render.h"
#include "message.h"
#include "quickjs-libc.h"
#include "quickjs.h"
#include "quickjs_searchpath.h"
#include "serialize.h"
#include "service.h"
#include "service_shim.h"
#if defined(_WIN32)
#include <windows.h>
#else
#include <dirent.h>
#include <pthread.h>
#endif
#include <stdatomic.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "platform.h"

// Services register themselves under a name (message.register_service). The
// host itself needs two of them: the one frame requests go to and the one
// standard-input commands go to; which names those are comes from Engine_Config.
#define MAX_NAMED_SERVICES 32
static struct { char name[32]; unsigned id; } g_named_services[MAX_NAMED_SERVICES];
static int g_named_service_count = 0;
static atomic_flag g_named_services_lock = ATOMIC_FLAG_INIT;  // held for a few instructions at a time
static void named_services_enter(void) { while (atomic_flag_test_and_set(&g_named_services_lock)) {} }
static void named_services_leave(void) { atomic_flag_clear(&g_named_services_lock); }
static service_id g_render_service_id = {0};  // frame requests
static service_id g_game_service_id = {0};    // standard-input commands, mod scripts

static bool named_service_set(const char *name, unsigned id) {
  bool ok = true;
  named_services_enter();
  int i = 0;
  while (i < g_named_service_count && strcmp(g_named_services[i].name, name) != 0) i++;
  if (i == MAX_NAMED_SERVICES || strlen(name) >= sizeof(g_named_services[0].name)) {
    ok = false;
  } else {
    if (i == g_named_service_count) {
      strcpy(g_named_services[i].name, name);
      g_named_service_count++;
    }
    g_named_services[i].id = id;
    if (strcmp(name, engine_frame_service_name()) == 0) g_render_service_id.id = id;
    if (strcmp(name, engine_command_service_name()) == 0) g_game_service_id.id = id;
  }
  named_services_leave();
  return ok;
}

static unsigned named_service_get(const char *name) {
  unsigned id = 0;
  named_services_enter();
  for (int i = 0; i < g_named_service_count; i++)
    if (strcmp(g_named_services[i].name, name) == 0) id = g_named_services[i].id;
  named_services_leave();
  return id;
}

static void named_services_clear(void) {
  named_services_enter();
  g_named_service_count = 0;
  g_render_service_id.id = g_game_service_id.id = 0;
  named_services_leave();
}

static atomic_int g_render_service_ready = 0;
#if defined(_WIN32)
static DWORD g_render_thread;
#else
static pthread_t g_render_thread;
#endif
bool js_runtime_is_render_thread(void) {
#if defined(_WIN32)
  return GetCurrentThreadId() == g_render_thread;
#else
  return pthread_equal(pthread_self(), g_render_thread);
#endif
}

void js_runtime_assert_render_thread(void) {
  if (!js_runtime_is_render_thread()) { LOG_ERROR("JS render on non-render thread\n"); abort(); }
}


static int g_render_ctx_modules_initialized = 0;

/* Host owns the outbound queue. Worker result publication uses atomics. */
static atomic_uint g_host_generation;
static atomic_uint g_frame_acked;
static atomic_uint g_frame_beats;
static atomic_int g_host_failed;
static atomic_uint g_next_frame;
static atomic_uint g_gpu_submissions;
static int g_stopping;
static unsigned g_out_count;
struct host_message { struct message *message; struct host_message *next; };
static struct host_message *g_out_head, *g_out_tail;

static int host_enqueue(struct message *message) {
  if (!message) return -1;
  if (g_out_count == 256) { message_delete(message); return -1; }
  struct host_message *node = malloc(sizeof(*node));
  if (!node) { message_delete(message); return -1; }
  *node = (struct host_message){message, NULL};
  if (g_out_tail) g_out_tail->next = node; else g_out_head = node;
  g_out_tail = node;
  ++g_out_count;
  return 0;
}
// Returns 1 when the queue head stays queued on a busy result (caller
// should stop this flush round); 0 when progress was made — a message
// was sent, a failed one was dropped, or the queue is empty.
static int host_flush(void) {
  /* One attempt per host turn; busy retains the entire message. */
  if (!g_out_head) return 0;
  struct host_message *node = g_out_head;
  int result = jtask_post_message(node->message->to, node->message);
  if (result == 1) return 1;
  if (result < 0) { message_delete(node->message); atomic_store(&g_host_failed, 1); }
  g_out_head = node->next;
  if (!g_out_head) g_out_tail = NULL;
  free(node);
  --g_out_count;
  return 0;
}

static uint64_t g_js_frame_start_us = 0;
#define JS_FRAME_TIMEOUT_US 5000000ULL

static uint64_t effective_js_timeout_us(void) {
  Arc_Engine_State *st = arc_engine_state();
  if (st->js_exec_timeout_configured) {
    return st->js_exec_timeout_us;
  }
  return JS_FRAME_TIMEOUT_US;
}

static uint64_t get_time_us(void) {
  struct timeval tv;
  gettimeofday(&tv, NULL);
  return (uint64_t)tv.tv_sec * 1000000 + tv.tv_usec;
}

static int js_interrupt_handler(JSRuntime *rt, void *opaque) {
  (void)rt;
  (void)opaque;
  uint64_t budget_us = effective_js_timeout_us();
  if (g_js_frame_start_us == 0 || budget_us == 0) return 0;
  uint64_t elapsed = get_time_us() - g_js_frame_start_us;
  if (elapsed > budget_us) {
    fprintf(stderr, "\n[TIMEOUT] JS execution exceeded %llu ms! Interrupting...\n",
            (unsigned long long)(budget_us / 1000ULL));
    return 1;
  }
  return 0;
}

static atomic_int g_js_error_count = 0;
static int g_js_error_threshold = 10;

static bool is_react_sentinel_error(const char *msg) {
  if (!msg) return false;
  if (strstr(msg, "not a real error")) return true;
  if (strstr(msg, "react-stack-top-frame")) return true;
  if (strstr(msg, "selective hydration")) return true;
  return false;
}

static void arc_js_error_handler(const char *msg, const char *stack) {

  if (is_react_sentinel_error(msg)) return;

  g_js_error_count++;

  if (g_log_level >= LOG_LEVEL_NORMAL) {
    fprintf(stderr, "\n[JS_ERROR #%d] %s\n", g_js_error_count, msg);
    if (stack) {
      fprintf(stderr, "%s\n", stack);
    }
    fflush(stderr);
  }

  if (g_js_error_count >= g_js_error_threshold) {
    fprintf(stderr, "[JS_ERROR] Error threshold reached (%d), consider restart\n",
            g_js_error_count);
  }
}

int js_runtime_get_error_count(void) {
  return g_js_error_count;
}

void js_runtime_frame_counters(uint64_t *beats, uint64_t *frames) {
  if (beats) *beats = atomic_load(&g_frame_beats);
  if (frames) *frames = g_gpu_submissions;
}

void js_runtime_reset_error_count(void) {
  g_js_error_count = 0;
}

JSContext *g_bootstrap_ctx = NULL;
static bool g_initialized = false;
static JSRuntime *g_runtime = NULL;
static JSContext *g_context = NULL;

JSContext *js_runtime_get_context(void) {
  return g_context;
}

static void dup_str(char **dst, const char *src) {
  if (*dst) free(*dst);
  *dst = src ? strdup(src) : NULL;
}

void js_runtime_set_bootstrap_path(const char *path) {
  dup_str(&arc_engine_state()->js_bootstrap_path, path);
}

void js_runtime_set_main_script_path(const char *path) {
  dup_str(&arc_engine_state()->js_main_script_path, path);
}

void js_runtime_set_game_bindings_registrar(JS_Runtime_Game_Bindings_Fn fn) {
  arc_engine_state()->js_game_bindings_fn = fn;
}

static int eval_buf(JSContext *ctx, const void *buf, int buf_len,
                    const char *filename, int eval_flags) {
  JSValue val = JS_Eval(ctx, buf, buf_len, filename, eval_flags);
  int ret = 0;

  if (JS_IsException(val)) {
    js_std_dump_error(ctx);
    ret = -1;
  }

  JSContext *pctx;
  for (;;) {
    int err = JS_ExecutePendingJob(JS_GetRuntime(ctx), &pctx);
    if (err <= 0) {
      if (err < 0)
        js_std_dump_error(pctx);
      break;
    }
  }

  JS_FreeValue(ctx, val);
  return ret;
}

static int eval_file(JSContext *ctx, const char *filename) {
  size_t buf_len;
  uint8_t *buf = js_load_file(ctx, &buf_len, filename);
  if (!buf) {
    LOG_ERROR("Failed to load %s\n", filename);
    return -1;
  }
  int ret = eval_buf(ctx, buf, buf_len, filename, JS_EVAL_TYPE_GLOBAL);
  js_free(ctx, buf);
  return ret;
}

static JSValue js_std_loadfile(JSContext *ctx, JSValueConst this_val, int argc,
                               JSValueConst *argv) {
  if (argc < 1)
    return JS_ThrowTypeError(ctx, "loadFile requires 1 argument");

  const char *path = JS_ToCString(ctx, argv[0]);
  if (!path)
    return JS_EXCEPTION;

  // Optional second arg: { binary: true } → return ArrayBuffer; default string.
  int binary = 0;
  if (argc >= 2 && JS_IsObject(argv[1])) {
    JSValue bin_val = JS_GetPropertyStr(ctx, argv[1], "binary");
    binary = JS_ToBool(ctx, bin_val);
    JS_FreeValue(ctx, bin_val);
    if (binary < 0) {
      JS_FreeCString(ctx, path);
      return JS_EXCEPTION;
    }
  }

  size_t buf_len;
  uint8_t *buf = js_load_file(ctx, &buf_len, path);
  JS_FreeCString(ctx, path);

  if (!buf)
    return JS_NULL;

  JSValue result;
  if (binary) {
    result = JS_NewArrayBufferCopy(ctx, buf, buf_len);
  } else {
    result = JS_NewStringLen(ctx, (const char *)buf, buf_len);
  }
  js_free(ctx, buf);
  return result;
}

static JSValue js_load_module(JSContext *ctx, JSValueConst this_val, int argc,
                              JSValueConst *argv) {
  if (argc < 1)
    return JS_ThrowTypeError(ctx, "loadModule requires at least 1 argument");

  const char *name = JS_ToCString(ctx, argv[0]);
  if (!name)
    return JS_EXCEPTION;

  const char *search_path =
      argc > 1 ? JS_ToCString(ctx, argv[1]) : "test/?.js;service/?.js";

  JSValue global = JS_GetGlobalObject(ctx);
  JSValue search_func = JS_GetPropertyStr(ctx, global, "searchPath");

  if (JS_IsUndefined(search_func)) {
    JS_FreeCString(ctx, name);
    if (argc > 1)
      JS_FreeCString(ctx, search_path);
    JS_FreeValue(ctx, global);
    return JS_ThrowReferenceError(ctx, "searchPath is not defined");
  }

  JSValue args[2] = {argv[0], JS_NewString(ctx, search_path)};
  JSValue path_result = JS_Call(ctx, search_func, global, 2, args);
  JS_FreeValue(ctx, args[1]);
  JS_FreeValue(ctx, search_func);
  JS_FreeValue(ctx, global);

  if (JS_IsException(path_result)) {
    JS_FreeCString(ctx, name);
    if (argc > 1)
      JS_FreeCString(ctx, search_path);
    return JS_EXCEPTION;
  }

  const char *file_path = JS_ToCString(ctx, path_result);
  JS_FreeValue(ctx, path_result);

  if (!file_path) {
    JS_FreeCString(ctx, name);
    if (argc > 1)
      JS_FreeCString(ctx, search_path);
    return JS_ThrowInternalError(ctx, "Module not found: %s", name);
  }

  size_t buf_len;
  uint8_t *buf = js_load_file(ctx, &buf_len, file_path);
  if (!buf) {
    JS_FreeCString(ctx, name);
    if (argc > 1)
      JS_FreeCString(ctx, search_path);
    JS_FreeCString(ctx, file_path);
    return JS_ThrowInternalError(ctx, "Failed to load file: %s", file_path);
  }

  const char *prefix = "(function() {\n";
  const char *suffix = "\n})()";
  size_t wrapped_len = strlen(prefix) + buf_len + strlen(suffix) + 1;

  char *wrapped = js_malloc(ctx, wrapped_len);
  if (!wrapped) {
    js_free(ctx, buf);
    JS_FreeCString(ctx, name);
    if (argc > 1)
      JS_FreeCString(ctx, search_path);
    JS_FreeCString(ctx, file_path);
    return JS_ThrowInternalError(ctx, "Out of memory");
  }

  sprintf(wrapped, "%s%.*s%s", prefix, (int)buf_len, buf, suffix);

  JSValue result =
      JS_Eval(ctx, wrapped, wrapped_len - 1, file_path, JS_EVAL_TYPE_GLOBAL);

  js_free(ctx, wrapped);
  js_free(ctx, buf);
  JS_FreeCString(ctx, name);
  if (argc > 1)
    JS_FreeCString(ctx, search_path);
  JS_FreeCString(ctx, file_path);

  return result;
}

static void do_inject_render_modules(JSContext *ctx) {
  if (g_render_ctx_modules_initialized)
    return;

  struct jtask *task = jtask_get_instance();
  if (!task)
    return;

  Engine_JS_Bindings_Registrar render_registrar =
      arc_engine_state()->js_render_bindings_registrar;
  if (!render_registrar && arc_engine_modules())
    render_registrar = arc_engine_register_module_bindings;
  if (!render_registrar) {
    LOG_ERROR("[JSRuntime] render_bindings_registrar not set; "
              "render_service context will have no engine bindings\n");
    g_render_ctx_modules_initialized = 1;
    return;
  }

  if (g_render_service_id.id != 0) {
    JSContext *render_ctx =
        (JSContext *)service_get_context(task->services, g_render_service_id);
    if (render_ctx) {
      if (render_ctx != ctx) {
        LOG_ERROR("render binding injection outside owning context\n");
        abort();
      }
      render_registrar(render_ctx);
      g_render_ctx_modules_initialized = 1;
      LOG_VERBOSE(
          "[JSRuntime] render_service context modules injected (Sync)\n");
    }
  }
}

static int g_mod_scripts_loaded = 0;

static void do_load_mod_scripts(JSContext *ctx) {
  if (g_mod_scripts_loaded) return;

  struct jtask *task = jtask_get_instance();
  if (!task) return;
  if (g_game_service_id.id == 0) return;

  JSContext *game_ctx =
      (JSContext *)service_get_context(task->services, g_game_service_id);
  if (game_ctx && game_ctx != ctx) {
    LOG_ERROR("mod evaluation outside owning context\n");
    abort();
  }
  if (!game_ctx) {
    LOG_ERROR("[mod_scripts] cannot get game_service context\n");
    return;
  }

  FILE *fp = fopen("data/mods/load_order.txt", "r");
  if (!fp) {
    LOG_INFO("[mod_scripts] no load_order.txt, skipping\n");
    g_mod_scripts_loaded = 1;
    return;
  }

  char line[256];
  int total_files = 0;
  int total_mods = 0;

  while (fgets(line, sizeof(line), fp)) {

    char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    size_t len = strlen(p);
    while (len > 0 && (p[len-1] == '\n' || p[len-1] == '\r' || p[len-1] == ' ')) {
      p[--len] = '\0';
    }
    if (len == 0 || p[0] == '#') continue;

    char scripts_dir[512];
    snprintf(scripts_dir, sizeof(scripts_dir), "data/mods/%s/scripts", p);

#if defined(_WIN32)
    char search_pattern[512];
    snprintf(search_pattern, sizeof(search_pattern), "%s\\*.js", scripts_dir);
    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(search_pattern, &fd);
    if (hFind == INVALID_HANDLE_VALUE) continue;
    total_mods++;
    do {
      const char *fname = fd.cFileName;
      char file_path[768];
      snprintf(file_path, sizeof(file_path), "%s/%s", scripts_dir, fname);
#else
    DIR *dir = opendir(scripts_dir);
    if (!dir) continue;
    total_mods++;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
      size_t nlen = strlen(ent->d_name);
      if (nlen < 4 || strcmp(ent->d_name + nlen - 3, ".js") != 0) continue;
      char file_path[768];
      snprintf(file_path, sizeof(file_path), "%s/%s", scripts_dir, ent->d_name);
#endif

      LOG_INFO("[mod_scripts] loading %s\n", file_path);

      size_t buf_len;
      uint8_t *buf = js_load_file(game_ctx, &buf_len, file_path);
      if (!buf) {
        LOG_ERROR("[mod_scripts] failed to read %s\n", file_path);
        continue;
      }

      const char *prefix = "(function() {\n";
      const char *suffix = "\n})();";
      size_t wrapped_len = strlen(prefix) + buf_len + strlen(suffix);
      char *wrapped = malloc(wrapped_len + 1);
      if (!wrapped) {
        js_free(game_ctx, buf);
        LOG_ERROR("[mod_scripts] OOM wrapping %s\n", file_path);
        continue;
      }
      memcpy(wrapped, prefix, strlen(prefix));
      memcpy(wrapped + strlen(prefix), buf, buf_len);
      memcpy(wrapped + strlen(prefix) + buf_len, suffix, strlen(suffix));
      wrapped[wrapped_len] = '\0';
      js_free(game_ctx, buf);

      JSValue result = JS_Eval(game_ctx, wrapped, wrapped_len, file_path, JS_EVAL_TYPE_GLOBAL);
      free(wrapped);

      if (JS_IsException(result)) {
        LOG_ERROR("[mod_scripts] eval failed: %s\n", file_path);
        js_std_dump_error(game_ctx);
      } else {
        total_files++;
      }
      JS_FreeValue(game_ctx, result);
#if defined(_WIN32)
    } while (FindNextFileA(hFind, &fd));
    FindClose(hFind);
#else
    }
    closedir(dir);
#endif
  }
  fclose(fp);

  LOG_INFO("[mod_scripts] loaded %d files from %d mods\n", total_files, total_mods);
  g_mod_scripts_loaded = 1;
}

static JSValue js_message_inject_render_modules(JSContext *ctx,
                                                JSValueConst this_val, int argc,
                                                JSValueConst *argv) {
  js_runtime_assert_render_thread();
  do_inject_render_modules(ctx);
  return JS_UNDEFINED;
}

static JSValue js_message_load_mod_scripts(JSContext *ctx,
                                           JSValueConst this_val, int argc,
                                           JSValueConst *argv) {
  do_load_mod_scripts(ctx);
  return JS_UNDEFINED;
}

static JSValue js_message_now(JSContext *ctx, JSValueConst this_val, int argc,
                              JSValueConst *argv) {
  // On the fixed frame clock scripts see frame time, so the frame delta they
  // compute from this is the fixed step and not how long the frame really took.
  double frame_seconds;
  if (engine_fixed_frame_time(&frame_seconds))
    return JS_NewBigUint64(ctx, (uint64_t)llround(frame_seconds * 1e6));
  return JS_NewBigUint64(ctx, get_time_us());
}

static JSValue js_message_host_generation(JSContext *ctx, JSValueConst self,
                                          int argc, JSValueConst *argv) {
  return JS_NewUint32(ctx, atomic_load(&g_host_generation));
}
static JSValue js_message_set_ready(JSContext *ctx, JSValueConst self,
                                    int argc, JSValueConst *argv) {
  uint32_t generation;
  if (argc != 2 || JS_ToUint32(ctx, &generation, argv[0]) < 0)
    return JS_ThrowTypeError(ctx, "set_ready requires (generation, success)");
  if (generation != atomic_load(&g_host_generation)) return JS_FALSE;
  int success = JS_ToBool(ctx, argv[1]);
  if (!success) atomic_store(&g_host_failed, 1);
  else atomic_store(&g_render_service_ready, 1);
  return JS_TRUE;
}
static JSValue js_message_frame_result(JSContext *ctx, JSValueConst self,
                                       int argc, JSValueConst *argv) {
  uint32_t generation, frame;
  if (argc != 3 || JS_ToUint32(ctx, &generation, argv[0]) < 0 ||
      JS_ToUint32(ctx, &frame, argv[1]) < 0)
    return JS_ThrowTypeError(ctx, "frame_result requires (generation, frame, success)");
  if (generation != atomic_load(&g_host_generation)) return JS_FALSE;
  // One completed frame may await its receipt while its successor is queued.
  // Reject duplicates, skipped receipts and frames that were never issued.
  if (!frame || frame != atomic_load(&g_frame_acked) + 1 ||
      frame > atomic_load(&g_next_frame)) {
    atomic_store(&g_host_failed, 1);
    return JS_ThrowInternalError(ctx, "unexpected frame receipt");
  }
  if (!JS_ToBool(ctx, argv[2])) atomic_store(&g_host_failed, 1);
  atomic_store(&g_frame_acked, frame);
  return JS_TRUE;
}
/* All GPU work, including after-frame resource release, closes in this call. */
static JSValue js_message_render_frame(JSContext *ctx, JSValueConst self,
                                       int argc, JSValueConst *argv) {
  js_runtime_assert_render_thread();
  if (argc != 1 || !JS_IsFunction(ctx, argv[0]))
    return JS_ThrowTypeError(ctx, "render_frame requires a callback");
  for (const Arc_Module *const *m = arc_engine_modules(); m && *m; m++)
    if ((*m)->before_frame && !(*m)->before_frame())
      return JS_ThrowInternalError(ctx, "module '%s' failed before the frame", (*m)->name);
  // A server host has no renderer: the frame is the callback and nothing else.
  const bool gpu = !engine_server_mode();
  if (gpu) core_render_frame_start();
  JSValue result = JS_Call(ctx, argv[0], JS_UNDEFINED, 0, NULL);
  if (gpu) core_render_frame_end();
  ++g_gpu_submissions;
  return result;
}

static JSValue js_message_register_service(JSContext *ctx,
                                           JSValueConst this_val, int argc,
                                           JSValueConst *argv) {
  if (argc < 2) {
    return JS_ThrowTypeError(ctx,
                             "register_service requires (name, service_id)");
  }

  const char *name = JS_ToCString(ctx, argv[0]);
  if (!name)
    return JS_EXCEPTION;

  int32_t sid;
  if (JS_ToInt32(ctx, &sid, argv[1]) < 0) {
    JS_FreeCString(ctx, name);
    return JS_EXCEPTION;
  }

  const bool stored = named_service_set(name, (unsigned int)sid);
  JSValue result = stored ? JS_UNDEFINED
      : JS_ThrowRangeError(ctx, "register_service: cannot register '%s' (name too long, or %d names in use)",
                           name, MAX_NAMED_SERVICES);
  JS_FreeCString(ctx, name);
  return result;
}

static JSValue js_message_get_service(JSContext *ctx, JSValueConst this_val,
                                      int argc, JSValueConst *argv) {
  if (argc < 1) {
    return JS_ThrowTypeError(ctx, "get_service requires (name)");
  }

  const char *name = JS_ToCString(ctx, argv[0]);
  if (!name)
    return JS_EXCEPTION;

  int32_t sid = (int32_t)named_service_get(name);

  JS_FreeCString(ctx, name);

  if (sid == 0) {
    return JS_UNDEFINED;
  }
  return JS_NewInt32(ctx, sid);
}

int js_init_message_module(JSContext *ctx) {
  // A service listed in Engine_Config.service_bindings runs script the
  // consumer does not trust: it gets the bindings of its listed modules and
  // nothing else from the host.
  {
    const char *service = jtask_service_label(ctx);
    if (arc_engine_service_is_restricted(service)) {
      arc_engine_register_service_bindings(ctx, service);
      return 0;
    }
  }
  JSValue global = JS_GetGlobalObject(ctx);
  JSValue msg_obj = JS_NewObject(ctx);

  JS_SetPropertyStr(ctx, msg_obj, "now",
                    JS_NewCFunction(ctx, js_message_now, "now", 0));
  JS_SetPropertyStr(
      ctx, msg_obj, "register_service",
      JS_NewCFunction(ctx, js_message_register_service, "register_service", 2));
  JS_SetPropertyStr(
      ctx, msg_obj, "get_service",
      JS_NewCFunction(ctx, js_message_get_service, "get_service", 1));
  JS_SetPropertyStr(ctx, msg_obj, "inject_render_modules",
                    JS_NewCFunction(ctx, js_message_inject_render_modules,
                                    "inject_render_modules", 0));
  JS_SetPropertyStr(ctx, msg_obj, "load_mod_scripts",
                    JS_NewCFunction(ctx, js_message_load_mod_scripts,
                                    "load_mod_scripts", 0));
  JS_SetPropertyStr(ctx, msg_obj, "set_ready",
                    JS_NewCFunction(ctx, js_message_set_ready, "set_ready", 2));

  JS_SetPropertyStr(ctx, msg_obj, "host_generation",
                    JS_NewCFunction(ctx, js_message_host_generation, "host_generation", 0));
  JS_SetPropertyStr(ctx, msg_obj, "frame_result",
                    JS_NewCFunction(ctx, js_message_frame_result, "frame_result", 3));
  JS_SetPropertyStr(ctx, msg_obj, "render_frame",
                    JS_NewCFunction(ctx, js_message_render_frame, "render_frame", 1));

  JS_SetPropertyStr(ctx, global, "message", msg_obj);
  JS_FreeValue(ctx, global);

  // jtask weak-links this function and invokes it in every worker ctx
  // (game_service, render_service, loader_service, ...) as well as the
  // bootstrap ctx. The registrar is therefore the single hook that
  // reaches all JSContexts — bedrock stays free of binding-layer includes
  // and the consumer controls which engine bindings are installed.
  Engine_JS_Bindings_Registrar main_registrar =
      arc_engine_state()->js_main_bindings_registrar;
  if (main_registrar) {
    main_registrar(ctx);
  } else if (arc_engine_modules()) {
    arc_engine_register_module_bindings(ctx);
  } else {
    LOG_ERROR("[JSRuntime] js_main_bindings_registrar not set — "
              "worker ctx '%s' will be missing engine globals\n",
              g_run_mode);
  }

  // Game-provided JS bindings must be registered here — before the JS
  // global scope is observed by any jtask service worker. If this runs
  // after scripts/main.js evaluation, worker services can see undefined
  // globals and silently fail.
  JS_Runtime_Game_Bindings_Fn game_bindings_fn =
      arc_engine_state()->js_game_bindings_fn;
  if (game_bindings_fn) {
    game_bindings_fn(ctx);
  }

  {
    JSValue g = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, g, "__RUN_MODE__",
                      JS_NewString(ctx, g_run_mode));
    JS_FreeValue(ctx, g);
  }

  return 0;
}

int js_runtime_init(void) {
  if (g_initialized)
    return 0;

#if defined(_WIN32)
  g_render_thread = GetCurrentThreadId();
#else
  g_render_thread = pthread_self();
#endif
  if (atomic_fetch_add(&g_host_generation, 1) == UINT32_MAX) abort();
  atomic_store(&g_frame_acked, 0);
  atomic_store(&g_host_failed, 0);
  atomic_store(&g_render_service_ready, 0);
  g_next_frame = g_gpu_submissions = 0;
  atomic_store(&g_frame_beats, 0);
  g_stopping = 0;
  atomic_store(&g_js_error_count, 0);
  g_runtime = JS_NewRuntime();
  if (!g_runtime) {
    LOG_ERROR("Failed to create JS runtime\n");
    return -1;
  }

  JS_SetInterruptHandler(g_runtime, js_interrupt_handler, NULL);
  jtask_set_exec_timeout_us(effective_js_timeout_us());
  JS_SetErrorCallback(arc_js_error_handler);

  g_context = JS_NewContext(g_runtime);
  if (!g_context) {
    LOG_ERROR("Failed to create JS context\n");
    JS_FreeRuntime(g_runtime);
    g_runtime = NULL;
    return -1;
  }
  g_bootstrap_ctx = g_context;

  js_init_searchpath(g_context);
  js_std_add_helpers(g_context, 0, NULL);

  {
    JSValue global = JS_GetGlobalObject(g_context);
    JSValue std_obj = JS_NewObject(g_context);
    JS_SetPropertyStr(
        g_context, std_obj, "loadFile",
        JS_NewCFunction(g_context, js_std_loadfile, "loadFile", 1));
    JS_SetPropertyStr(g_context, global, "std", std_obj);
    JS_FreeValue(g_context, global);
  }

  const char *bootstrap_path = arc_engine_state()->js_bootstrap_path;
  jtask_set_bootstrap_path(bootstrap_path ? bootstrap_path
                                          : "external/jtask/jslib/bootstrap.js");

  if (jtask_init_bindings(g_context) < 0) {
    LOG_ERROR("Failed to initialize jtask bindings\n");
    g_initialized = true;
    js_runtime_shutdown();
    return -1;
  }

  // js_init_message_module runs the main binding registrar internally,
  // so on the bootstrap ctx this single call installs the full engine
  // binding set (draw/loader/unified_mesh/graphics/input/font/diag/
  // imgui/batch/engine) plus the message protocol itself. Worker
  // contexts reach the same registrar via jtask's weak-linked
  // invocation of js_init_message_module during service_requiref.
  if (js_init_message_module(g_context) < 0) {
    LOG_ERROR("Failed to initialize message bindings\n");
    g_initialized = true;
    js_runtime_shutdown();
    return -1;
  }

  {
    JSValue global = JS_GetGlobalObject(g_context);
    JS_SetPropertyStr(
        g_context, global, "loadModule",
        JS_NewCFunction(g_context, js_load_module, "loadModule", 2));
    JS_FreeValue(g_context, global);
  }

  JS_SetModuleLoaderFunc2(g_runtime, NULL, js_module_loader, js_module_check_attributes, NULL);

  const char *main_script_override = arc_engine_state()->js_main_script_path;
  const char *script_path = main_script_override ? main_script_override
                                                 : "scripts/main.js";
  if (eval_file(g_context, script_path) < 0) {
    LOG_ERROR("Failed to execute %s\n", script_path);
    g_initialized = true;
    js_runtime_shutdown();
    return -1;
  }

  g_initialized = true;


  {
    struct jtask *task = jtask_get_instance();
    if (task && task->external_message) {
      LOG_VERBOSE("[JSRuntime] external_message queue available\n");
    } else {
      LOG_ERROR("external_message queue not available\n");
    }
  }

  return 0;
}

void js_runtime_shutdown(void) {
  if (!g_initialized)
    return;

  jtask_stop();
#ifdef __EMSCRIPTEN__
  g_stopping = 1;
  if (jtask_try_join() == 0) return;
#else
  jtask_join();
#endif
  jtask_shutdown();

  while (g_out_head) {
    struct host_message *node = g_out_head;
    g_out_head = node->next;
    message_delete(node->message); free(node);
  }
  g_out_tail = NULL;
  g_out_count = 0;
  atomic_store(&g_frame_acked, 0);
  named_services_clear();
  g_render_ctx_modules_initialized = g_mod_scripts_loaded = 0;
  atomic_store(&g_render_service_ready, 0);
  g_bootstrap_ctx = NULL;
  JS_SetErrorCallback(NULL);

  if (g_context) {
    JS_FreeContext(g_context);
    g_context = NULL;
  }
  if (g_runtime) {
    JS_FreeRuntime(g_runtime);
    g_runtime = NULL;
  }

  g_initialized = false;
  LOG_INFO("[Lifecycle] runtime released: workers joined, services/context freed, pending messages=0\n");
}

// True when the line is a JSON object whose "cmd" is the string "eval": the test the render
// service applies before it evaluates the line's "js" text.
static bool stdin_command_is_eval(const char *cmd) {
  JSValue parsed = JS_ParseJSON(g_context, cmd, strlen(cmd), "<stdin>");
  if (JS_IsException(parsed)) {
    JS_FreeValue(g_context, JS_GetException(g_context));
    return false;
  }
  bool is_eval = false;
  if (JS_IsObject(parsed)) {
    JSValue name = JS_GetPropertyStr(g_context, parsed, "cmd");
    if (JS_IsString(name)) {
      const char *text = JS_ToCString(g_context, name);
      is_eval = text && strcmp(text, "eval") == 0;
      JS_FreeCString(g_context, text);
    }
    JS_FreeValue(g_context, name);
  }
  JS_FreeValue(g_context, parsed);
  return is_eval;
}

void js_runtime_handle_external_command(const char *cmd) {
  if (!g_initialized || !g_context) {
    return;
  }

  if (arc_engine_state()->stdin_eval_disabled && stdin_command_is_eval(cmd)) {
    LOG_ERROR("[stdin] eval refused: disabled by Engine_Config.disable_stdin_eval\n");
    return;
  }

  struct jtask *task = jtask_get_instance();
  if (!task || g_game_service_id.id == 0) {
    LOG_VERBOSE("[stdin] game_service not ready, dropping: %s\n", cmd);
    return;
  }

  JSValue pack_args[2] = {JS_NewString(g_context, "external"),
                          JS_NewString(g_context, cmd)};
  int msg_sz = 0;
  void *msg_data = qjs_seri_pack(g_context, pack_args, 2, &msg_sz);
  JS_FreeValue(g_context, pack_args[0]);
  JS_FreeValue(g_context, pack_args[1]);

  if (!msg_data) {
    LOG_ERROR("[stdin] Failed to pack message: %s\n", cmd);
    return;
  }

  struct message m;
  m.from.id = 0;
  m.to = g_game_service_id;
  m.session = 0;
  m.type = 1;
  m.msg = msg_data;
  m.sz = msg_sz;

  struct message *msg = message_new(&m);
  if (!msg) free(msg_data);
  if (host_enqueue(msg) < 0) {
    atomic_store(&g_host_failed, 1);
    LOG_ERROR("[stdin] unable to queue command\n");
    return;
  }

  LOG_VERBOSE("[stdin] Sent to game_service: %s\n", cmd);
}

bool js_runtime_render(void) {
  js_runtime_assert_render_thread();
  if (!g_initialized || !g_context) return false;
  atomic_fetch_add(&g_frame_beats, 1);
  if (g_stopping) { js_runtime_shutdown(); return false; }
  if (atomic_load(&g_host_failed)) {
    LOG_ERROR("[JSRuntime] host protocol failed; stopping session\n");
    js_runtime_shutdown(); return false;
  }
  unsigned before = g_gpu_submissions;
  host_flush();
  g_js_frame_start_us = get_time_us();
  int result = jtask_mainthread_poll(g_context);
  g_js_frame_start_us = 0;
  if (result == JTASK_HOST_ERROR) {
    js_std_dump_error(g_context);
    atomic_store(&g_host_failed, 1);
  } else if (result == JTASK_HOST_STOPPED) {
    js_runtime_shutdown();
    return g_gpu_submissions != before;
  }
  // At most two frames may be unacknowledged (one completed, one queued).
  // Issue the next frame when the pipeline is idle
  // (acked == issued) or when this beat's poll just executed the one
  // outstanding frame (executed && acked + 1 == issued). If the worker
  // never acknowledges, neither condition holds and issuance stalls.
  const bool executed = g_gpu_submissions != before;
  const unsigned acked = atomic_load(&g_frame_acked);
  if (atomic_load(&g_render_service_ready) && !atomic_load(&g_host_failed) &&
      !g_out_head &&
      (acked == g_next_frame || (executed && acked + 1 == g_next_frame)) &&
      engine_frame_rate_allow()) {
    if (++g_next_frame == 0) abort();
    // The frame request carries the simulation steps that have become due
    // and the step length (both 0 without Engine_Config.sim_step_seconds).
    JSValue args[5] = {JS_NewString(g_context, "frame"),
      JS_NewUint32(g_context, atomic_load(&g_host_generation)),
      JS_NewUint32(g_context, g_next_frame),
      JS_NewUint32(g_context, engine_take_sim_steps()),
      JS_NewFloat64(g_context, engine_sim_step_seconds())};
    int size = 0;
    void *data = qjs_seri_pack(g_context, args, 5, &size);
    for (int i=0;i<5;++i) JS_FreeValue(g_context, args[i]);
    if (!data) { atomic_store(&g_host_failed, 1); return g_gpu_submissions != before; }
    struct message m = {.from={0}, .to=g_render_service_id,
      .session=0, .type=MESSAGE_REQUEST, .msg=data, .sz=size};
    struct message *msg = message_new(&m);
    if (!msg) free(data);
    if (host_enqueue(msg) < 0) atomic_store(&g_host_failed, 1);
    else {
      // Send in the same beat: the queue head may be an earlier stdin
      // message, so keep flushing until the frame request goes out or a
      // busy result retains it.
      while (g_out_head && host_flush() == 0) {}
    }
  }
  return g_gpu_submissions != before;
}

bool js_runtime_is_ready(void) {
  return g_initialized && atomic_load(&g_render_service_ready) &&
    !atomic_load(&g_host_failed) && !g_stopping;
}

bool js_runtime_has_failed(void) {
  return atomic_load(&g_host_failed) != 0;
}
