# Architecture and implementation notes

## Process layout

```text
Search WV.exe
  Win32 C shell, tabs, settings and preferences
  WebView2 adapter (thin C++/COM boundary, vault UI, downloads)
  Goose search-routing module, compiled to C and linked into the app
  WebView2 Runtime (installed Evergreen by default; fixed runtime in a portable export)
  aria2c.exe (download helper started from the app)
```

The adapter is a narrow C++ layer because Microsoft's supported Win32 WebView2 interfaces are C++ COM interfaces. UI, settings, session lifecycle, and search policy remain in C/Goose. Keeping Chromium out of the normal build is the main size/memory optimization; WebView2 shares the system runtime. The runtime still consumes memory while a page is open, and modern sites can be resource-heavy.

A normal build passes a null browser-runtime folder to `CreateCoreWebView2EnvironmentWithOptions`, selecting the installed Evergreen Runtime. The `-Export` portable package copies a fixed runtime beside the app and the adapter uses it when present. A later installer should check for Evergreen and invoke Microsoft's bootstrapper if it is missing. The adapter keeps WebView2 limited to the content viewport; navigation controls and tabs remain native.

WebView2 does not provide general Chrome-extension support. The built-in ad and tracker blocker uses first-party request interception against a fixed host list, is opt-in, and skips document navigation.

## Session data

- A cryptographically random session directory is created under the system temp folder for each launch.
- The session folder holds the temporary Downloads directory and the private-window profile. Stale Search WV session folders are swept at startup.
- Normal windows share a persistent WebView2 profile under LocalAppData. On closing the last normal window, browsing history, download history and disk cache are cleared; cookies and site storage persist.
- Downloads go to the session Downloads folder by default, or to a custom persistent folder. HTTP downloads are handed to aria2c with cookies exported from the active profile.
- Preferences live in the current user's registry. Credentials live only in Windows Credential Manager under the Search WV vault. Password values are never written to preferences or logs.
- Private windows use their own temporary WebView2 profile in the session folder with InPrivate enabled, and skip both password managers and bookmarks.

## Engine

WebView2/Blink is the only engine. There is no selectable engine backend.

## Optimization budget

1. One main browser process plus WebView2's required runtime processes; do not promise a one-process browser.
2. No bundled Chromium/CEF payload, no telemetry, no background updater.
3. Create the WebView lazily, suspend inactive tabs, and avoid polling timers.
4. Keep browser chrome native and small; avoid a second HTML UI runtime.
5. Make cache and download lifecycle explicit and session-scoped.
6. The Minecraft switch in Performance applies the low-memory tuning profile for use alongside games.

## Build components

- `src/app.c`: Win32 shell, tabs, settings and search-provider selection.
- `src/goose/search.goose`: Goose search URL construction; `src/search_fallback.h` is the bundled C fallback.
- `src/webview2_adapter.cpp`: WebView2 C++ COM adapter exposing a C ABI to `app.c`.
- `src/accounts.cpp`, `src/swv_vault_ui.cpp`: Credential Manager vault UI.
- `src/swv_downloads.cpp`: downloads panel and aria2c handoff.
- `src/svg_icons.cpp`, `src/assets/`: icons and app artwork.
