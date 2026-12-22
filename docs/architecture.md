# Architecture and implementation notes

## Process layout

```text
Search WV.exe
  Win32 C shell and preferences
  WebView2 adapter (thin C++/COM boundary)
  Goose search-routing module, compiled to C and linked into the app
  WebView2 Evergreen Runtime (installed/shared by Windows apps)
```

The adapter is a narrow C++ layer because Microsoft's supported Win32 WebView2 interfaces are C++ COM interfaces. UI, settings, session lifecycle, and search policy remain in C/Goose. Keeping Chromium out of the installer is the main size/memory optimization; WebView2 shares the system runtime. The runtime still consumes memory while a page is open, and modern sites can be resource-heavy.

`CreateCoreWebView2EnvironmentWithOptions` receives a null browser-executable folder, selecting the installed Evergreen Runtime. Do not bundle the Fixed Version runtime in the normal release. A later installer should check for Evergreen and invoke Microsoft's bootstrapper if it is missing. The adapter must keep WebView2 limited to the content viewport; navigation controls remain native.

WebView2 does not provide general Chrome-extension support. Any future built-in blocker or script feature must use first-party request interception or document-created scripts, make its behavior visible to the user, and avoid intercepting every resource unless necessary.

## Session data

- Make a cryptographically random session ID at launch.
- Set the WebView2 user-data folder to that session directory so cookies, local storage, HTTP cache, and downloads are temporary.
- Use WebView2 download events to force downloads into the session Downloads folder.
- Remove the session directory on clean exit and sweep only this application's own stale session folders at startup.
- Persist user preferences separately. Persist credentials only with Windows Credential Manager. Do not write password values to preferences or logs.
- “Remember accounts” requires persistent site cookies/storage, so make it an explicit setting with a clear privacy explanation. Default is session-only.

## Engine setting

Initial available engine: **Blink — WebView2**. Do not show Gecko as selectable until a supported Windows Gecko embedding backend is actually implemented and packaged. WebView2's supported Win32 platform uses the Chromium-based Microsoft Edge engine. GeckoView is documented as an Android embedding component.

## Optimization budget

1. One main browser process plus WebView2's required runtime processes; do not promise a one-process browser.
2. No bundled Chromium/CEF payload, no telemetry, no background updater in the first build.
3. Create the WebView lazily, suspend inactive tabs, and avoid polling timers.
4. Keep browser chrome native and small; avoid a second HTML UI runtime.
5. Make cache and download lifecycle explicit and session-scoped.

## Build components

- `src/app.c`: C-side application state and search-provider selection.
- `src/goose/search.goose`: Goose search URL construction prototype.
- `src/webview2_adapter.cpp`: planned thin WebView2 C++ COM adapter; it should expose only a C ABI to `app.c`.

This starter deliberately does not contain a nonfunctional fake WebView2 implementation or claim a verified Windows build.
