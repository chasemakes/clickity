<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="https://shieldcn.dev/header/grid.svg?title=Clickity&amp;subtitle=Clicks%2C+right+on+cue.&amp;align=center&amp;theme=violet&amp;mode=dark" />
    <img src="https://shieldcn.dev/header/grid.svg?title=Clickity&amp;subtitle=Clicks%2C+right+on+cue.&amp;align=center&amp;theme=violet&amp;mode=light" alt="Clickity — Clicks, right on cue." />
  </picture>
</p>

<p align="center">
  A lightweight desktop autoclicker with precise timing, flexible targeting, and a global start/stop shortcut.
</p>

<p align="center">
  <a href="package.blood"><img src="https://shieldcn.dev/badge/version-0.2.0-7c3aed.svg?variant=secondary&amp;logo=false" alt="Version 0.2.0" /></a>
  <a href="https://blood-lang.org/"><img src="https://shieldcn.dev/badge/Blood-0.0.30-b9e643.svg?variant=secondary&amp;logo=false" alt="Built with Blood 0.0.30" /></a>
  <a href="https://github.com/chasebailly/clickity/stargazers"><img src="https://shieldcn.dev/github/stars/chasebailly/clickity.svg?variant=secondary" alt="GitHub stars" /></a>
  <a href="https://github.com/chasebailly/clickity/commits/main"><img src="https://shieldcn.dev/github/last-commit/chasebailly/clickity.svg?variant=secondary" alt="Last commit" /></a>
  <a href="LICENSE"><img src="https://shieldcn.dev/badge/license-MIT-22c55e.svg?variant=secondary&amp;logo=false" alt="MIT license" /></a>
</p>

Clickity is a small desktop app for Linux, macOS and Windows, written in [Blood](https://blood-lang.org/). Its interface is drawn on the GPU, with no webview or browser runtime, and the same process handles timing, global shortcuts, and native mouse input.

> [!IMPORTANT]
> Clickity generates real mouse input. Test new configurations somewhere harmless, keep the stop shortcut in mind, and only use automation where you have permission.

## Features

- **Precise intervals** — combine hours, minutes, seconds, and milliseconds.
- **Any mouse button** — automate left, middle, or right clicks.
- **Flexible repeat modes** — run for an exact count or until you stop it.
- **Two targeting modes** — follow the live cursor or return to fixed X/Y coordinates for every click.
- **Position capture** — move the pointer anywhere and press `F7` (rebindable) at any time to save its coordinates.
- **Global control** — start or stop Clickity from any application with a configurable shortcut (`F6` by default).
- **Rebindable shortcuts** — change the start/stop and position-capture shortcuts from the settings button next to **Start clicking**.
- **Persistent preferences** — restore your last configuration on launch while always starting safely in an idle state.
- **Responsive cancellation** — stop immediately, even while waiting through a long interval.
- **Clear feedback** — see inline validation, live click progress, and native errors.

## Getting started

Clickity does not have packaged downloads yet. Run it from source with the steps below.

Every system needs [Blood](https://blood-lang.org/) 0.0.30. Blood is pre-alpha and changes often, so `package.blood` pins this version. Start with the source:

```bash
git clone https://github.com/chasebailly/clickity.git
cd clickity
```

### Linux

You need:

- A Wayland or X11 session and a working Vulkan driver
- [Rust](https://www.rust-lang.org/tools/install) 1.87 or later, only to compile the graphics library once
- Clang 19 or later and Git, plus the development packages below

On Debian or Ubuntu, install the native dependencies with:

```bash
sudo apt update
sudo apt install -y clang libclang-dev lld git libwayland-dev libxkbcommon-dev libfreetype-dev \
  libharfbuzz-dev libfontconfig-dev libxcb1-dev libxcb-randr0-dev libxcb-xkb-dev \
  libxcb-xtest0-dev libvulkan1
```

Build the pinned graphics library and launch the app:

```bash
eval "$(tools/setup-wgpu.sh)"
blood run --release
```

`tools/setup-wgpu.sh` compiles [`wgpu-native`](https://github.com/gfx-rs/wgpu-native) into `~/.local/share`, which takes about a minute the first time, and prints the `BLOOD_CC` setting that Blood needs. Set `BLOOD_CC` again in each new shell.

The script turns on `wgpu-native`'s low-memory setting. The official build works too, but makes Clickity hold about 200 MB of GPU memory instead of 27. To use it and skip Rust, run `tools/setup-wgpu.sh --prebuilt`, which needs `curl` and `unzip`.

### macOS

You need a Mac with Apple silicon, macOS 15.2 or later, and Xcode 16.3 or later with its command line tools. Build the app and open it:

```bash
tools/package-macos.sh
open dist/Clickity.app
```

Clickity needs permission to click. The first start asks for it:

- **macOS 27.3 or later:** Clickity opens **System & App Protection Override** in System Settings. Press **+**, choose Clickity, and confirm. macOS warns that the app could read and control everything on the Mac, because it has no smaller permission for sending clicks to every app. Clickity uses it only to click.
- **Older versions:** allow Clickity under **Privacy & Security > Accessibility**.

Then reopen Clickity. Unless you set `CODESIGN_IDENTITY`, macOS treats every build as a new app and asks again after each one.

On an Apple keyboard, hold **Fn** with F6 and F7 unless macOS is set to use the top row as standard function keys.

### Windows

`Clickity.exe` is built on Linux, with Clang, LLD and Microsoft's SDK from [`cargo-xwin`](https://github.com/rust-cross/cargo-xwin):

```bash
cargo install cargo-xwin
cargo xwin cache xwin
tools/package-windows.sh
```

Copy `dist/Clickity.exe` to a 64-bit Windows 10 or 11 PC and run it. It needs no installer and no other files.

## Using Clickity

1. Set how long Clickity should wait between clicks.
2. Choose the mouse button and either a click count or **Until stopped**.
3. Select **Follow cursor** or **Fixed position**. For a fixed target, move the pointer to the target and press `F7` to record its coordinates.
4. Select **Start clicking** or press the global shortcut. Press the shortcut again—or select **Stop clicking**—to stop.

The first click occurs after one complete interval. Starting **Follow cursor** from the window adds a three-second countdown so you can move away from the Start button; starting with the global shortcut begins immediately. The capture shortcut stays registered for the whole session. Both shortcuts are rebindable from the settings dialog, and neither can be assigned the other's combination. Capture is ignored while a click run is active, since the settings are locked then. Neither shortcut acts while you are recording a new one.

Preferences are saved to `settings.json` in a `clickity` folder inside your configuration directory: `$XDG_CONFIG_HOME` or `~/.config` on Linux, `~/Library/Application Support` on macOS, and `%APPDATA%` on Windows.

## Platform support

| Platform | Status | Notes |
| --- | --- | --- |
| Linux (Wayland, wlroots) | Supported | Sway, Hyprland, labwc and similar: clicks use the compositor's virtual pointer. |
| Linux (Wayland, KDE and GNOME) | Supported | Clicks go through XWayland, and the desktop may ask for permission. GNOME draws no title bar for Clickity; run it with `WAYLAND_DISPLAY=` to get one through X11. |
| Linux (X11) | Supported | Clicks use the XTest extension. |
| Windows | Supported | Tested on Windows 11. A normally launched app cannot click inside applications running as administrator. |
| macOS | Supported | Apple silicon, macOS 15 or later. Needs the Accessibility permission, called System & App Protection Override since macOS 27.3. |

On Wayland, global shortcuts are X11 key grabs. The compositor decides which keys reach them while a native Wayland window has focus, and position capture knows where the pointer is only while it is over an X11 window.

F13 to F24 cannot be recorded as shortcuts in the settings dialog.

Very short intervals are best-effort on every platform. Operating-system scheduling means Clickity cannot provide hard real-time guarantees.

## Development

The main project commands are:

| Command | Purpose |
| --- | --- |
| `blood run --release` | Run the desktop app |
| `blood test` | Run the test suite with a fake desktop |
| `blood check && blood lint` | Check and lint the code |
| `blood build -o clickity` | Build one self-contained program |
| `BLOOD_CPU=generic blood build -o clickity` | Build a program that also runs on older processors |
| `tools/package-macos.sh` | Build `dist/Clickity.app` on a Mac |
| `tools/package-windows.sh` | Build `dist/Clickity.exe` on Linux |
| `python3 tools/gen_icons.py` | Regenerate the icon outlines after editing an SVG |

## How it works

`src/main.blood` starts two things: the window loop and the click engine, which runs in its own task. The engine sleeps until the next click is due, a global shortcut is pressed, or the window wakes it, so an idle Clickity does no polling. It schedules each click from the previous deadline, which keeps small delays from adding up, and it handles the start/stop shortcut itself, so stopping never waits for the interface to draw.

`src/engine.blood` keeps those decisions in a plain state machine. Everything that touches the computer goes through the `Device` service in `src/device.blood`; the real one calls the file in `native/` for the system it was built for, and tests provide a fake one, so the test suite never generates real input.

## Project structure

```text
clickity/
├── src/
│   ├── main.blood        # App startup, window loop and window size
│   ├── app.blood         # Window state, messages and what each one does
│   ├── view.blood        # Main window and settings dialog
│   ├── engine.blood      # Click scheduling and the engine task
│   ├── device.blood      # Shortcuts, pointer and sleep, as a replaceable service
│   ├── model.blood       # Click configuration and run state
│   ├── settings.blood    # Saved preferences and validation
│   ├── shortcuts.blood   # Shortcut parsing, labels and recording
│   ├── theme.blood       # Palette and fonts
│   ├── icons.blood       # Vector icons (outlines in icon_paths.blood)
│   └── *_tests.blood     # Tests
├── native/               # Calls into Linux, macOS and Windows, and the embedded fonts
├── tools/                # wgpu-native setup, packaging and the icon generator
├── assets/               # Fonts, UI icons, and app icons
└── package.blood         # Dependencies and native build settings
```

## Contributing

Bug reports and focused pull requests are welcome. Before opening a pull request, run:

```bash
blood check
blood lint
blood test
```

Changes involving native input should be tested on Windows, macOS, and an X11, a KDE or GNOME, and a wlroots desktop. Keep automated tests behind the fake `Device` so the test suite never clicks the user's desktop.

## License

Clickity is available under the [MIT License](LICENSE).
