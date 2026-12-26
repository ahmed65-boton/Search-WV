#pragma once
#include <string>
#include <string_view>

namespace swv {

struct Resource {
    bool ok = false;
    int status = 0;
    std::string final_url;
    std::string content_type; // media type only, lowercase
    std::string charset;      // charset parameter (lowercase, unquoted) or empty
    std::string bytes;
    std::string error;
};

bool is_http_url(std::string_view url);
bool is_file_url(std::string_view url);
std::string file_url_to_path(std::string_view url);
std::string path_to_file_url(std::string_view path);
// Resolve `ref` against `base` (http(s), file URL or plain path).
std::string resolve_url(std::string_view base, std::string_view ref);
// Load a local file, file:// URL or http(s) URL. Synchronous.
Resource load_resource(std::string_view url);

} // namespace swv
