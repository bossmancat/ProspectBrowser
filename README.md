# Prospect

A dark desktop browser for Windows 11. C++20 and Win32 around the Evergreen WebView2 Runtime, with a browser UI in plain HTML, CSS and TypeScript.

Another app called Prospect exists, so everything technical is named `ProspectBrowser`: the executable, the data folder, the mutex, registry keys and the AppUserModelID. The UI says "Prospect". The Start menu says "Prospect Browser".

## Build

You need Windows 11, Visual Studio 2022 or later with "Desktop development with C++" (including its CMake tools), Node.js 20 or later, and an internet connection the first time.

```powershell
.\build.cmd
```

This downloads the pinned dependencies, compiles the UI and the browser, runs the unit tests and leaves two files in `build\release`:

| File | What it is |
| --- | --- |
| `ProspectBrowser.exe` | The browser. One file, runs from anywhere. |
| `ProspectBrowserSetup.exe` | The installer. Per user, no administrator rights. `/S` installs silently, `/D=C:\folder` (last) picks a folder. |

`.\build.cmd debug` builds with assertions and DevTools for the UI itself.

End-to-end tests start the real browser with a throwaway profile. Windows pop up while they run (about 4 minutes):

```powershell
node tests\e2e\run.mjs
```

To finish sooner, run the parts `1/3`, `2/3` and `3/3` in three terminals and `"30 tabs"` afterwards: `node tests\e2e\run.mjs build\release\ProspectBrowser.exe 1/3`.

### Command line

`ProspectBrowser.exe [--private] [--new-window] [--data-dir=<folder>] [address or file ...]`. A second start hands its arguments to the running browser. `--data-dir` gives a fully separate profile and instance.

## Architecture

```
main window (HWND)
 ├─ DirectComposition visual   UI view: tabs, toolbar, internal pages     index.html
 ├─ page views                 one windowed WebView2 controller per tab
 └─ overlay window             overlay view: menus, dropdown, dialogs     overlay.html
```

- **The UI view fills the whole window, behind the page.** Native code places the active page below the toolbars. The new tab page, settings, history, bookmarks, errors, certificate warnings and crash pages are drawn by the UI view while the tab's own view is hidden. Sites therefore never share a document with internal pages, and a new tab opens without creating a view.
- **UI and overlay use visual hosting**, so the main window receives all mouse input for them. That is what makes the caption, resize borders, double-click maximize and the snap flyout native: `WM_NCHITTEST` is answered from rectangles the UI reports. Pages use ordinary windowed hosting, which gives them native touch, scrolling and drag and drop.
- **The overlay is a child window above the page**, sized and clipped to the open menu or dialog. The document inside always lays out in window coordinates; the visual is shifted so the right part shows. When idle it is parked off-screen, not hidden, because a hidden view stops drawing.
- **Messages** are JSON, typed in `ui/src/protocol.ts` and handled in `src/app/window_messages.cpp`. Only the two UI views register a message handler, and it also checks the sender's origin. Page views have web messages and host objects switched off.
- **UI files are embedded** in the executable and served to the two UI views under `https://prospect.invalid/`, a name that cannot resolve. Their Content-Security-Policy forbids network access, inline script and, through Trusted Types, any HTML from strings.
- **All tabs share one environment and one profile.** Private windows use a second, InPrivate profile of the same environment. The UI has its own InPrivate profile.

| Path | Contents |
| --- | --- |
| `src/core` | No windows, no engine: address parsing, Public Suffix List, filter engine, SQLite storage, session, settings |
| `src/app` | `App` (process, profile, windows), `BrowserWindow`, `Tab`, `UiView`, `Downloads` |
| `src/setup` | Installer and uninstaller |
| `ui` | TypeScript and CSS. `ui.ts` is the main document, `overlay.ts` the overlay |
| `resources/art` | The two characters, cut out, in two sizes |
| `resources/lists` | Bundled EasyList, EasyPrivacy and Public Suffix List |
| `tests` | Unit tests; `tests/e2e` drives the browser over the DevTools protocol |

### Data

Everything is in `%LOCALAPPDATA%\ProspectBrowser`: `settings.json`, `profile.db` (SQLite: history, bookmarks, session, downloads, site choices, icons), `lists` (updated filter lists) and `WebView` (the engine's cookies, cache and storage). A damaged `settings.json` or `profile.db` is renamed to `.bad` and replaced.

## Choices made where the brief was open

- **Addresses** without a scheme try https first and fall back to http once if nothing answers. A dotted name counts as an address only if its ending is on the Public Suffix List, or it has a port or a slash.
- **Popups** opened by a click become tabs next to their opener and keep `window.opener`. Ctrl+click and middle click open in the background.
- **Closing the last tab** closes the window. Closing the last window ends the browser and saves that window for next time.
- **Restored tabs** load when first shown, except the active one.
- **After a crash** the session always returns, even if startup is set to a new tab.
- **Certificate exceptions** last until the browser closes and are separate for private windows. Revoked certificates cannot be accepted.
- **Permission prompts** do not take the keyboard focus, so a site cannot catch a key press meant for something else.
- **Zoom** is remembered per site.
- **Pages without a background** get a white canvas once their text turns out to be dark; until then the area stays dark. This avoids white flashes without inverting anything.
- **SmartScreen is off** by default because it sends visited addresses to Microsoft. It can be turned on in Settings.
- **Saving passwords and form entries** is off by default and uses the engine's own encrypted store.
- **The look** is anime-themed: plum black, sakura pink, polka dots, cat ears on the active tab. The two characters come from pictures supplied by the owner of this project. `tools/cut_out.py` removed their backgrounds and `tools/make_art.py` added the sticker outline. Large figures in page corners hide in small windows.
- **The installer is part of this repository** (about 400 lines), so no installer toolkit is needed.

## Network activity

Prospect itself connects only to `easylist.to`, every four days, and this can be turned off. Out of the box the WebView2 engine also contacts Microsoft's configuration and SmartScreen servers. Prospect starts it with `--disable-background-networking`, `--disable-domain-reliability` and `--disable-features=msSmartScreenProtection`. With these, a network log (`--log-net-log`, runtime 150) shows no requests at all on an idle new tab page, and only the site's own requests with a page open.

Microsoft does not guarantee browser flags across runtime versions, and Windows' own "Diagnostic data" setting still governs what WebView2 reports as part of Windows.

## Known limits

- **Back and forward history of a tab** is not restored after a restart, a reopen or a duplicate. WebView2 has no way to save it.
- **Element hiding** applies only rules written for a specific site. The roughly 13,600 generic hiding rules in EasyList are skipped for speed, so an empty ad frame can remain. Rules with `csp`, `redirect`, `rewrite` and similar options are skipped too.
- **Background networking is off** in the engine, which also stops its component updates, such as certificate revocation sets and the Widevine module some streaming sites need.
- **Shortcuts win over pages.** Sites that bind keys like Ctrl+F or Ctrl+K themselves do not receive them.
- **Unsaved changes** are asked about when a tab is closed, not when a whole window is closed.
- **HSTS sites** with certificate errors can be bypassed like others; WebView2 does not say which sites use HSTS.
- **`view-source:`** tabs show the plain address in the address bar.
- **Files and links cannot be dropped** on the tab strip or toolbar. Dropping on pages works.
- **No** extensions, sync, tab tear-off, or password list.
- **The executables are not signed**, so Windows may warn when the installer is downloaded and run.

## Not verified

- Moving between monitors with different scaling. The code handles `WM_DPICHANGED`, but there was only one display to test on.
- Completing a sign-in through an OAuth popup. The flow was followed to Google's sign-in form, with the opener link intact.
- Real camera, microphone and location input. Prompts and remembered choices were tested, without devices.
- Touch, pen, screen readers and high-contrast mode.
- A PC without the WebView2 Runtime, and Arm64.
- White flashes were checked by sampling the screen about 20 times a second, so a single-frame flash could have been missed.
