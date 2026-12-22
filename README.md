# Search WV (Windows)

A lightweight Windows browser project named Search WV, inspired by the MIT-licensed Search browser for macOS. This is an original implementation; it does not copy the Mac app's source.

## Goals

- Windows 10 and 11 desktop first.
- A native Win32 shell and small C core, with Goose source for the search-routing logic.
- Google by default; DuckDuckGo can be selected in Preferences.
- Downloads are routed to a unique temporary session directory. Session deletion and crash cleanup still need verification.
- The search-provider preference persists. Credential saving is planned for Windows Credential Manager; it is not implemented yet.
- Avoid a bundled browser engine. The default Windows engine is Microsoft's WebView2 (Blink/Chromium), using the installed Evergreen Runtime.
- Keep tabs asleep when idle and keep the interface minimal.

## WebView2 choices

- **Runtime:** Evergreen is the release target. The app passes a null browser-runtime folder to WebView2, selecting the installed Evergreen Runtime; Microsoft recommends Evergreen for most apps because it updates automatically and is shared. Search WV does not bundle the Fixed Version runtime. A future installer should use the Evergreen bootstrapper or detect the missing runtime and offer its installation.
- **UI:** Browser controls belong to the native host. WebView2 renders the webpage viewport only. The current prototype has an address field and search-provider button; tabs and shortcut handling remain future work.
- **Extensions:** Standard Chrome extensions are not a WebView2 feature. If Search WV later adds blocking or scripts, implement them as built-in, user-visible features with WebView2 request interception or document-created scripts, and measure their performance impact. Do not advertise Chrome extension compatibility.
- **Distribution:** The current build script produces a development executable, not a signed installer. Before public distribution, package a WebView2 Evergreen bootstrapper or runtime check and sign the release to reduce SmartScreen warnings.

## Engine choice

The initial Windows implementation targets WebView2/Blink. GeckoView is Mozilla's supported embeddable Gecko product for Android, not Windows; Gecko embedding on Windows has no comparable current supported drop-in runtime. A real in-app Gecko option would need a separately maintained Gecko port or a large, custom Firefox-derived runtime. The Preferences design can expose an engine selector when a supported Gecko backend exists; it must not label Firefox external-launch as an embedded engine. See Mozilla's GeckoView documentation and WebView2 platform documentation.

## Current state

The workspace contains an early Windows prototype: Win32 C chrome, a WebView2 adapter, Goose search-provider routing, and a persistent Google/DuckDuckGo toggle. It is not a release-ready browser. Password/account storage, crash cleanup, settings UI, tab management, and inactive-tab suspension remain to implement. No Windows build has been run here.

## Build target

Windows 10/11 x64, Visual Studio 2022 C/C++ build tools, Windows SDK, WebView2 SDK and Evergreen WebView2 Runtime. Goose compiler is needed to build the Goose component. The app must not claim to have built until the Windows-specific build has actually run.

From a Visual Studio developer PowerShell, after installing CMake and the WebView2 SDK package, build with:

```powershell
.\build.ps1 -WebView2SdkDir 'C:\path\to\microsoft.web.webview2\<version>' `
  -GooseCompiler 'C:\path\to\goose.exe'
```

## Intended privacy behavior

The prototype creates a unique WebView2 profile under the system temp directory and routes downloads to a session-specific Downloads directory. It attempts to remove the profile on normal exit. Crash cleanup and verified deletion are not implemented, so treat this as a prototype rather than a privacy guarantee.

The selected search provider currently persists in the current user's registry. Passwords/account secrets are not implemented yet; the intended store is Windows Credential Manager, never a plaintext file. A unique WebView2 profile makes site cookies/storage session-specific in normal runs. The prototype has no “remember account” option yet.

## License

Project code: MIT. Goose itself is separately licensed Apache-2.0; see its upstream repository for its license and attribution requirements.
