#ifndef SWV_ENGINE_H
#define SWV_ENGINE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Opaque engine handle. One handle owns one page, its DOM and its JS runtime. */
typedef struct SwvEngine SwvEngine;

typedef struct SwvEngineCallbacks {
    void* user;
    /* A console message (level is "log", "warn", "error", ...). */
    void (*on_log)(void* user, const char* level, const char* message);
    /* Page title changed after a navigation. */
    void (*on_title)(void* user, const char* title);
    /* DOM/layout changed (e.g. after scripts); the host should repaint. */
    void (*on_invalidate)(void* user);
} SwvEngineCallbacks;

SwvEngine* swv_engine_create(SwvEngineCallbacks callbacks);
void swv_engine_destroy(SwvEngine* engine);

/* Load a local path, file:// URL, http(s):// URL, data: URL or about:blank.
 * Returns 1 on success, 0 if the page failed to load (see swv_engine_last_error). */
int swv_engine_navigate(SwvEngine* engine, const char* url);

/* Set the layout viewport in CSS pixels. Triggers re-style/re-layout. */
void swv_engine_set_viewport(SwvEngine* engine, int width, int height);

/* Evaluate JavaScript in the page. Returns 1 on success. On failure, `error_out`
 * (when non-null) receives a heap string that must be released with swv_engine_free. */
int swv_engine_eval(SwvEngine* engine, const char* code, const char* filename, char** error_out);

/* Paint the page into any Win32 HDC (screen or memory DC) of size width x height. */
int swv_engine_paint(SwvEngine* engine, void* hdc, int width, int height, float scroll_y);

/* Dispatch a click at document CSS pixels (add scroll_y before calling).
 * Returns 1 if an element was hit and received the click. If the click activated
 * an <a href> whose default action was not prevented, `href_out` (when non-null)
 * receives a heap string with the resolved target URL; release with
 * swv_engine_free. Otherwise *href_out is set to NULL. */
int swv_engine_click(SwvEngine* engine, float x, float y, char** href_out);

/* Total document height in CSS pixels (for scrollbars). */
float swv_engine_content_height(SwvEngine* engine);

const char* swv_engine_url(SwvEngine* engine);
const char* swv_engine_title(SwvEngine* engine);
const char* swv_engine_last_error(SwvEngine* engine);

/* Number of recorded console/log lines. */
size_t swv_engine_log_count(SwvEngine* engine);
/* Returns a borrowed pointer to log line `index` (valid until next navigation). */
const char* swv_engine_log_at(SwvEngine* engine, size_t index);

/* Free strings returned through out-parameters (e.g. error_out). */
void swv_engine_free(char* text);

#ifdef __cplusplus
}
#endif

#endif /* SWV_ENGINE_H */
