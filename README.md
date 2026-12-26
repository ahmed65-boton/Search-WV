# Search WV (Windows)

A lightweight Windows browser project named Search WV, inspired by the Search browser for macOS. This is an original implementation; it does not copy the Mac app's source.

## Goals

- Windows 10 and 11 x64, tuned for low-memory laptops such as the ThinkPad T440p.
- Small enough to browse alongside games such as Roblox and Minecraft.
- A native Win32 shell and small C core, with a lightweight bundled C search-routing implementation.
- Google by default; DuckDuckGo can be selected in Settings.
- Downloads are saved to the Windows Downloads folder by default (or a chosen persistent folder) and managed by a single aria2c service, with cookies copied from the active WebView2 profile and pause, resume and stop controls in the Downloads panel.
- Idle background tabs are recycled by default (their WebView2 controller is closed and the page reloads when selected); Suspend is still available in Settings > Performance. The Minecraft switch applies a low-memory profile; the interface stays minimal.
- Avoid a bundled browser engine in a normal build. The default Windows engine is Microsoft's WebView2 (Blink/Chromium), using the installed Evergreen Runtime.

## Current state

Search WV has a Win32 C shell and WebView2 adapter with fully custom native Search WV menus and popups (no Windows default popup-menu or message-box UI). with native tabs (up to 128 per window, pinning, reordering, muting), bookmarks, history, new-tab shortcuts, private windows, find in page, zoom controls, startup tab restore, downloads with pause/resume/stop, speed limits and persistent history, a Windows Credential Manager password vault, an optional WebView2 password manager, site permissions, opt-in ad/tracker blocking, renderer/browser recovery and performance preferences. The manual verification checklist is below.

## Controls

| Action | Control |
| --- | --- |
| New window or private window | Ctrl+N or Ctrl+Shift+N |
| Bookmark current page or remove it | Ctrl+D |
| Open and remove bookmarks | Ctrl+Shift+B |
| Window history | Ctrl+H (dedicated persistent History page with search and clear-all) |
| Reopen last closed page | Ctrl+Shift+T |
| Find in page | Ctrl+F (type to search, Enter/Shift+Enter next/previous, Esc close) |
| Reader mode | Ctrl+Shift+R (preference is remembered per site) |
| Tab quick switcher | Ctrl+Shift+A (search open tabs, recently closed tabs, and history; Up/Down and Enter) |
| Page zoom | Ctrl++ / Ctrl+- / Ctrl+0 to reset |
| Downloads | Ctrl+J (searchable Downloads panel with All/Active/Completed filters and clearing controls) |
| Enter or leave fullscreen | F11 or Esc |
| Stop loading | Click the X in place of Reload or press Esc |
| Move, mute or close a tab | Drag and drop, right-click, or middle-click |
| Link actions | Right-click a link for Open link in new tab and Copy link address |
| Site information and permissions | Click the information icon on the address bar |
| Password mode, bookmarks, windows and history | Click the three dots beside Downloads |

Additional controls:

- Reader mode removes page chrome and presents article content in a clean, focused light or dark layout. Ctrl+Shift+R toggles it, and the preference is remembered by site under `Software\Search WV\ReaderSites`.
- Ctrl+Shift+A opens the custom Search WV tab switcher. Type to filter open tabs, use Up/Down to choose, and press Enter to switch.
- Fullscreen removes the title bar, toolbar and window borders, places the window above the taskbar on the active monitor, and sizes the page to the full monitor area. F11 or Esc restores the original position, size and maximized state. Ctrl+F or navigation actions leave fullscreen when the toolbar is needed.
- Normal windows save up to 32 open web tab URLs and restore them on the next launch, in tab-ID order (custom dragged order is not saved). An explicit URL argument opens in a new tab alongside the restored session. Private windows are neither saved nor restored. Only URLs are restored; forms and back/forward history are not. The session list is stored in `HKCU\Software\Search WV\Session`.
- Right-click a tab to pin or unpin it for the current window. Pins stay together on the left. Use All tabs in the three-dot menu for hidden tabs. A window supports 128 tabs.
- Open a page, choose Customize new tab shortcuts and assign a slot. The six slots are stored per Windows user. Use the same menu to remove one.
- Manage Windows passkeys launches the Windows Settings page where available. Search WV does not import passkeys.
- Block ads and trackers starts off. This local filter covers selected advertising and analytics hosts and their subdomains. It skips document navigation, has no cosmetic rules, and does not guarantee removal of all ads. Toggle it in the three-dot menu and reload the page. A site may depend on a blocked service.
- Settings use a left category sidebar (General, Performance, Downloads, Privacy & data, Updates, About) with a scrollable content pane that supports the wheel and arrow or page keys. The recent-tabs preference keeps the selected most-recent background tabs loaded unless conservation mode is active.

## Downloads and aria2

- Default download folder: the Windows Downloads folder (`FOLDERID_Downloads`), with a fallback to `%USERPROFILE%\Downloads`. A custom persistent folder can still be chosen in Settings (stored in `HKCU\Software\Search WV\DownloadFolder`).
- A single hidden `aria2c.exe` JSON-RPC service is started on demand and bound to localhost with a random per-session secret. It is passed `--stop-with-process=<Search WV pid>` so it exits with the app.
- The service uses the requested transfer flags: `-c -x 16 -s 16 -k 1M --max-tries=0 --retry-wait=3`.
- Per download, `aria2.addUri` receives `dir`, `out` and `header` (cookies exported from the active WebView2 profile) options.
- Downloads panel controls map to real aria2 RPC controls: Pause (`aria2.forcePause`), Resume (`aria2.unpause`; an interrupted/error transfer is re-added with continue enabled), Stop (`aria2.forceRemove` plus `aria2.removeDownloadResult`, deleting the partial file and its `.aria2` control file). Completed files remain openable with Open file / Show folder.
- Status values shown: queued, active, paused, complete, error/interrupted (resumable) and canceled.
- The speed button in the Downloads header cycles Unlimited, 1 MB/s, 5 MB/s and 10 MB/s and applies `aria2.changeGlobalOption` (`max-overall-download-limit`). The choice is stored in `HKCU\Software\Search WV\DownloadLimitIndex`.
- aria2-managed download history is stored locally in `%LOCALAPPDATA%\Search WV\downloads.txt` (URI and target path only, not cookies). Completed entries remain listed after restart. Interrupted transfers can be resumed and continue from the existing partial file and `.aria2` control file. Cookies are not persisted, so authenticated downloads may need to be started again after restart. Private windows do not load or write this file, and WebView2 fallback downloads remain session-only.
- Supported aria2 URI schemes are `http://`, `https://` and `ftp://`. If `aria2c.exe` is missing or the URI is unsupported, the app falls back to WebView2's own downloader.

## Data and recovery

- Normal windows share a WebView2 profile under LocalAppData. Cookies, site storage, browsing history, download history and cache persist between runs. Nothing is cleared automatically on exit; use Settings > Privacy & data to clear browsing history, cookies and site data, cache, download history or window history manually.
- Window history and recently closed URLs are held in memory, up to 200 and 24 entries respectively. Reopening a tab navigates to its URL. Forms, POST requests and page state are not restored. Bookmarks persist in the current user's registry under `Software\Search WV\Bookmarks`.
- Normal windows persist open tab URLs under `Software\Search WV\Session` for startup restore. Page zoom is stored as `ZoomPercent` (25% to 500%) and applies to tabs in the current session. Find in page uses WebView2's native Find API and stops highlighting when closed or when switching tabs.
- Private windows use a separate temporary WebView2 folder and request InPrivate mode. They skip both password managers and bookmarks. Downloads use the same Windows Downloads folder (or chosen folder). A crash may leave temporary browser-profile files until a subsequent session.
- Downloads default to the Windows Downloads folder; files saved to a custom folder remain there. Stale session folders owned by Search WV are swept at startup.
- The existing Search WV vault is the default. To use WebView2's password prompts, choose WebView2 password prompts in the three-dot menu and restart all windows. The separate WebView2 store handles supported save, update and autofill flows. Existing vault entries stay in the vault. Switching managers does not transfer or delete entries.
- Saved passwords are stored only in Windows Credential Manager under the Search WV vault, never in a plaintext file. Preferences live in the current user's registry.
- The site panel shows the origin and URL scheme. It does not inspect the full certificate chain. For HTTPS pages, select Ask again, Allow or Block for camera, microphone, location and notifications.
- A renderer exit triggers reload. On a browser process exit the app rebuilds the controls from the last recorded web URLs, opening background pages on demand. Repeated failures within 15 seconds pause automatic retries. Unsaved work and download progress may be lost.

## Performance and T440p notes

The 100 and 250 MiB figures are performance targets. No Windows RAM, speed or comparative benchmark is included. The current application uses a persistent profile under LocalAppData and clears browsing data only when you ask it to in Settings > Privacy & data. Downloads default to the Windows Downloads folder; choose another folder in Settings if preferred.

### Measuring the result

1. Close all Search WV windows, start the Release executable and leave it on the new tab page. Give it ten seconds. In the project directory run `.\SearchWV.ps1 -Measure -Samples 10`. With a fresh launch, expect zero WebView2 children even after opening more empty tabs. Do not open websites or refresh site data during this test.
2. Repeat with Minecraft 1.8.9 in the same world, at the same settings. Type into the centered search box, switch tabs and resize the browser to check responsiveness. The meter measures memory, not input latency.
3. Repeat with LibreWolf using the same pages, window state, extensions and settling time, ideally running each browser separately. The meter includes all Search WV instances in your Windows session and their descendant WebView2 processes. It counts all librewolf.exe instances in that session. Run both browsers with normal user permissions.
4. Compare `PrivateRAM_MiB` across runs. This is private resident memory. `Commit_MiB` is a separate allocation metric. Neither counts shared GPU memory. The sample peak is not the maximum between samples. Process creation and exit during sampling can affect results.
5. Test a real website separately. The first navigation pays the runtime startup cost. Home displays the native page, preserving the existing browser controller for history. Returning Home or switching to a blank tab after browsing can therefore use more memory than a fresh launch. Web pages, audio, downloads and the runtime can exceed 250 MiB. Hidden pages request reduced memory use and suspension, which the runtime may decline.
6. In Passwords and accounts, click Refresh to load site cookies on demand. This can start WebView2. Vault entries alone do not require it. Check your usual sign-in, downloads and restore-from-minimized behavior before switching daily use.

### Performance controls

Open Settings > Performance. Click a row to cycle its value. Close all windows and reopen to apply. Every mode uses the same WebView2 environment and profile. Existing Windows credentials and profile paths are unchanged.

- Startup defaults to On demand. Warm engine creates the environment during startup. One spare also prepares a single hidden controller for the first request. The spare is consumed once. It is dropped when real browsing wins the race. Both warm modes can raise startup memory.
- Keep running leaves hidden pages running subject to WebView2 throttling. Suspend asks WebView2 to sleep idle pages. Recycle closes eligible hidden controllers without asking WebView2 to suspend, and reloads their URLs when selected. Recycle is the default.
- Recent tabs kept retains zero, one or three recent background web tabs in addition to the selected tab when recycling or suspending. This is a retention preference, not a hard cap. Hidden audio, tabs associated with downloads or popup windows, sign-in/checkout-looking URLs and tabs that are not finished loading can remain loaded. Active tabs hidden by Settings or minimization are never discarded.
- Recycled tabs keep their title and URL in RAM; the page is reloaded from its URL when selected. Scroll position is not restored. Reopening navigates by URL, so Back history, POST state, unsaved edits, calls and web app state may be lost. Use Suspend or Keep running for work, purchases and logins.
- Low requests reduced memory for hidden tabs. Normal leaves memory policy to WebView2. Memory targets are advisory.
- To test Chromium switches, turn on Experimental WebView2 options in Settings > Performance, or close every instance and run `& '.\build\Release\Search WV.exe' --experiments`. The renderer limit and feature-switch rows appear only in that mode. Choose a renderer limit (automatic, 2 or 4), disable Translate or disable OptimizationHints. Restart Search WV to apply. Normal browsing ignores those preferences. These switches are experimental and can be ignored, changed or removed by the runtime. Use normal mode for daily browsing.
- The Minecraft switch in Settings > Performance applies the low-memory profile: on-demand startup, a 5-second policy pass, hidden tabs recycled after 2 seconds, cached system/game samples (at most once every 15 seconds), one requested renderer, low memory targets, and background networking/component/sync features disabled in addition to Translate and OptimizationHints. The performance dashboard refreshes every 2 seconds while open. Downloads, audio, popups and the active tab are protected. Restart Search WV to apply it.
- WebView2 is the only engine. No engine selector or additional engine binaries are included. No bitmap thumbnails or disk snapshots are created.

## Architecture and implementation notes

### Process layout

```text
Search WV.exe
  Win32 C shell, tabs, settings and preferences
  WebView2 adapter (thin C++/COM boundary, vault UI, downloads)
  Bundled C search-routing implementation
  WebView2 Runtime (installed Evergreen by default; fixed runtime in a portable export)
  aria2c.exe (single download service started on demand)
```

The adapter is a narrow C++ layer because Microsoft's supported Win32 WebView2 interfaces are C++ COM interfaces. UI, settings, session lifecycle, and search policy remain in C. The project intentionally stays C plus the C++ WebView2 adapter rather than adding a compiler or generated runtime for search routing. Keeping Chromium out of the normal build is the main size/memory optimization; WebView2 shares the system runtime. The runtime still consumes memory while a page is open, and modern sites can be resource-heavy.

A normal build passes a null browser-runtime folder to `CreateCoreWebView2EnvironmentWithOptions`, selecting the installed Evergreen Runtime. The native Setup embeds the browser, updater, aria2, deleter, and license/terms resources, so installing those files requires no network or loose payload files. It does not embed Microsoft's WebView2 Runtime; Evergreen must already be installed. The `-Export` portable package can copy a fixed runtime beside the app. The adapter keeps WebView2 limited to the content viewport; navigation controls and tabs remain native.

WebView2 does not provide general Chrome-extension support. The built-in ad and tracker blocker uses first-party request interception against a fixed host list, is opt-in, and skips document navigation.

### WebView2 choices

- **Runtime:** Evergreen is the default. The app passes a null browser-runtime folder to WebView2, selecting the installed Evergreen Runtime; Microsoft recommends Evergreen for most apps because it updates automatically and is shared. A portable export made with `.\SearchWV.ps1 -Export` can include a fixed WebView2 runtime for PCs without Evergreen. The offline Setup packages the browser payload but requires Evergreen to be installed; a portable export can include a fixed runtime.
- **UI:** Browser controls belong to the native host. WebView2 renders the webpage viewport only.
- **Extensions:** Standard Chrome extensions are not a WebView2 feature. Search WV includes an opt-in, user-visible ad and tracker host filter implemented with WebView2 request interception. Do not advertise Chrome extension compatibility.
- **Distribution:** The build script produces a development executable, an in-house per-user installer, an in-house updater, and an optional portable ZIP. Before public distribution, sign the release executables and installer to reduce SmartScreen warnings.

### Engine

WebView2/Blink is the only browser engine. There is no engine selector and no bundled Gecko, Servo or Ultralight backend.

### Session data

- A cryptographically random session directory is created under the system temp folder for each launch.
- The session folder holds the private-window profile. Stale Search WV session folders are swept at startup.
- Normal windows share a persistent WebView2 profile under LocalAppData. Cookies, site storage, browsing history, download history and disk cache persist until cleared manually in Settings > Privacy & data.
- Downloads go to the Windows Downloads folder by default, or to a custom persistent folder. HTTP downloads are queued in one on-demand aria2c JSON-RPC service with cookies exported from the active profile; the Downloads panel pauses, resumes and stops transfers without spawning a process per download.
- Preferences live in the current user's registry. Credentials live only in Windows Credential Manager under the Search WV vault. Password values are never written to preferences or logs.
- Private windows use their own temporary WebView2 profile in the session folder with InPrivate enabled, and skip both password managers and bookmarks.

### Optimization budget

1. One main browser process plus WebView2's required runtime processes; do not promise a one-process browser.
2. No bundled Chromium/CEF payload, no telemetry, no background updater.
3. Create the WebView lazily, suspend inactive tabs, and avoid polling timers.
4. Keep browser chrome native and small; avoid a second HTML UI runtime.
5. Make cache and download lifecycle explicit and bounded.
6. The Minecraft switch in Performance applies the low-memory tuning profile for use alongside games.

### Build components

- `src/app.c`: Win32 shell, tabs, settings and search-provider selection.
- `src/search_fallback.h`: bundled C search-provider URL construction.
- `src/webview2_adapter.cpp`: WebView2 C++ COM adapter exposing a C ABI to `app.c`.
- `src/accounts.cpp`, `src/swv_vault_ui.cpp`: Credential Manager vault UI.
- `src/swv_downloads.cpp`: downloads panel, single aria2c RPC service (pause/resume/stop, speed limit), persisted history and WebView2 fallback entries.
- `src/svg_icons.cpp`, `src/assets/`: icons and app artwork.

## Build and portable export

Build target: Windows 10/11 x64, Visual Studio 2022 C/C++ build tools and Desktop development with C++, Windows SDK, CMake 3.24+, WebView2 SDK and Evergreen WebView2 Runtime. Search routing uses the bundled C implementation; no separate language compiler or runtime is required.

Run `.\SearchWV.ps1` from any directory. The script force-closes running Search WV app processes and their WebView children before rebuilding, so unsaved work may be lost. Run PowerShell as administrator if Windows denies termination:

```powershell
.\SearchWV.ps1
.\SearchWV.ps1 -WebView2SdkDir 'C:\path\to\microsoft.web.webview2\<version>'
```

What the master script does:

- Default: incrementally builds to `build\Release\Search WV.exe`, reusing the CMake tree and cached dependencies, then launches unless `-NoLaunch` is passed. Use `-Clean` for a fresh build. The script force-closes running Search WV app processes before building, so unsaved work may be lost.
- Missing build dependencies are cached per-user under `%LOCALAPPDATA%\Search WV\Cache` (WebView2 SDK and aria2); legacy `%LOCALAPPDATA%\SearchWV-Cache` is also removed during cleanup. `-Clean` deletes the build folder and these downloaded SDK/dependency caches.
- The updater downloads prebuilt, SHA-256 verified, Authenticode-signed release ZIP assets. It does not download source or compile C/C++ on a user's PC. GitHub source links are for development only; releases should come from `https://github.com/ahmed65-boton/Search-WV/releases/`.
- It fetches and SHA-256 verifies the official aria2 1.37.0 Windows x64 release when no `-Aria2Path` is supplied.
- `-SkipRegistration` skips browser registration. By default it registers HTTP and HTTPS support for the current Windows user and preserves the default browser choice. Use the browser menu to open Windows Default apps.
- `Search WV Setup.exe` is a self-contained native offline installer: its RCDATA resources contain Search WV, Updater, Deletion, aria2, and the bundled license/terms. It needs no loose install files or network connection, but Evergreen WebView2 Runtime must already be present.
- `-Export` builds and creates `Search WV-portable.zip` (or `-ExportPath`), with a fixed WebView2 runtime (or `-WebView2RuntimeDir`), aria2c, Setup, Updater, Deletion, license notices and its source archive. Export skips registration and launch. The archive is large because the browser runtime is included.
- `-Installer -UpdateManifestUrl <https-url>` builds and starts the in-house per-user installer. It installs into `%LOCALAPPDATA%\Programs\Search WV`, adds a Start menu entry and Windows URL registration, and stores the update manifest URL.
- `-Version <major.minor.patch>` controls release metadata used by the installer and updater. Release manifests use `{"version":"1.0.0","package_url":"https://.../Search-WV.zip","allowed_host":"updates.example.com","package_sha256":"64-character-hex","publisher_thumbprint":"40-character-sha1-thumbprint"}`.
- `-CertificateThumbprint <thumbprint> [-TimestampUrl <https-url>]` Authenticode-signs Search WV, Setup, Updater and Deletion with a local certificate/private key. Release builds intended for updates must be signed.
- `-UpdateManifestOut <path> -UpdatePackageUrl <https-url>` writes the signed-package manifest for an export, including the package SHA-256.
- `-Measure -Samples N [-Details]` runs only the memory meter described under Measuring the result. `-Samples` accepts 1 to 120 and defaults to 5.

Requirements: Visual Studio 2022 C++ tools, Windows SDK and CMake 3.24+. The build uses `-G 'Visual Studio 17 2022' -A x64` with `build\swv-native` for CMake intermediates and `CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded`.

## Windows verification checklist

1. Start two normal windows. Open an HTTPS page in each, drag tabs, mute a playing tab, stop a load and use F11 twice. Confirm fullscreen covers the taskbar and restores the previous window position and maximized state.
2. Press Ctrl+F, search for text, use Enter and Shift+Enter, then close with Esc. Use Ctrl++ , Ctrl+- and Ctrl+0 to verify zoom and persistence after restart. Right-click a link and check Open link in new tab and Copy link address.
3. Bookmark a disposable test page. Close it, reopen with Ctrl+Shift+T, then check Ctrl+H. Restart and verify bookmarks and open tab URLs restore, while private windows remain unrecorded.
4. Start a private window. Confirm your normal website session is absent and the saved vault is unavailable. Close it and check temporary folder cleanup.
5. Change one permission on a test site and restore Ask again. Check a known working Windows Hello sign-in separately from password autofill.
6. Use a test account to verify the chosen password manager. Verify automatic saving and updating only after opting in and restarting.
7. Finish a test download, close a popup, then switch tabs. Check that background tabs are recycled (Parked count) in Performance after the idle delay and reload when selected, or test Suspend if selected. Also verify Pause, Resume and Stop in the Downloads panel, cycle the speed limit button, restart and check completed history and interrupted resume. Stop must remove the partial file and `.aria2` control file.
8. In a disposable session, test renderer recovery and browser recovery with unsaved work closed. Check that repeated failures stop retrying.
9. Run `.\SearchWV.ps1 -Measure -Samples 10 -Details` on the same pages for a before and after comparison.

## Privacy behavior

Normal windows share a persistent WebView2 profile under LocalAppData. Browsing history, download history, disk cache, cookies and site storage persist until you clear them in Settings > Privacy & data; nothing is cleared automatically on exit. Window history and recently closed tabs are cleared from the same page. Private windows use a separate temporary WebView2 profile in the session folder with InPrivate mode, and skip both password managers and bookmarks.

Downloads default to the Windows Downloads folder; files saved to a custom folder remain there. Stale session folders owned by Search WV are swept at startup.

The search provider and other preferences persist in the current user's registry. Saved passwords are stored only in Windows Credential Manager under the Search WV vault, never in a plaintext file.

## License

Project code: GNU General Public License v3 (GPLv3). Bundled aria2 is distributed under its own license; portable exports include its notices and source archive.
