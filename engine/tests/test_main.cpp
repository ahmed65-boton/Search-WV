// Headless test suite for the SearchWV engine.
#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "css.h"
#include "dom.h"
#include "engine.h"
#include "html.h"
#include "js_host.h"
#include "layout.h"
#include "net.h"
#include "util.h"

using namespace swv;

static int g_checks = 0;
static int g_failures = 0;
static const char* g_current = "";

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        ++g_checks;                                                                      \
        if (!(cond)) {                                                                   \
            ++g_failures;                                                                \
            std::printf("  FAIL [%s] %s:%d: %s\n", g_current, __FILE__, __LINE__, #cond); \
        }                                                                                \
    } while (0)

#define CHECK_EQ_STR(actual, expected)                                                           \
    do {                                                                                         \
        ++g_checks;                                                                              \
        std::string a_ = (actual), e_ = (expected);                                              \
        if (a_ != e_) {                                                                          \
            ++g_failures;                                                                        \
            std::printf("  FAIL [%s] %s:%d: expected \"%s\", got \"%s\"\n", g_current, __FILE__, \
                        __LINE__, e_.c_str(), a_.c_str());                                       \
        }                                                                                        \
    } while (0)

#define CHECK_NEAR(actual, expected, eps)                                                          \
    do {                                                                                           \
        ++g_checks;                                                                                \
        double a_ = (actual), e_ = (expected);                                                     \
        if (std::fabs(a_ - e_) > (eps)) {                                                          \
            ++g_failures;                                                                          \
            std::printf("  FAIL [%s] %s:%d: expected %g, got %g\n", g_current, __FILE__, __LINE__, \
                        e_, a_);                                                                   \
        }                                                                                          \
    } while (0)

static void section(const char* name) {
    g_current = name;
    std::printf("[test] %s\n", name);
}

static std::string data_url(const std::string& html) {
    static const char* hex = "0123456789ABCDEF";
    std::string out = "data:text/html;charset=utf-8,";
    for (unsigned char c : html) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
            c == '_' || c == '.' || c == '~') {
            out.push_back((char)c);
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 15]);
        }
    }
    return out;
}

static const DrawCmd* find_rect(const LayoutResult& lr, const Color& c, float w, float h) {
    for (const DrawCmd& d : lr.commands) {
        if (d.kind != DrawKind::FillRect) continue;
        if (d.color.r == c.r && d.color.g == c.g && d.color.b == c.b && d.color.a == c.a &&
            std::fabs(d.w - w) < 1.0f && std::fabs(d.h - h) < 1.0f) {
            return &d;
        }
    }
    return nullptr;
}

static void test_util() {
    section("util");
    CHECK_EQ_STR(ascii_lower("HeLLo WoRLD"), "hello world");
    CHECK_EQ_STR(trim("  \t hi \r\n "), "hi");
    CHECK(iequals("Stylesheet", "STYLESHEET"));
    CHECK(is_html_space(' '));
    CHECK(!is_html_space('\0'));
    // Entities
    size_t i = 0;
    uint32_t cp = 0;
    size_t len = 0;
    std::string ent = "&amp;rest";
    CHECK(decode_entity_at(ent, 0, &cp, &len));
    CHECK(cp == '&');
    CHECK(len == 5);
    std::string num = "&#65;x";
    CHECK(decode_entity_at(num, 0, &cp, &len));
    CHECK(cp == 'A' && len == 5);
    std::string hexe = "&#x41;x";
    CHECK(decode_entity_at(hexe, 0, &cp, &len));
    CHECK(cp == 'A' && len == 6);
    // Numbers
    float f = 0;
    CHECK(parse_float_strict("12.5", &f));
    CHECK_NEAR(f, 12.5f, 1e-4);
    CHECK(!parse_float_strict("12px", &f));
    // UTF-8 round trip
    std::string u8 = "h\xC3\xA9llo \xE2\x82\xAC \xF0\x9F\x98\x80";
    CHECK_EQ_STR(utf16_to_utf8(utf8_to_utf16(u8)), u8);
    // charset decoding
    CHECK_EQ_STR(decode_to_utf8(std::string("\xEF\xBB\xBFhello"), "utf-8"), "hello");
    CHECK_EQ_STR(decode_to_utf8(std::string("caf\xE9", 4), "windows-1252"), "caf\xC3\xA9");
    CHECK_EQ_STR(sniff_html_charset("<meta charset=\"windows-1252\">"), "windows-1252");
    // Escaping
    CHECK_EQ_STR(escape_html_text("a<b>&c"), "a&lt;b&gt;&amp;c");
    CHECK_EQ_STR(escape_html_attr("a\"b"), "a&quot;b");
}

static void test_html() {
    section("html");
    Document doc;
    parse_html(doc, "<!DOCTYPE html><title>T &amp; U</title><p id=x class='a b'>Hello <b>world</b>"
                    "<br>line<p>Second<div>block &copy; 2024");
    Node* html = doc.document_element();
    CHECK(html != nullptr);
    CHECK_EQ_STR(html->tag, "html");
    CHECK(doc.head() != nullptr);
    CHECK(doc.body() != nullptr);
    CHECK(doc.find_first("title") != nullptr);
    CHECK_EQ_STR(doc.text_content(doc.find_first("title")), "T & U");
    Node* p = doc.get_element_by_id("x");
    CHECK(p != nullptr);
    CHECK_EQ_STR(p->tag, "p");
    CHECK_EQ_STR(p->attr_or("class"), "a b");
    CHECK_EQ_STR(doc.text_content(p), "Hello worldline");
    CHECK(doc.body()->children.size() == 3); // p, p, div
    CHECK_EQ_STR(doc.body()->children[1]->tag, "p");
    CHECK_EQ_STR(doc.body()->children[2]->tag, "div");
    // Void elements: <br> must not swallow following content.
    Node* first_p = p;
    CHECK(first_p->children.size() == 4); // "Hello ", <b>, <br>, "line"
    CHECK_EQ_STR(doc.text_content(doc.body()->children[1]), "Second");
    // Raw text elements
    Document d2;
    parse_html(d2, "<style>a > b { color: red }</style><script>if (a < b && c > d) { x = \"</div>\"; }</script><textarea>\nkeep <b>x</b></textarea>");
    Node* st = d2.find_first("style");
    CHECK(st && d2.text_content(st) == "a > b { color: red }");
    Node* sc = d2.find_first("script");
    CHECK(sc && d2.text_content(sc).find("a < b && c > d") != std::string::npos);
    Node* ta = d2.find_first("textarea");
    CHECK(ta && d2.text_content(ta).find("keep <b>x</b>") != std::string::npos);
    // Fragment parsing
    Document d3;
    parse_html(d3, "<html><head></head><body><div id=host></div></body></html>");
    Node* host = d3.get_element_by_id("host");
    d3.set_inner_html(host, "<span class='s'>one</span>two<b>three</b>");
    CHECK(host->children.size() == 3);
    CHECK_EQ_STR(host->children[0]->tag, "span");
    CHECK_EQ_STR(host->children[1]->data, "two");
    CHECK_EQ_STR(d3.text_content(host), "onetwothree");
    CHECK_EQ_STR(d3.inner_html(host), "<span class=\"s\">one</span>two<b>three</b>");
    // Mutation counter
    size_t m0 = d3.mutations;
    d3.set_inner_html(host, "<i>x</i>");
    CHECK(d3.mutations > m0);
}

static void test_dom() {
    section("dom");
    Document doc;
    parse_html(doc, "<div id=box class='card main'><p class='a'>One</p><p class='a b' data-k='v'>Two</p>"
                    "<span>Three</span><!-- c --></div>");
    Node* box = doc.get_element_by_id("box");
    CHECK(box != nullptr);
    CHECK_EQ_STR(box->attr_or("data-x", "def"), "def");
    CHECK(doc.query_selector(box, "p.a.b") != nullptr);
    CHECK_EQ_STR(doc.text_content(doc.query_selector(box, "p[data-k=\"v\"]")), "Two");
    CHECK(doc.query_selector_all(box, "p").size() == 2);
    CHECK(doc.query_selector(box, "div > p + p") != nullptr);
    CHECK(doc.get_elements_by_class_name(doc.root(), "a").size() == 2);
    CHECK(doc.get_elements_by_tag_name(doc.root(), "p").size() == 2);
    CHECK_EQ_STR(doc.outer_html(doc.get_element_by_id("box")).substr(0, 4), "<div");
    // Create / insert / remove
    Node* em = doc.create_element("em");
    doc.set_text_content(em, "new");
    Node* second = box->children[1];
    doc.insert_before(box, em, second);
    CHECK(box->children.size() == 5);
    CHECK(box->children[1] == em);
    CHECK_EQ_STR(doc.text_content(box), "OnenewTwoThree");
    doc.remove_child(box, em);
    CHECK(box->children.size() == 4);
    CHECK(em->parent == nullptr);
    doc.append_child(box, em);
    CHECK(box->children.size() == 5);
    CHECK(doc.is_inclusive_ancestor(box, em));
    CHECK(!doc.is_inclusive_ancestor(em, box));
    box->set_attr("class", "changed");
    CHECK_EQ_STR(box->attr_or("class"), "changed");
    box->remove_attr("class");
    CHECK(!box->has_attr("class"));
}

static void test_css() {
    section("css");
    Color c;
    CHECK(parse_color("#fff", &c) && c.r == 255 && c.g == 255 && c.b == 255 && c.a == 255);
    CHECK(parse_color("#123456", &c) && c.r == 0x12 && c.g == 0x34 && c.b == 0x56);
    CHECK(parse_color("rgb(10, 20, 30)", &c) && c.r == 10 && c.g == 20 && c.b == 30);
    CHECK(parse_color("rgba(10, 20, 30, 0.5)", &c) && c.a >= 127 && c.a <= 128);
    CHECK(parse_color("red", &c) && c.r == 255 && c.g == 0 && c.b == 0);
    CHECK(parse_color("transparent", &c) && c.a == 0);
    CHECK(!parse_color("notacolor", &c));

    // Selector matching
    Document doc;
    parse_html(doc, "<div id=top class='outer'><section><p class='a' id='p1'>x</p><p class='b'>y</p></section></div>");
    Node* p1 = doc.get_element_by_id("p1");
    auto matches = [&](const char* sel, Node* n) {
        SelectorList list = parse_selector_list(sel);
        return selector_list_matches(n, list);
    };
    CHECK(matches("p", p1));
    CHECK(matches("p.a", p1));
    CHECK(matches("#p1", p1));
    CHECK(matches("div p", p1));
    CHECK(matches("div > section > p.a", p1));
    CHECK(matches("section p:first-child", p1));
    CHECK(matches("p:not(.b)", p1));
    CHECK(!matches("p.b", p1));
    CHECK(!matches("div > p", p1));
    CHECK(matches("[id]", p1));
    CHECK(matches("p[class~=a]", p1));

    // Cascade
    StyleEngine se;
    std::vector<std::string> sheets = {
        "p { color: #0000ff; font-size: 20px; } .a { color: #00ff00; } #p1 { font-size: 30px; } "
        "section { color: #ff0000; } p { line-height: 2; }"};
    se.compute(doc, sheets, 800, 600);
    const ComputedStyle* sp = se.get(p1);
    CHECK(sp != nullptr);
    CHECK(sp->color.g == 255 && sp->color.r == 0 && sp->color.b == 0); // class beats type
    CHECK_NEAR(sp->font_size, 30.f, 0.01);                              // id beats class
    CHECK_NEAR(sp->line_height, 60.f, 0.01);                            // unitless 2 * 30px
    Node* p2 = doc.query_selector(doc.root(), "p.b");
    const ComputedStyle* sp2 = se.get(p2);
    CHECK(sp2 && sp2->color.b == 255 && sp2->color.r == 0); // own type rule (blue) beats inherited section color
    // Important + inline style
    Document d2;
    parse_html(d2, "<p id=q style='color: #123456'>x</p>");
    std::vector<std::string> sheets2 = {"#q { color: #ff0000 !important; } p { color: #00ff00; }"};
    StyleEngine se2;
    se2.compute(d2, sheets2, 800, 600);
    const ComputedStyle* sq = se2.get(d2.get_element_by_id("q"));
    CHECK(sq && sq->color.r == 255 && sq->color.g == 0 && sq->color.b == 0);
    // Shorthand and box model properties
    Document d3;
    parse_html(d3, "<div id=d>x</div>");
    StyleEngine se3;
    se3.compute(d3, {"#d { margin: 10px 20px; padding: 5px; border: 2px solid #336699; width: 50%; }"}, 400, 300);
    const ComputedStyle* sd = se3.get(d3.get_element_by_id("d"));
    CHECK(sd != nullptr);
    CHECK_NEAR(sd->margin[0].px, 10.f, 0.01);
    CHECK_NEAR(sd->margin[1].px, 20.f, 0.01);
    CHECK_NEAR(sd->margin[2].px, 10.f, 0.01);
    CHECK_NEAR(sd->margin[3].px, 20.f, 0.01);
    CHECK_NEAR(sd->padding[0].px, 5.f, 0.01);
    CHECK(sd->border[0].solid && sd->border[0].width == 2.f);
    CHECK(sd->border[0].color.r == 0x33 && sd->border[0].color.g == 0x66 && sd->border[0].color.b == 0x99);
    CHECK(sd->width.kind == LengthKind::Percent && sd->width.pct == 50.f);
    // Default UA styles
    Document d4;
    parse_html(d4, "<body><h1>t</h1><p>p</p></body>");
    StyleEngine se4;
    se4.compute(d4, {}, 800, 600);
    const ComputedStyle* h1 = se4.get(d4.find_first("h1"));
    CHECK(h1 && h1->display == Display::Block);
    CHECK(h1 && h1->font_size > 20.f);
    CHECK(h1 && h1->font_weight >= 600);
    // @media and custom properties
    Document d5;
    parse_html(d5, "<div id=m>x</div>");
    StyleEngine se5;
    se5.compute(d5, {":root { --brand: #ff8800; } #m { color: var(--brand); } @media (max-width: 500px) { #m { display: none; } }"}, 400, 300);
    const ComputedStyle* sm = se5.get(d5.get_element_by_id("m"));
    CHECK(sm && sm->color.r == 255 && sm->color.g == 0x88 && sm->display == Display::None);
}

static void test_layout() {
    section("layout");
    Document doc;
    parse_html(doc, "<!DOCTYPE html><html><body>"
                    "<div id=a style='width:200px;height:50px;background:#ff0000'></div>"
                    "<div id=b style='width:100px;height:40px;background:#00ff00;margin-left:30px;margin-top:10px'></div>"
                    "<p id=t style='margin:0'>Hello layout world</p>"
                    "</body></html>");
    StyleEngine se;
    se.compute(doc, {"body{margin:0;background:#f0f0f0}"}, 800, 600);
    LayoutEngine le;
    LayoutResult lr = le.layout(doc, se, 800, 600);
    CHECK(lr.viewport_width == 800 && lr.viewport_height == 600);
    CHECK(lr.canvas_color.r == 0xf0 && lr.canvas_color.g == 0xf0);
    const DrawCmd* red = find_rect(lr, Color{255, 0, 0, 255}, 200, 50);
    CHECK(red != nullptr);
    if (red) {
        CHECK_NEAR(red->x, 0.f, 0.5);
        CHECK_NEAR(red->y, 0.f, 0.5);
    }
    const DrawCmd* green = find_rect(lr, Color{0, 255, 0, 255}, 100, 40);
    CHECK(green != nullptr);
    if (green) {
        CHECK_NEAR(green->x, 30.f, 0.5);
        CHECK_NEAR(green->y, 60.f, 0.5);
    }
    bool found_text = false;
    for (const DrawCmd& d : lr.commands) {
        if (d.kind == DrawKind::Text && d.text.find("Hello layout world") != std::string::npos) found_text = true;
    }
    CHECK(found_text);
    CHECK(lr.document_height >= 105.f); // red 50 + margin 10 + green 40 + text line
    // Wrapping: narrow viewport produces more than one text run.
    LayoutResult narrow = le.layout(doc, se, 120, 10);
    int text_cmds = 0;
    for (const DrawCmd& d : narrow.commands) if (d.kind == DrawKind::Text) ++text_cmds;
    CHECK(text_cmds >= 2);
    CHECK(narrow.document_height > 125.f);
    // Inline-block boxes sit side by side.
    Document d2;
    parse_html(d2, "<body style='margin:0'><span id=s1 style='display:inline-block;width:60px;height:30px;background:#0000ff'></span>"
                   "<span id=s2 style='display:inline-block;width:60px;height:30px;background:#00ffff'></span></body>");
    StyleEngine se2;
    se2.compute(d2, {}, 400, 300);
    LayoutResult lr2 = le.layout(d2, se2, 400, 300);
    const DrawCmd* b1 = find_rect(lr2, Color{0, 0, 255, 255}, 60, 30);
    const DrawCmd* b2 = find_rect(lr2, Color{0, 255, 255, 255}, 60, 30);
    CHECK(b1 && b2);
    if (b1 && b2) {
        CHECK_NEAR(b1->y, b2->y, 0.5);
        CHECK_NEAR(b2->x, 60.f, 0.5);
    }
    // Text measurement sanity
    Document d3;
    parse_html(d3, "<body style='margin:0'>iiiiii</body>");
    StyleEngine se3;
    se3.compute(d3, {}, 800, 600);
    float w_i = le.measure_text("iiiiii", *se3.get(d3.body()));
    float w_w = le.measure_text("WWWWWW", *se3.get(d3.body()));
    CHECK(w_i > 0.f);
    CHECK(w_w > w_i);
}

static void test_js_host() {
    section("js host");
    JsHost host;
    std::vector<std::string> calls;
    bool ok = host.init([&](const std::string& method, const std::vector<std::string>& args, std::string* out) {
        calls.push_back(method + ":" + (args.empty() ? "" : args[0]));
        if (method == "echo") {
            *out = args.empty() ? "" : args[0];
            return true;
        }
        return false;
    });
    CHECK(ok);
    if (!ok) return;
    std::string err;
    CHECK(host.eval("var a = 2 + 3; var s = 'h\u00e9llo';", "t1.js", &err));

    CHECK(host.eval("function f(x) { return x * 2; } if (f(21) !== 42) throw new Error('bad math');", "t3.js", &err));
    CHECK(host.eval("throw new Error('boom');", "t4.js", &err) == false);
    CHECK(err.find("boom") != std::string::npos);
    // Eval after an error still works (pending exception cleared).
    CHECK(host.eval("var after = 7;", "t5.js", &err));
    host.shutdown();
    CHECK(!host.available());
}

static void test_engine_page() {
    section("engine page");
    Engine eng;
    eng.set_viewport(640, 480);
    std::string html =
        "<!DOCTYPE html><html><head><title>Engine &amp; Test</title>"
        "<style>"
        "body { margin: 0; background: #ffeecc; font-family: sans-serif; }"
        "h1 { color: #112233; font-size: 24px; margin: 8px; }"
        ".box { width: 120px; height: 60px; background: #3366cc; }"
        ".hidden { display: none; }"
        "</style></head><body>"
        "<h1 id='title'>Hello</h1>"
        "<div id='box' class='box' data-k='v'>text</div>"
        "<p id='out'>pending</p>"
        "<div id='host'></div>"
        "<script>"
        "console.log('hello from js', 1 + 1);"
        "var t = document.getElementById('title');"
        "t.textContent = 'Changed by JS';"
        "document.getElementById('out').innerHTML = '<b>bold</b> &amp; <i>italic</i>';"
        "var b = document.getElementById('box');"
        "b.classList.add('extra');"
        "b.style.width = '200px';"
        "b.style.backgroundColor = '#00aa00';"
        "var host = document.getElementById('host');"
        "var d = document.createElement('div');"
        "d.style.height = '900px'; d.style.background = 'rgb(1, 2, 3)';"
        "host.appendChild(d);"
        "var info = document.querySelectorAll('.box').length + ',' + document.getElementsByTagName('h1').length;"
        "console.log('counts=' + info);"
        "console.log('computed=' + getComputedStyle(t).fontSize + '|' + getComputedStyle(t).color + '|' + getComputedStyle(b).backgroundColor);"
        "console.log('attr=' + b.getAttribute('data-k') + '|' + b.className + '|' + b.hasAttribute('data-k'));"
        "var q = document.createElement('span'); q.textContent = 'temp';"
        "document.body.appendChild(q); q.remove();"
        "console.log('removed=' + (q.parentNode === null) + ', title=' + document.title + ', url=' + location.protocol);"
        "console.log('nodes=' + document.body.children.length);"
        "</script></body></html>";
    bool ok = eng.navigate(data_url(html));
    CHECK(ok);
    CHECK_EQ_STR(eng.title(), "Engine & Test");
    Document* doc = eng.document();
    CHECK(doc != nullptr);
    CHECK_EQ_STR(doc->text_content(doc->get_element_by_id("title")), "Changed by JS");
    CHECK_EQ_STR(doc->text_content(doc->get_element_by_id("out")), "bold & italic");
    Node* box = doc->get_element_by_id("box");
    CHECK(box && box->attr_or("class").find("extra") != std::string::npos);
    CHECK(box && box->attr_or("style").find("width: 200px") != std::string::npos);
    CHECK(doc->body()->children.size() == 5); // h1, box, p, host, script (span removed)
    // Logs
    const auto& logs = eng.logs();
    auto has_log = [&](const std::string& needle) {
        for (const auto& l : logs) if (l.find(needle) != std::string::npos) return true;
        return false;
    };
    CHECK(has_log("hello from js 2"));
    CHECK(has_log("counts=1,1"));
    CHECK(has_log("computed=24px|rgb(17, 34, 51)|rgb(0, 170, 0)"));
    CHECK(has_log("attr=v|box extra|true"));
    CHECK(has_log("removed=true, title=Engine & Test, url=data:"));
    CHECK(has_log("nodes=5"));

    // Layout reflects JS mutations (re-layout after script): green 200x60 box + tall 900px div.
    const LayoutResult& lr = eng.layout();
    const DrawCmd* green = find_rect(lr, Color{0, 170, 0, 255}, 200, 60);
    CHECK(green != nullptr);
    CHECK(lr.canvas_color.r == 0xff && lr.canvas_color.g == 0xee && lr.canvas_color.b == 0xcc);
    CHECK(lr.document_height >= 900.f);
    CHECK(eng.content_height() >= 900.f);
    // The original blue box must no longer be drawn.
    CHECK(find_rect(lr, Color{0x33, 0x66, 0xcc, 255}, 120, 60) == nullptr);
    // Direct script evaluation from the host + error reporting.
    std::string err;
    CHECK(eng.run_script("document.getElementById('title').textContent = 'Again';", "host.js", &err));
    CHECK_EQ_STR(doc->text_content(doc->get_element_by_id("title")), "Again");
    CHECK(!eng.run_script("this is not js", "bad.js", &err));
    CHECK(!err.empty());
    // Mutation via inline event handler invoked from JS.
    CHECK(eng.run_script("document.getElementById('title').click();", "click.js", &err));
    // Navigation to about:blank clears the page and JS state.
    CHECK(eng.navigate("about:blank"));
    CHECK(eng.document() != nullptr);
    CHECK(eng.document()->body() != nullptr);
    CHECK(eng.document()->get_element_by_id("title") == nullptr);
}

static void test_engine_paint() {
    section("engine paint");
    Engine eng;
    eng.set_viewport(200, 150);
    std::string html =
        "<!DOCTYPE html><html><head><style>"
        "html, body { margin: 0; padding: 0; } body { background: #ffffff; }"
        "#red { position: relative; width: 80px; height: 40px; background: #ff0000; }"
        "</style></head><body><div id='red'></div><p style='margin:0;color:#000000'>Paint test</p></body></html>";
    CHECK(eng.navigate(data_url(html)));
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = 200;
    bmi.bmiHeader.biHeight = -150; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    CHECK(bmp != nullptr && bits != nullptr);
    if (!bmp || !bits) return;
    HGDIOBJ old = SelectObject(mem, bmp);
    eng.paint(mem, 200, 150, 0.f);
    auto* px = static_cast<unsigned char*>(bits);
    auto pixel = [&](int x, int y) {
        unsigned char* p = px + (y * 200 + x) * 4;
        return Color{p[2], p[1], p[0], 255}; // BGRx -> RGB
    };
    Color inside = pixel(40, 20);
    CHECK(inside.r == 255 && inside.g == 0 && inside.b == 0);
    Color below = pixel(150, 120);
    CHECK(below.r == 255 && below.g == 255 && below.b == 255);
    // Text pixels should draw dark glyphs somewhere on the second line.
    bool dark_found = false;
    for (int y = 44; y < 60 && !dark_found; ++y) {
        for (int x = 0; x < 80; ++x) {
            Color c = pixel(x, y);
            if (c.r < 100 && c.g < 100 && c.b < 100) { dark_found = true; break; }
        }
    }
    CHECK(dark_found);
    // Scrolling moves content up: at scroll_y=30 the red box starts at y=0 (top clipped), pixel y=5 is red.
    eng.paint(mem, 200, 150, 30.f);
    Color scrolled = pixel(40, 5);
    CHECK(scrolled.r == 255 && scrolled.g == 0 && scrolled.b == 0);
    Color below_scroll = pixel(150, 20);
    CHECK(below_scroll.r == 255 && below_scroll.g == 255 && below_scroll.b == 255);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
}

static std::string wide_to_utf8_local(const wchar_t* s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return std::string();
    std::string out((size_t)(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s, -1, out.data(), n - 1, nullptr, nullptr);
    return out;
}

static void write_text_file(const std::wstring& path, const std::string& content) {
    FILE* f = _wfopen(path.c_str(), L"wb");
    if (!f) return;
    std::fwrite(content.data(), 1, content.size(), f);
    std::fclose(f);
}

static void test_engine_local_files() {
    section("engine local files");
    wchar_t tmp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmp);
    std::wstring dir = std::wstring(tmp) + L"swv_engine_test_page";
    CreateDirectoryW(dir.c_str(), nullptr);
    write_text_file(dir + L"\\page.html",
        "<!DOCTYPE html><html><head><title>Local file</title>"
        "<link rel=\"stylesheet\" href=\"style.css\"></head><body>"
        "<h1 id=\"t\">Local</h1><p id=\"p\">before</p>"
        "<script src=\"app.js\"></script></body></html>");
    write_text_file(dir + L"\\style.css",
        "body { margin: 0; background: #102030; } #p { color: #aabbcc; } h1 { font-size: 20px; }");
    write_text_file(dir + L"\\app.js",
        "document.getElementById('p').textContent = 'from external script';\n"
        "console.log('external ok, link=' + document.querySelector('link').getAttribute('href'));\n"
        "window.addEventListener('load', function () { console.log('load event fired'); });\n");
    std::string page_path = wide_to_utf8_local((dir + L"\\page.html").c_str());

    Engine eng;
    eng.set_viewport(320, 240);
    bool ok = eng.navigate(page_path);
    CHECK(ok);
    CHECK_EQ_STR(eng.title(), "Local file");
    CHECK(eng.url().rfind("file:///", 0) == 0);
    CHECK(eng.document() != nullptr);
    if (eng.document()) {
        CHECK_EQ_STR(eng.document()->text_content(eng.document()->get_element_by_id("p")), "from external script");
    }
    const auto& logs = eng.logs();
    auto has = [&](const std::string& needle) {
        for (const auto& l : logs) if (l.find(needle) != std::string::npos) return true;
        return false;
    };
    if (!has("external ok")) {
        for (const auto& l : logs) std::printf("    LOG: %.200s\n", l.c_str());
    }
    CHECK(has("external ok, link=style.css"));
    CHECK(has("load event fired"));
    CHECK(eng.layout().canvas_color.r == 0x10 && eng.layout().canvas_color.g == 0x20 && eng.layout().canvas_color.b == 0x30);
    const ComputedStyle* hs = eng.styles().get(eng.document() ? eng.document()->get_element_by_id("t") : nullptr);
    CHECK(hs != nullptr && hs->font_size == 20.f);
    // Missing file produces an error page rather than crashing.
    Engine bad;
    CHECK(!bad.navigate(page_path + ".does-not-exist"));
    CHECK(!bad.error().empty());
    CHECK(bad.document() != nullptr);
}

static void test_net() {    section("net");
    CHECK(is_http_url("https://example.com/"));
    CHECK(is_file_url("file:///C:/x.html"));
    CHECK(resolve_url("https://example.com/a/b.html", "../c.css") == "https://example.com/c.css");
    CHECK(resolve_url("https://example.com/a/", "c.css") == "https://example.com/a/c.css");
    CHECK(resolve_url("https://example.com/a/b.html", "/root.css") == "https://example.com/root.css");
    CHECK(resolve_url("https://example.com/a/b.html", "//cdn.example.com/x.js") == "https://cdn.example.com/x.js");
    CHECK(resolve_url("file:///C:/dir/page.html", "style.css") == "file:///C:/dir/style.css");
    std::string furl = path_to_file_url("F:\\swv-engine-work\\engine\\nonexistent-file-12345.html");
    Resource missing = load_resource(furl);
    CHECK(!missing.ok);
    CHECK(!missing.error.empty());
    // Load an existing local file.
    Resource self = load_resource("F:\\swv-engine-work\\engine\\tests\\test_main.cpp");
    CHECK(self.ok);
    CHECK(self.bytes.size() > 1000);
}

static void test_hit_test() {
    section("engine hit-test and click");
    Engine e;
    e.set_viewport(600, 400);
    CHECK(e.navigate("data:text/html;charset=utf-8,%3C!doctype%20html%3E<html><head><style>body{margin:0}a{display:block;width:180px;height:40px}</style></head><body><a id=link href=example.html>Go</a><button id=btn>Press</button>%3C/body%3E%3C/html%3E"));
    CHECK(e.hit_test(20, 20) != nullptr);
    std::string nav;
    CHECK(e.click(20, 20, &nav));
    CHECK_EQ_STR(nav, "data:text/html;charset=utf-8,example.html");
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("SearchWV engine test suite\n");
    test_util();
    test_html();
    test_dom();
    test_css();
    test_layout();
    test_js_host();
    test_engine_page();
    test_engine_paint();
    test_engine_local_files();
    test_net();
    std::printf("\n%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
