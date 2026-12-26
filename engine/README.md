# SearchWV Engine

A standalone, standards-oriented browser engine for Windows. It turns HTML into a DOM with a CSS
cascade and a flat display list, then paints with GDI/Win32 and runs page JavaScript on
SpiderMonkey (via the Rust `mozjs` host in `js_host/`).

This project is **separate from the Search WV browser** and is not wired into it yet. It exposes a C
ABI (`include/swv_engine/engine.h`) intended for later embedding in the WebView2-based browser.

## Current vertical slice

```
URL (file / http(s) / data: / about:blank)
  -> decode (BOM / charset header / <meta> sniff / UTF-8 / windows-1252)
  -> HTML tokenizer + tree builder            (src/html.cpp)
  -> DOM arena                                (src/dom.cpp)
  -> CSS parser + selectors + cascade         (src/css_*.cpp)
  -> block / inline layout -> display list    (src/layout.cpp)
  -> GDI paint (double-buffered Win32 DC)     (src/paint.cpp)
  -> SpiderMonkey scripts + DOM bridge        (src/engine.cpp, src/js_host.cpp, js_host/)
  -> re-style / re-layout after DOM mutations
```

What is supported in this slice:

- HTML5-ish tokenizer/tree builder: doctype, comments, implied `html/head/body`, void elements,
  raw-text `style/script`, RCDATA `title/textarea`, `pre`, entities (named + numeric), attributes,
  quirks-free body reprocessing, fragment parsing for `innerHTML`.
- CSS: rule parser with `@media` (width/height/orientation), selectors (type, class, id, attribute,
  combinators, `:first-child`, `:last-child`, `:nth-child`, `:not()`, `:is()`, `:where()`, `:root`,
  `:checked`, `:disabled`, `:link`, `:empty`, ...), specificity, `!important`, inline styles,
  custom properties (`var()`), common shorthand/longhand properties, a small UA stylesheet.
  `overflow` clipping/scroll containers and fixed/sticky positioning are not implemented (the
  document scrolls normally).
- Layout: normal flow blocks, inline formatting with line wrapping, inline-block atomics, text
  align, `white-space` (normal/nowrap/pre/pre-wrap), margins (including auto centering, no collapse),
  padding, borders, border-radius, min/max width/height, percentage widths, list-item bullets,
  replaced placeholders (`img` alt text, `input`/`button`/`select`/`textarea` approximations).
- Paint: canvas background, filled/rounded rectangles, reduced border rectangles, GDI text with
  bold/italic/underline/line-through, vertical scroll offset, clipping.
- JavaScript: SpiderMonkey (prebuilt `servo/mozjs` archive, Rust crate `mozjs = 0.29.2`),
  `document`/`window`/element wrapper shim over a single native bridge `__swv_call(...)`.
  Supports element wrapping/caching, `getElementById`, `querySelector(All)`, `getElementsBy*`,
  `innerHTML`/`outerHTML`/`textContent`/`innerText`, attributes, `classList`, `style` (camelCase and
  `setProperty`), `getComputedStyle`, child/parent/sibling traversal, node creation and DOM
  mutation, `addEventListener`/`onclick`/`click()`/`dispatchEvent`, timers (`setTimeout`,
  `setInterval`, `requestAnimationFrame`, drained synchronously after scripts), `console.*`,
  `location`, `window.onload` / `load` / `DOMContentLoaded` events, `insertAdjacentHTML`, form
  `value`/`checked` approximations. Scripts run in document order after parse; external
  `<script src>` and `<link rel=stylesheet>` are loaded synchronously.
- Networking: local paths, `file://`, `http(s)://` via WinHTTP (redirects, timeouts, content-type
  charset), `data:`, `about:blank`. URL resolution covers relative paths, root-relative, and
  protocol-relative references.

Known gaps (intentional for the first slice): no image decoding, tables are laid out as blocks, no
floats/positioning/z-index/flex/grid, no margin collapse, no `overflow` clipping, no CSS animations
or transitions, no DOM `getBoundingClientRect`, no modules/async network APIs, no cookies or
storage, GDI paint only (no alpha blending for translucent colors; blended over white), no
HTTPS certificate error bypass, no incremental parsing.

## Layout of this directory

```
include/swv_engine/engine.h   Public C ABI
src/                          Engine sources (C++20)
js_host/                      Rust staticlib wrapping SpiderMonkey + C ABI
demo/main.cpp                 Win32 demo window ("SearchWV Engine Demo")
tests/test_main.cpp           Headless test suite
third_party/mozjs-download/   Prebuilt SpiderMonkey archive (libmozjs-x86_64-pc-windows-msvc.tar.gz)
third_party/crate-src/repo/   Extracted servo/mozjs sources (path dependency for Cargo)
```

## Building

Prerequisites:

- Visual Studio 2022 Build Tools (MSVC x64, Windows SDK)
- CMake 3.20+
- Rust toolchain (`cargo`, `x86_64-pc-windows-msvc`)
- Network access on the first Rust build (crates.io dependencies for `mozjs`; the SpiderMonkey
  native code itself comes from the prebuilt archive, it is **not** built from source)

```powershell
cd engine
cmake -G "Visual Studio 17 2022" -A x64 -S . -B build
cmake --build build --config Release --parallel
```

The Rust host is built automatically through a CMake custom command using
`MOZJS_ARCHIVE=<engine>/third_party/mozjs-download/libmozjs-x86_64-pc-windows-msvc.tar.gz`
(override with `-DMOZJS_ARCHIVE=...`). The Cargo target directory defaults to
`<engine>/rust-target` and can be overridden with `-DRUST_TARGET_DIR=...`. The first build takes
several minutes; incremental builds are fast. The SpiderMonkey static libraries are large, so the
final executables are ~100+ MB.

## Running

```powershell
# Built-in demo page
.\build\Release\SearchWV Engine Demo.exe

# Local file or URL
.\build\Release\SearchWV Engine Demo.exe C:\path\to\page.html
.\build\Release\SearchWV Engine Demo.exe https://example.com/
```

Navigation runs on a worker thread, so the window stays responsive and shows a dark loading screen
with an elapsed timer while a page fetches and runs scripts (close while loading to cancel). Once
loaded, mouse wheel / arrows / PageUp / PageDown / Home / End scroll; F5 reloads. Console output and
the title are written to `swv-demo-log.txt` in the working directory.

## Tests

```powershell
.\build\Release\swv_engine_tests.exe
# or
ctest --test-dir build -C Release --output-on-failure
```

The suite covers text/encoding utilities, HTML parsing, DOM manipulation, CSS parsing/cascade,
layout/display-list output, the JS host, full engine pages with script-driven DOM/layout updates,
GDI painting into a DIB, local-file pages with external CSS/JS, and URL/network helpers.

## C ABI (`include/swv_engine/engine.h`)

```c
SwvEngine* swv_engine_create(SwvEngineCallbacks callbacks);
void       swv_engine_destroy(SwvEngine* engine);
int        swv_engine_navigate(SwvEngine* engine, const char* url);
void       swv_engine_set_viewport(SwvEngine* engine, int width, int height);
int        swv_engine_eval(SwvEngine* engine, const char* code, const char* filename, char** error_out);
int        swv_engine_paint(SwvEngine* engine, void* hdc, int width, int height, float scroll_y);
float      swv_engine_content_height(SwvEngine* engine);
const char* swv_engine_url(SwvEngine* engine);
const char* swv_engine_title(SwvEngine* engine);
const char* swv_engine_last_error(SwvEngine* engine);
size_t     swv_engine_log_count(SwvEngine* engine);
const char* swv_engine_log_at(SwvEngine* engine, size_t index);
void       swv_engine_free(char* text);
```

`swv_engine_paint` takes any Win32 `HDC` (use a memory DC for flicker-free drawing). Callbacks
deliver console messages, title changes and repaint hints. Integration into Search WV should treat
the engine as a render surface sibling/alternative to the WebView2 controller.

## JavaScript host notes

- The Rust crate (`js_host/`) exports `swv_js_create`, `swv_js_destroy`, `swv_js_eval`,
  `swv_js_last_error`. It uses a single `JSEngine` per thread (leaked intentionally; `JS_ShutDown` is
  not called at exit), one `Runtime` per `SwvJs` host, and a raw-value root for the global object.
- `src/js_host.cpp` injects a JS shim that defines `document`, `window`, `Node`/`Element`
  wrappers and forwards operations to `__swv_call(method, ...args)`. `src/engine.cpp` implements
  `Engine::dispatch` for those methods and maintains a `Node* <-> uint32 id` table (id 1 = document).
- Each navigation recreates the DOM, style/layout state, id table and JS runtime, so pages are
  isolated from each other.
- DOM mutations bump `Document::mutations`; the engine re-runs style and layout when it changes
  (after scripts, timers and host `swv_engine_eval` calls). `getComputedStyle` forces a fresh
  style pass if the DOM changed since the last layout.
