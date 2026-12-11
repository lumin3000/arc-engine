
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#include <sys/stat.h>
#include <direct.h>
#ifndef S_ISDIR
#define S_ISDIR(m) (((m) & _S_IFMT) == _S_IFDIR)
#endif
#else
#include <dirent.h>
#include <sys/stat.h>
#endif
#include "quickjs.h"
#include "../bedrock/platform_path.h"

// Buffers produced by loader.read and not yet collected. Every worker thread's JS
// context shares this table: a buffer is read on one service's thread and collected
// on another's, and the handle travelling in the message is the only owner.
typedef struct {
  uint64_t handle;
  char *data;
  size_t size;
} Pending_Read;

static atomic_flag g_pending_lock = ATOMIC_FLAG_INIT;
static Pending_Read *g_pending = NULL;
static size_t g_pending_count = 0;
static size_t g_pending_capacity = 0;
static uint64_t g_next_handle = 1;

static void pending_lock(void) {
  while (atomic_flag_test_and_set_explicit(&g_pending_lock, memory_order_acquire)) {
  }
}

static void pending_unlock(void) {
  atomic_flag_clear_explicit(&g_pending_lock, memory_order_release);
}

// loader.read(path) -> { handle, size } | undefined (文件不存在)
static JSValue js_loader_read(JSContext *ctx, JSValueConst this_val,
                              int argc, JSValueConst *argv) {
  if (argc < 1) {
    return JS_ThrowTypeError(ctx, "loader.read requires (path)");
  }

  const char *path = JS_ToCString(ctx, argv[0]);
  if (!path) return JS_EXCEPTION;
  char path_buf[1024];
  const char *fpath = platform_path_resolve(path, path_buf, sizeof(path_buf));

  FILE *f = fopen(fpath, "rb");
  JS_FreeCString(ctx, path);
  if (!f) {
    return JS_UNDEFINED;
  }

  fseek(f, 0, SEEK_END);
  long file_size = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (file_size < 0) {
    fclose(f);
    return JS_ThrowInternalError(ctx, "loader.read: ftell failed");
  }

  char *data = malloc((size_t)file_size + 1);
  if (!data) {
    fclose(f);
    return JS_ThrowOutOfMemory(ctx);
  }

  size_t read_size = fread(data, 1, (size_t)file_size, f);
  fclose(f);
  if (read_size != (size_t)file_size) {
    free(data);
    return JS_ThrowInternalError(ctx, "loader.read: read failed");
  }
  data[read_size] = '\0';

  pending_lock();
  if (g_pending_count == g_pending_capacity) {
    size_t new_cap = g_pending_capacity ? g_pending_capacity * 2 : 16;
    Pending_Read *grown = realloc(g_pending, new_cap * sizeof(Pending_Read));
    if (!grown) {
      pending_unlock();
      free(data);
      return JS_ThrowOutOfMemory(ctx);
    }
    g_pending = grown;
    g_pending_capacity = new_cap;
  }
  uint64_t handle = g_next_handle++;
  g_pending[g_pending_count++] = (Pending_Read){handle, data, read_size};
  pending_unlock();

  JSValue obj = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, obj, "handle", JS_NewInt64(ctx, (int64_t)handle));
  JS_SetPropertyStr(ctx, obj, "size", JS_NewInt64(ctx, (int64_t)read_size));
  return obj;
}

// loader.take_string(handle) -> string; 取走即释放, 句柄只能用一次
static JSValue js_loader_take_string(JSContext *ctx, JSValueConst this_val,
                                     int argc, JSValueConst *argv) {
  if (argc < 1) {
    return JS_ThrowTypeError(ctx, "loader.take_string requires (handle)");
  }

  double requested;
  if (JS_ToFloat64(ctx, &requested, argv[0]) < 0) return JS_EXCEPTION;

  Pending_Read taken = {0};
  // Handles are issued from 1 upwards; 2^53 bounds the exactly representable integers.
  if (requested >= 1.0 && requested < 9007199254740992.0 &&
      requested == (double)(uint64_t)requested) {
    uint64_t handle = (uint64_t)requested;
    pending_lock();
    for (size_t i = 0; i < g_pending_count; i++) {
      if (g_pending[i].handle == handle) {
        taken = g_pending[i];
        g_pending[i] = g_pending[--g_pending_count];
        break;
      }
    }
    pending_unlock();
  }

  if (!taken.data) {
    return JS_ThrowInternalError(
        ctx, "loader.take_string: handle %.17g is unknown or already collected",
        requested);
  }

  JSValue result = JS_NewStringLen(ctx, taken.data, taken.size);
  free(taken.data);
  return result;
}

static JSValue js_loader_read_string(JSContext *ctx, JSValueConst this_val,
                                     int argc, JSValueConst *argv) {
  if (argc < 1) {
    return JS_ThrowTypeError(ctx, "loader.read_string requires (path)");
  }

  const char *path = JS_ToCString(ctx, argv[0]);
  if (!path) return JS_EXCEPTION;
  char path_buf[1024];
  const char *fpath = platform_path_resolve(path, path_buf, sizeof(path_buf));

  FILE *f = fopen(fpath, "rb");
  if (!f) {
    JS_FreeCString(ctx, path);
    return JS_UNDEFINED;
  }

  fseek(f, 0, SEEK_END);
  size_t file_size = ftell(f);
  fseek(f, 0, SEEK_SET);

  char *buf = js_malloc(ctx, file_size + 1);
  if (!buf) {
    fclose(f);
    JS_FreeCString(ctx, path);
    return JS_ThrowOutOfMemory(ctx);
  }

  size_t read_size = fread(buf, 1, file_size, f);
  fclose(f);
  JS_FreeCString(ctx, path);

  if (read_size != file_size) {
    js_free(ctx, buf);
    return JS_ThrowInternalError(ctx, "read failed");
  }

  buf[read_size] = '\0';

  JSValue result = JS_NewStringLen(ctx, buf, read_size);
  js_free(ctx, buf);

  return result;
}

static JSValue js_loader_readdir(JSContext *ctx, JSValueConst this_val,
                                 int argc, JSValueConst *argv) {
  if (argc < 1) {
    return JS_ThrowTypeError(ctx, "loader.readdir requires (path)");
  }

  const char *path = JS_ToCString(ctx, argv[0]);
  if (!path) return JS_EXCEPTION;
  char path_buf[1024];
  const char *fpath = platform_path_resolve(path, path_buf, sizeof(path_buf));

  JSValue arr = JS_NewArray(ctx);
  uint32_t idx = 0;

#if defined(_WIN32)
  char search_path[MAX_PATH];
  snprintf(search_path, sizeof(search_path), "%s\\*", fpath);
  WIN32_FIND_DATAA fd;
  HANDLE hFind = FindFirstFileA(search_path, &fd);
  if (hFind == INVALID_HANDLE_VALUE) {
    JS_FreeCString(ctx, path);
    JS_FreeValue(ctx, arr);
    return JS_UNDEFINED;
  }
  do {
    if (fd.cFileName[0] == '.' &&
        (fd.cFileName[1] == '\0' ||
         (fd.cFileName[1] == '.' && fd.cFileName[2] == '\0'))) {
      continue;
    }
    JS_SetPropertyUint32(ctx, arr, idx++, JS_NewString(ctx, fd.cFileName));
  } while (FindNextFileA(hFind, &fd));
  FindClose(hFind);
#else
  DIR *dir = opendir(fpath);
  if (!dir) {
    JS_FreeCString(ctx, path);
    JS_FreeValue(ctx, arr);
    return JS_UNDEFINED;
  }
  struct dirent *entry;
  while ((entry = readdir(dir)) != NULL) {
    if (entry->d_name[0] == '.' &&
        (entry->d_name[1] == '\0' ||
         (entry->d_name[1] == '.' && entry->d_name[2] == '\0'))) {
      continue;
    }
    JS_SetPropertyUint32(ctx, arr, idx++, JS_NewString(ctx, entry->d_name));
  }
  closedir(dir);
#endif

  JS_FreeCString(ctx, path);
  return arr;
}

static JSValue js_loader_isdir(JSContext *ctx, JSValueConst this_val,
                               int argc, JSValueConst *argv) {
  if (argc < 1) {
    return JS_ThrowTypeError(ctx, "loader.isdir requires (path)");
  }

  const char *path = JS_ToCString(ctx, argv[0]);
  if (!path) return JS_EXCEPTION;
  char path_buf[1024];
  const char *fpath = platform_path_resolve(path, path_buf, sizeof(path_buf));

  struct stat st;
  int result = stat(fpath, &st);
  JS_FreeCString(ctx, path);

  if (result != 0) {
    return JS_FALSE;
  }
  return S_ISDIR(st.st_mode) ? JS_TRUE : JS_FALSE;
}

static JSValue js_loader_write_string(JSContext *ctx, JSValueConst this_val,
                                      int argc, JSValueConst *argv) {
  if (argc < 2) {
    return JS_ThrowTypeError(ctx, "loader.write_string requires (path, content)");
  }

  const char *path = JS_ToCString(ctx, argv[0]);
  if (!path) return JS_EXCEPTION;
  char path_buf[1024];
  const char *fpath = platform_path_resolve(path, path_buf, sizeof(path_buf));

  size_t content_len;
  const char *content = JS_ToCStringLen(ctx, &content_len, argv[1]);
  if (!content) {
    JS_FreeCString(ctx, path);
    return JS_EXCEPTION;
  }

  FILE *f = fopen(fpath, "wb");
  if (!f) {
    JS_FreeCString(ctx, path);
    JS_FreeCString(ctx, content);
    return JS_ThrowInternalError(ctx, "Cannot open file for writing: %s", path);
  }

  size_t written = fwrite(content, 1, content_len, f);
  fclose(f);

  JS_FreeCString(ctx, path);
  JS_FreeCString(ctx, content);

  if (written != content_len) {
    return JS_ThrowInternalError(ctx, "Write incomplete");
  }

  return JS_NewInt64(ctx, (int64_t)written);
}

// loader.read_bytes(path) -> ArrayBuffer | undefined (文件不存在)
static JSValue js_loader_read_bytes(JSContext *ctx, JSValueConst this_val,
                                    int argc, JSValueConst *argv) {
  if (argc < 1) {
    return JS_ThrowTypeError(ctx, "loader.read_bytes requires (path)");
  }

  const char *path = JS_ToCString(ctx, argv[0]);
  if (!path) return JS_EXCEPTION;
  char path_buf[1024];
  const char *fpath = platform_path_resolve(path, path_buf, sizeof(path_buf));

  FILE *f = fopen(fpath, "rb");
  if (!f) {
    JS_FreeCString(ctx, path);
    return JS_UNDEFINED;
  }

  fseek(f, 0, SEEK_END);
  long file_size = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (file_size < 0) {
    fclose(f);
    JS_FreeCString(ctx, path);
    return JS_ThrowInternalError(ctx, "read_bytes: ftell failed");
  }

  uint8_t *buf = js_malloc(ctx, file_size > 0 ? (size_t)file_size : 1);
  if (!buf) {
    fclose(f);
    JS_FreeCString(ctx, path);
    return JS_ThrowOutOfMemory(ctx);
  }

  size_t read_size = fread(buf, 1, (size_t)file_size, f);
  fclose(f);
  JS_FreeCString(ctx, path);

  if (read_size != (size_t)file_size) {
    js_free(ctx, buf);
    return JS_ThrowInternalError(ctx, "read_bytes: read failed");
  }

  JSValue ab = JS_NewArrayBufferCopy(ctx, buf, read_size);
  js_free(ctx, buf);
  return ab;
}

// loader.write_bytes(path, ArrayBuffer|TypedArray) -> written bytes
static JSValue js_loader_write_bytes(JSContext *ctx, JSValueConst this_val,
                                     int argc, JSValueConst *argv) {
  if (argc < 2) {
    return JS_ThrowTypeError(ctx, "loader.write_bytes requires (path, buffer)");
  }

  size_t len = 0;
  uint8_t *data = NULL;
  if (JS_IsArrayBuffer(argv[1])) {
    data = JS_GetArrayBuffer(ctx, &len, argv[1]);
    if (!data) return JS_EXCEPTION;
  } else if (JS_GetTypedArrayType(argv[1]) >= 0) {
    // TypedArray 路径 (尊重 view 的 offset/length)
    size_t byte_offset = 0, byte_length = 0, bytes_per_element = 0;
    JSValue ab = JS_GetTypedArrayBuffer(ctx, argv[1], &byte_offset, &byte_length,
                                        &bytes_per_element);
    if (JS_IsException(ab)) return ab;
    data = JS_GetArrayBuffer(ctx, &len, ab);
    // 底层 ArrayBuffer 由 argv[1] 持引用, 本调用期间存活
    JS_FreeValue(ctx, ab);
    if (!data) {
      return JS_ThrowTypeError(ctx, "loader.write_bytes: detached buffer");
    }
    data += byte_offset;
    len = byte_length;
  } else {
    return JS_ThrowTypeError(
        ctx, "loader.write_bytes: buffer must be ArrayBuffer or TypedArray");
  }

  const char *path = JS_ToCString(ctx, argv[0]);
  if (!path) return JS_EXCEPTION;
  char path_buf[1024];
  const char *fpath = platform_path_resolve(path, path_buf, sizeof(path_buf));

  FILE *f = fopen(fpath, "wb");
  if (!f) {
    JS_FreeCString(ctx, path);
    return JS_ThrowInternalError(ctx, "Cannot open file for writing: %s", path);
  }

  size_t written = fwrite(data, 1, len, f);
  fclose(f);
  JS_FreeCString(ctx, path);

  if (written != len) {
    return JS_ThrowInternalError(ctx, "write_bytes: write incomplete");
  }

  return JS_NewInt64(ctx, (int64_t)written);
}

int js_init_loader_module(JSContext *ctx) {
  JSValue global = JS_GetGlobalObject(ctx);
  JSValue loader = JS_NewObject(ctx);

  JS_SetPropertyStr(ctx, loader, "read",
                    JS_NewCFunction(ctx, js_loader_read, "read", 1));
  JS_SetPropertyStr(ctx, loader, "take_string",
                    JS_NewCFunction(ctx, js_loader_take_string, "take_string", 1));
  JS_SetPropertyStr(ctx, loader, "read_string",
                    JS_NewCFunction(ctx, js_loader_read_string, "read_string", 1));
  JS_SetPropertyStr(ctx, loader, "readdir",
                    JS_NewCFunction(ctx, js_loader_readdir, "readdir", 1));
  JS_SetPropertyStr(ctx, loader, "isdir",
                    JS_NewCFunction(ctx, js_loader_isdir, "isdir", 1));
  JS_SetPropertyStr(ctx, loader, "write_string",
                    JS_NewCFunction(ctx, js_loader_write_string, "write_string", 2));
  JS_SetPropertyStr(ctx, loader, "read_bytes",
                    JS_NewCFunction(ctx, js_loader_read_bytes, "read_bytes", 1));
  JS_SetPropertyStr(ctx, loader, "write_bytes",
                    JS_NewCFunction(ctx, js_loader_write_bytes, "write_bytes", 2));

  JS_SetPropertyStr(ctx, global, "loader", loader);
  JS_FreeValue(ctx, global);

  return 0;
}
