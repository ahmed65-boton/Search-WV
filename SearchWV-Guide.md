# Search WV for Windows x64

Build with Windows PowerShell, Visual Studio 2022 Desktop development with C++, CMake 3.24 or newer, Goose and the WebView2 Evergreen Runtime. Run .\build.ps1 to rebuild. The script checks the previous project for Goose and WebView2 and downloads the SDK from NuGet if needed. Use -GooseCompiler and -WebView2SdkDir to specify existing paths.

## Controls

| Action | Control |
| --- | --- |
| New window or private window | Ctrl+N or Ctrl+Shift+N |
| Bookmark current page or remove it | Ctrl+D |
| Open and remove bookmarks | Ctrl+Shift+B |
| Window history | Ctrl+H |
| Reopen last closed page | Ctrl+Shift+T |
| Enter or leave fullscreen | F11 |
| Stop loading | Click the X in place of Reload or press Esc |
| Move, mute or close a tab | Drag and drop, right-click, or middle-click |
| Site information and permissions | Click the information icon on the address bar |
| Password mode, bookmarks, windows and history | Click the three dots beside Downloads |

## Data and recovery

- Normal windows share a WebView2 profile. Browsing history, download history and disk cache are scheduled for clearing when the last normal browsing window closes. Cookies and site storage persist. An abnormal exit can leave data behind.
- Window history and recently closed URLs are held in memory, up to 200 and 24 entries respectively. Reopening a tab navigates to its URL. Forms, POST requests and page state are not restored. Bookmarks persist in the current user's registry under Software\\Search WV\\Bookmarks.
- Private windows use a separate temporary WebView2 folder and request InPrivate mode. They skip both password managers and bookmarks. Downloads default to temporary storage. Files explicitly saved elsewhere remain. A crash may leave temporary files until a subsequent session.
- The existing Search WV vault is the default. To use WebView2's password prompts, choose WebView2 password prompts in the three-dot menu and restart all windows. The separate WebView2 store handles supported save, update and autofill flows. Existing vault entries stay in the vault. Switching managers does not transfer or delete entries.
- The site panel shows the origin and URL scheme. It does not inspect the full certificate chain. For HTTPS pages, select Ask again, Allow or Block for camera, microphone, location and notifications.
- A renderer exit triggers reload. On a browser process exit the app rebuilds the controls from the last recorded web URLs, opening background pages on demand. Repeated failures within 15 seconds pause automatic retries. Unsaved work and download progress may be lost.

## Windows verification checklist

1. Start two normal windows. Open an HTTPS page in each, drag tabs, mute a playing tab, stop a load and use F11 twice.
2. Bookmark a disposable test page. Close it, reopen with Ctrl+Shift+T, then check Ctrl+H. Restart and verify only the bookmark persists in these menus.
3. Start a private window. Confirm your normal website session is absent and the saved vault is unavailable. Close it and check temporary folder cleanup.
4. Change one permission on a test site and restore Ask again. Check a known working Windows Hello sign-in separately from password autofill.
5. Use a test account to verify the chosen password manager. Verify automatic saving and updating only after opting in and restarting.
6. Finish a test download, close a popup, then switch tabs. Check background suspension in Performance after the idle delay.
7. In a disposable session, test renderer recovery and browser recovery with unsaved work closed. Check that repeated failures stop retrying.
8. Run .\Measure-SearchWV.ps1 -Samples 10 -Details on the same pages for a before and after comparison.

## In-place update

Run the combined PowerShell file from any directory. It installs the source in F:\Search WV and uses build\swv-native for CMake intermediates. The executable is build\Release\Search WV.exe. No second browser project is created. Rebuild with .\build.ps1. If Goose is missing or the initial build fails, the script uses the matching C search provider implementation. Visual Studio 2022 C++ tools, Windows SDK, CMake 3.24+ and WebView2 Evergreen Runtime are required. SDK download requires NuGet access if no suitable SDK is installed.

The script registers HTTP and HTTPS support for the current Windows user. It leaves the default browser selection unchanged. Use the browser menu to open Windows Default apps. Opening a registered web link starts a new window. Use -SkipRegistration to skip registration and -NoLaunch to skip startup.

Only files in the embedded source manifest are updated. Unrecognized revisions of files that need replacing are preserved in a local ZIP in the project. Only matching obsolete engine headers and scripts are removed. Existing SDKs, external engine binaries, profile data, unrelated files and user downloads are not deleted by the patch. Avoid sharing private files or password exports with source code.

## Additional controls

- Right-click a tab to pin or unpin it for the current window. Pins stay together on the left. Use All tabs in the three-dot menu for hidden tabs. A window supports 128 tabs.
- Open a page, choose Customize new tab shortcuts and assign a slot. The six slots are stored per Windows user. Use the same menu to remove one.
- Manage Windows passkeys launches the Windows Settings page where available. Search WV does not import passkeys.
- Block ads and trackers starts off. This local filter covers selected advertising and analytics hosts and their subdomains. It skips document navigation, has no cosmetic rules, and does not guarantee removal of all ads. Toggle it in the three-dot menu and reload the page. A site may depend on a blocked service.
- Settings support the wheel and arrow or page keys. Background tabs now suspend instead of being discarded by URL. Older Recycle settings use Suspend. The recent-tabs preference keeps selected recent tabs awake unless conservation mode is active.
