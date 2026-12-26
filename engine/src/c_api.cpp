#include "swv_engine/engine.h"

#include "engine.h"

#include <cstdlib>
#include <cstring>
#include <string>

struct SwvEngine {
    swv::Engine engine;
    SwvEngineCallbacks callbacks{};
    size_t logs_delivered = 0;
    std::string url_cache;
    std::string title_cache;
    std::string error_cache;
};

namespace {

void deliver_logs(SwvEngine* e) {
    if (!e) return;
    const auto& logs = e->engine.logs();
    if (!e->callbacks.on_log) {
        e->logs_delivered = logs.size();
        return;
    }
    while (e->logs_delivered < logs.size()) {
        const std::string& line = logs[e->logs_delivered++];
        std::string level = "log";
        std::string msg = line;
        if (!line.empty() && line.front() == '[') {
            size_t close = line.find(']');
            if (close != std::string::npos) {
                level = line.substr(1, close - 1);
                msg = line.substr(close + 1);
                if (!msg.empty() && msg.front() == ' ') msg.erase(0, 1);
            }
        }
        e->callbacks.on_log(e->callbacks.user, level.c_str(), msg.c_str());
    }
}

void sync_after_work(SwvEngine* e) {
    if (!e) return;
    deliver_logs(e);
    std::string t = e->engine.title();
    if (t != e->title_cache) {
        e->title_cache = t;
        if (e->callbacks.on_title) e->callbacks.on_title(e->callbacks.user, t.c_str());
    }
    if (e->callbacks.on_invalidate) e->callbacks.on_invalidate(e->callbacks.user);
}

} // namespace

extern "C" {

SwvEngine* swv_engine_create(SwvEngineCallbacks callbacks) {
    SwvEngine* e = new (std::nothrow) SwvEngine();
    if (!e) return nullptr;
    e->callbacks = callbacks;
    return e;
}

void swv_engine_destroy(SwvEngine* engine) {
    delete engine;
}

int swv_engine_navigate(SwvEngine* engine, const char* url) {
    if (!engine) return 0;
    engine->logs_delivered = 0;
    engine->engine.clear_logs();
    bool ok = engine->engine.navigate(url ? url : "about:blank");
    engine->url_cache = engine->engine.url();
    engine->title_cache = engine->engine.title();
    if (engine->callbacks.on_title) engine->callbacks.on_title(engine->callbacks.user, engine->title_cache.c_str());
    deliver_logs(engine);
    if (engine->callbacks.on_invalidate) engine->callbacks.on_invalidate(engine->callbacks.user);
    return ok ? 1 : 0;
}

void swv_engine_set_viewport(SwvEngine* engine, int width, int height) {
    if (!engine) return;
    if (width <= 0) width = 1;
    if (height <= 0) height = 1;
    engine->engine.set_viewport((float)width, (float)height);
    sync_after_work(engine);
}

int swv_engine_eval(SwvEngine* engine, const char* code, const char* filename, char** error_out) {
    if (error_out) *error_out = nullptr;
    if (!engine || !code) {
        if (error_out) {
            char* s = (char*)std::malloc(22);
            if (s) std::memcpy(s, "No engine or code", 18);
            *error_out = s;
        }
        return 0;
    }
    std::string err;
    bool ok = engine->engine.run_script(code, filename ? filename : "eval.js", &err);
    sync_after_work(engine);
    if (!ok && error_out) {
        char* s = (char*)std::malloc(err.size() + 1);
        if (s) std::memcpy(s, err.c_str(), err.size() + 1);
        *error_out = s;
    }
    return ok ? 1 : 0;
}

int swv_engine_click(SwvEngine* engine, float x, float y, char** href_out) {
    if (href_out) *href_out = nullptr;
    if (!engine) return 0;
    std::string nav;
    bool hit = engine->engine.click(x, y, &nav);
    sync_after_work(engine);
    if (hit && !nav.empty() && href_out) {
        char* s = (char*)std::malloc(nav.size() + 1);
        if (s) std::memcpy(s, nav.c_str(), nav.size() + 1);
        *href_out = s;
    }
    return hit ? 1 : 0;
}

int swv_engine_paint(SwvEngine* engine, void* hdc, int width, int height, float scroll_y) {
    if (!engine || !hdc) return 0;
    engine->engine.paint((HDC)hdc, width, height, scroll_y);
    return 1;
}

float swv_engine_content_height(SwvEngine* engine) {
    return engine ? engine->engine.content_height() : 0.f;
}

const char* swv_engine_url(SwvEngine* engine) {
    if (!engine) return "";
    engine->url_cache = engine->engine.url();
    return engine->url_cache.c_str();
}

const char* swv_engine_title(SwvEngine* engine) {
    if (!engine) return "";
    return engine->title_cache.c_str();
}

const char* swv_engine_last_error(SwvEngine* engine) {
    if (!engine) return "";
    engine->error_cache = engine->engine.error();
    return engine->error_cache.c_str();
}

size_t swv_engine_log_count(SwvEngine* engine) {
    return engine ? engine->engine.logs().size() : 0;
}

const char* swv_engine_log_at(SwvEngine* engine, size_t index) {
    if (!engine) return "";
    const auto& logs = engine->engine.logs();
    if (index >= logs.size()) return "";
    return logs[index].c_str();
}

void swv_engine_free(char* text) {
    std::free(text);
}

} // extern "C"
