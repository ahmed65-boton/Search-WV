#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace swv {

// C++ facade over the Rust/SpiderMonkey JS host (js_host crate).
class JsHost {
public:
    // Returns true and fills `out` for a defined result; returns false for
    // undefined/void results.
    using DispatchFn = std::function<bool(const std::string& method,
                                          const std::vector<std::string>& args,
                                          std::string* out)>;

    JsHost();
    ~JsHost();
    JsHost(const JsHost&) = delete;
    JsHost& operator=(const JsHost&) = delete;

    bool init(DispatchFn dispatch);
    void shutdown();
    bool available() const;
    // Returns true on success; on failure fills `error`.
    bool eval(const std::string& code, const std::string& filename, std::string* error);
    // Evaluate a script and return its stringified completion value ("" on failure).
    std::string eval_to_string(const std::string& code, const std::string& filename, std::string* error);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// The JS shim source (document/window/element wrappers over __swv_call).
const char* js_shim_source();

} // namespace swv
