# Search WV on the T440p

This update applies to the uploaded Windows source tree or either previous performance patch. Close Search WV and run Apply-Engines.ps1 from the extracted patch directory. The default destination is F:\Search WV. Use -Project to select another copy. The installer checks the source versions and saves overwritten files in a sibling backup directory before building. Only after a successful build does it remove three matching obsolete root files. Restore the backup over your source tree if you need to roll back. The two new helper scripts can be removed separately.

The existing x64 WebView2 SDK, icon and Goose source remain in place. Building needs your existing Goose compiler, CMake 3.24 or later, Visual Studio C++ tools and the Windows SDK. Running websites needs Evergreen WebView2.

## Measuring the result

1. Close all Search WV windows, start the Release executable and leave it on the new tab page. Give it ten seconds. In the project directory run `./Measure-SearchWV.ps1 -Samples 10`. With a fresh launch, expect zero WebView2 children even after opening more empty tabs. Do not open websites or refresh site data during this test.
2. Repeat with Minecraft 1.8.9 in the same world, at the same settings. Type into the centered search box, switch tabs and resize the browser to check responsiveness. The meter measures memory, not input latency.
3. Repeat with LibreWolf using the same pages, window state, extensions and settling time, ideally running each browser separately. The meter includes all Search WV instances in your Windows session and descendant WebView2, Ultralight and Servo engine processes. It counts all librewolf.exe instances in that session. Run both browsers with normal user permissions.
4. Compare PrivateRAM_MiB across runs. This is private resident memory. Commit_MiB is a separate allocation metric. Neither counts shared GPU memory. The sample peak is not the maximum between samples. Process creation and exit during sampling can affect results.
5. Test a real website separately. The first navigation pays the runtime startup cost. Home displays the native page, preserving the existing browser controller for history. Returning Home or switching to a blank tab after browsing can therefore use more memory than a fresh launch. Web pages, audio, downloads and the runtime can exceed 250 MiB. Hidden pages request reduced memory use and suspension, which the runtime may decline.
6. In Passwords and accounts, click Refresh to load site cookies on demand. This can start WebView2. Vault entries alone do not require it. Check your usual sign-in, downloads and restore-from-minimized behavior before switching daily use.

The 100 and 250 MiB figures are performance targets. No Windows RAM, speed or comparative benchmark is included. The older README in the base project predates the persistent profile and tabs. The current application uses a persistent profile under LocalAppData, and clears selected browsing data on normal exit. The default downloads folder is temporary. Move files you want to keep or choose a persistent custom folder.

## Performance controls

Open Settings > Performance. Click each row to cycle its value. Close all windows and reopen to apply. Every mode uses the same WebView2 environment and profile. Existing Windows credentials and profile paths are unchanged.

- Startup defaults to On demand. Warm engine creates the environment during startup. One spare also prepares a single hidden controller for the first request. The spare is consumed once. It is dropped when real browsing wins the race. Both warm modes can raise startup memory.
- Keep running leaves hidden pages running subject to WebView2 throttling. Suspend asks WebView2 to sleep idle pages. Recycle also closes eligible older controllers and reloads their URLs on selection. Suspend is the default.
- Recycle keeps zero, one or three recent background web tabs in addition to the selected tab. This is a retention preference, not a hard cap. Hidden audio, tabs associated with downloads or popup windows, and tabs that fail the page or suspension checks can remain loaded. Active tabs hidden by Settings or minimization are never discarded.
- Recycle retains title, URL and integer scroll position in RAM. Scroll restoration runs once on a successful matching URL and can miss dynamically loaded content. Form and media checks are best effort. Reopening navigates by URL, so Back history, POST state, unsaved edits, calls and web app state may be lost. Use Suspend for work, purchases and logins.
- Low requests reduced memory for hidden tabs. Normal leaves memory policy to WebView2. Memory targets are advisory.
- To test Chromium switches, close every instance and run `& '.\build\Release\Search WV.exe' --experiments`. The bottom three rows are visible only in that mode. Choose a renderer hint (automatic, 2 or 4), disable Translate or disable OptimizationHints. Exit and launch with --experiments again to test. A normal launch always ignores those three preferences. These switches are experimental and can be ignored, changed or removed by the runtime. Use normal mode for daily browsing.
- Engine choices require separate implementations. This patch supports WebView2, an AppCore helper and a hosted Servo shell. No bitmap thumbnails or disk snapshots are created.
