#pragma once

#include "css.h"
#include "dom.h"
#include "js_host.h"
#include "layout.h"
#include "net.h"

#include <windows.h>

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace swv {

class Painter;

class Engine {
public:
    Engine();
    ~Engine();

    bool navigate(const std::string& url);
    bool navigate_once(const std::string& url);
    void set_viewport(float w, float h);
    void relayout();
    bool run_script(const std::string& code, const std::string& filename, std::string* error);
    void run_timers();
    void paint(HDC hdc, int w, int h, float scroll_y);
    // Hit testing in document CSS pixels; returns the deepest laid-out node.
    Node* hit_test(float x, float y) const;
    // Dispatches a click at document coordinates. If an <a href> was clicked
    // and the click was not defaultPrevented, fills navigate_url (resolved)
    // and returns true. Returns false if nothing was hit.
    bool click(float x, float y, std::string* navigate_url);

    Document* document() const { return doc_.get(); }
    const LayoutResult& layout() const { return layout_; }
    const StyleEngine& styles() const { return styles_; }
    const std::string& url() const { return url_; }
    const std::string& error() const { return error_; }
    std::string title();
    float content_height() const { return layout_.document_height; }
    float viewport_width() const { return vw_; }
    float viewport_height() const { return vh_; }
    const std::vector<std::string>& logs() const { return logs_; }
    void clear_logs() { logs_.clear(); }
    bool js_available() const { return js_host_.available(); }

    // Public for the JS bridge table.
    Node* node_for_id(const std::string& id) const;
    uint32_t id_for_node(const Node* node);

private:
    bool dispatch(const std::string& method, const std::vector<std::string>& args, std::string* out);
    bool init_js();
    void collect_sheets();
    void run_page_scripts();
    void prefetch_subresources();
    Resource fetch_subresource(const std::string& abs);
    void relayout_internal();
    std::string computed_property(const Node* node, const std::string& prop);

    std::unique_ptr<Document> doc_;
    StyleEngine styles_;
    LayoutEngine layout_engine_;
    std::unique_ptr<Painter> painter_;
    LayoutResult layout_;
    JsHost js_host_;
    std::vector<std::string> sheets_;
    std::vector<std::string> logs_;
    std::string url_;
    std::string error_;
    float vw_ = 1024.f;
    float vh_ = 768.f;
    size_t mutations_after_layout_ = 0;
    std::vector<Node*> id_to_node_;
    std::unordered_map<const Node*, uint32_t> node_to_id_;
    uint32_t next_id_ = 2;
    std::string pending_navigation_;
    std::unordered_map<std::string, Resource> prefetched_;
    bool click_prevented_ = false;
};

std::string ascii_upper(std::string_view s);

} // namespace swv
