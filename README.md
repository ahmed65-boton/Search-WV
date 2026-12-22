# Search WV (Windows)

A lightweight Windows browser project named Search WV, inspired by the MIT-licensed Search browser for macOS. This is an original implementation; it does not copy the Mac app's source.

## Goals

- Windows 10 and 11 x64, tuned for low-memory laptops such as the ThinkPad T440p.
- Small enough to browse alongside games such as Roblox and Minecraft.
- A native Win32 shell and small C core, with Goose source for the search-routing logic.
- Google by default; DuckDuckGo can be selected in Preferences.
- Downloads are routed to a unique temporary session directory and handed to aria2c, with cookies copied from the active WebView2 profile.
- Tabs stay suspended when idle; the Minecraft switch in Performance applies a low-memory profile; the interface stays minimal.
- Avoid a bundled browser engine in a normal build. The default Windows engine is Microsoft's WebView2 (Blink/Chromium), using the installed Evergreen Runtime.

## WebView2 choices

- **Runtime:** Evergreen is the default. The app passes a null browser-runtime folder to WebView2, selecting the installed Evergreen Runtime; Microsoft recommends Evergreen for most apps because it updates automatically and is shared. A portable export made with `.\build.ps1 -Export` can include a fixed WebView2 runtime for PCs without Evergreen. A future installer should use the Evergreen bootstrapper or detect the missing runtime and offer its installation.
- **UI:** Browser controls belong to the native host. WebView2 renders the webpage viewport only.
- **Extensions:** Standard Chrome extensions are not a WebView2 feature. Search WV includes an opt-in, user-visible ad and tracker host filter implemented with WebView2 request interception. Do not advertise Chrome extension compatibility.
- **Distribution:** The build script produces a development executable and an optional portable ZIP, not a signed installer. Before public distribution, sign the release to reduce SmartScreen warnings.

## Engine

WebView2/Blink is the only browser engine. There is no engine selector and no bundled Gecko, Servo or Ultralight backend.

## Current state

The app has a Win32 C shell and WebView2 adapter with native tabs (up to 128 per window, pinning, reordering, muting), bookmarks, history, new-tab shortcuts, private windows, downloads, a Windows Credential Manager password vault, an optional WebView2 password manager, site permissions, opt-in ad/tracker blocking, renderer/browser recovery, session-scoped downloads and persistent performance preferences. See `SearchWV-Guide.md` for controls and the manual verification checklist.

## Build target

Windows 10/11 x64, Visual Studio 2022 C/C++ build tools, Windows SDK, WebView2 SDK and Evergreen WebView2 Runtime. The Goose compiler is optional: if it is missing or the Goose build fails, `build.ps1` uses the bundled C search-provider implementation.

From a Visual Studio developer PowerShell, after installing CMake and the WebView2 SDK package, build with:

```powershell
.\build.ps1 -WebView2SdkDir 'C:\path\to\microsoft.web.webview2\<version>' `
  -GooseCompiler 'C:\path\to\goose.exe'
```

The same script fetches and SHA-256 verifies the official aria2 1.37.0 Windows x64 release when no `aria2c.exe` is supplied. Export a portable package with `./build.ps1 -Export`; use `-ExportPath` to choose the ZIP location. Export includes the app, aria2c, its license notices and source archive, and a fixed WebView2 runtime copied from this PC. The resulting archive is large because the browser runtime is included. `-WebView2RuntimeDir` can select another fixed runtime folder.

## Privacy behavior

Normal windows share a persistent WebView2 profile under LocalAppData. Browsing history, download history and disk cache are scheduled for clearing when the last normal browsing window closes; cookies and site storage persist unless cleared. An abnormal exit can leave data behind. Private windows use a separate temporary WebView2 profile in the session folder with InPrivate mode, and skip both password managers and bookmarks.

Downloads default to a temporary session Downloads folder; files saved to a custom folder remain there. Stale session folders owned by Search WV are swept at startup.

The search provider and other preferences persist in the current user's registry. Saved passwords are stored only in Windows Credential Manager under the Search WV vault, never in a plaintext file.

## License

Project code: MIT. Goose itself is separately licensed Apache-2.0; see its upstream repository for its license and attribution requirements. Bundled aria2 is distributed under its own license; portable exports include its notices and source archive.
