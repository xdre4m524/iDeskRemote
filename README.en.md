<p align="center">
  <img src="app/assets/logo.png" width="320" alt="iDeskRemote">
</p>

<p align="center">
  <strong>Mirror and control your iPhone on Windows over USB.</strong><br>
  Low latency · Key mapping for games · Small native C++ app · Open source
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0--only-3DA639.svg" alt="GPL-3.0-only"></a>
  <img src="https://img.shields.io/badge/platform-Windows%2010%20%2F%2011%20x64-0078D4.svg" alt="Windows 10 / 11 x64">
  <img src="https://img.shields.io/badge/iOS-17.4%20%E2%80%93%2026-000000.svg" alt="iOS 17.4 – 26">
  <img src="https://img.shields.io/badge/C%2B%2B-20-00599C.svg" alt="C++20">
</p>

<p align="center">
  <a href="#features">Features</a> ·
  <a href="#quick-start">Quick start</a> ·
  <a href="#key-mapping-for-games">Key mapping</a> ·
  <a href="#build-from-source">Build</a> ·
  <a href="#architecture">Architecture</a> ·
  <a href="#license-and-acknowledgments">License</a>
</p>

<p align="center"><a href="README.md">Tiếng Việt</a> · <strong>English</strong></p>

![The iDeskRemote key map editor](docs/editor.png)
<p align="center"><sub>The key map editor: drag a control from the panel onto its place on the game screen.</sub></p>

iDeskRemote is an open-source tool that brings an iPhone's screen and sound to a Windows PC over
a USB cable and lets you control the phone with mouse and keyboard. The project focuses on **low
latency** and **key mapping for games** (shooters, MOBAs…), in a small app written in plain
Win32 C++.

Screen capture and input delivery are built on
[iPhoneMirror](https://github.com/RayrenSX/iPhoneMirror); iDeskRemote is a leaner front end aimed
at gaming and live streaming.

## Features

**Picture and sound**

- The iPhone screen over USB, GPU-decoded, at 60 frames per second; the phone's audio on the PC.
- Low-latency video mode: every frame is shown as soon as it is decoded.
- A frameless, square-cornered pop-out view with a fixed title, for clean OBS captures.
- Full screen, PNG screenshots, automatic rotation.

**Control**

- The left mouse button is a finger: tap, hold, drag. The wheel scrolls.
- The keyboard types into the iPhone like an external keyboard.
- Home, App Switcher, Lock and Volume buttons in the panel; drag up from the bottom of the
  picture to go Home.

**Key mapping for games**

- A visual editor: drag controls onto the screen, drag to move, wheel to resize, press a key to assign.
- Thirteen kinds of control: tap/hold, toggle, rapid fire, quick tap, move stick (with sprint),
  mouse look, aimed skill, skill cancel, swipe, layer switch, tap sequence, two-finger pinch,
  chat typing.
- Gamepads (Xbox and other XInput pads): buttons are keys, analog sticks drive the virtual stick
  and the camera.
- Profiles refit themselves to a differently shaped screen; import, export and a library of
  profiles by genre.
- A test view that shows, on the picture, the touches the app is sending.
- Key combinations (Ctrl+1), and double, long and short presses for different actions.
- Key layers: one key swaps the whole layout (driving, the backpack…), up to four layers.
- A name for every control; undo / redo in the editor (Ctrl+Z / Ctrl+Y).
- Starter profiles for shooters and MOBAs; any number of profiles, switched from the panel.
- Keyboard keys, every mouse button and the wheel can all be bound.

**The app**

- One executable under 1 MB with a custom-drawn interface; no .NET required.
- Vietnamese and English, six light/dark themes, six accent colours.
- A start-up check that finds what is missing and offers a fix for each item.

<p align="center">
  <img src="docs/ui.png" height="520" alt="Main window">
  &nbsp;&nbsp;
  <img src="docs/setting-ui.png" height="520" alt="Settings page">
</p>
<p align="center"><sub>The main window and the Settings page (Sand theme).</sub></p>

## Requirements

| | |
|---|---|
| PC | Windows 10 / 11 x64 with **Apple Devices** or **iTunes** installed |
| iPhone | iOS 17.4 to iOS 26, a data cable. **iOS 27 is not supported yet** |
| For control | **Developer Mode** enabled on the iPhone (the app walks you through it). Not needed for viewing only |
| Bundled dependency | Python 3.11+ for the input bridge (the app creates its own environment) |

## Quick start

There are no prebuilt releases yet. For now, [build from source](#build-from-source), then run
`dist\iDeskRemote.exe`.

### First launch

On every start the app checks three components and offers a fix for whatever is missing:

| Item | What it is | Fix offered in the app |
|---|---|---|
| Apple service | Apple Mobile Device Service is running | Start the service, or install Apple Devices from the Microsoft Store |
| USB capture driver | The `libusb0` filter is attached to the connected iPhone | **Install the driver** (needs administrator rights), then replug the cable |
| Input bridge | The Python environment of the touch/key sender | **Install the bridge** (needs a network connection) |

Each new iPhone is taken through three steps, with instructions under each one:

![iPhone setup steps](docs/setup-steps.png)

1. **Connect the iPhone** with a cable and unlock it.
2. **Trust this computer** on the iPhone.
3. **Enable Developer Mode.** The switch is hidden by default; *Show the switch* makes it
   appear under Settings > Privacy & Security. Turn it on, restart the phone, then press *Check
   again*.

The first time control is started, the bridge downloads the Developer Disk Image that matches the
iPhone; this needs a network connection and can take a few minutes.

### Everyday use

- Plug in the iPhone, unlock it, open the app: the picture appears by itself.
- Click in the view to touch; type to enter text.
- `F1` switches key mapping on and off, `F2` opens the map editor.

## Key mapping for games

Press `F2` (or **Edit map** in the panel). The panel turns into a palette:

1. **Add a control:** press a kind of control and drag it onto its place on the game screen.
2. **Assign a key:** click the control, then press a key (the right, middle and side mouse
   buttons count). Hold Ctrl, Shift or Alt and press a key for a combination. The left button and
   the wheel are chosen under *Mouse / wheel*.
3. **Adjust:** drag to move, use the wheel to resize, `Del` to delete, `Ctrl+Z` to undo. Other
   settings (press style, layer, name…) are in the panel.
4. Press `F2` again to finish. Changes are saved automatically.

### Kinds of control

| Kind | Behaviour | Typical use |
|---|---|---|
| Tap / hold | Key held = finger held there. With *Mouse drags it while held*, the mouse drags that finger during mouse look | Jump, crouch, reload, basic attack; a fire button that holds the aim |
| Toggle | One press puts the finger down, the next lifts it | Hold-to-aim, hold-to-run |
| Rapid fire | Taps repeatedly while the key is held (2–20 per second) | Semi-automatic weapons |
| Quick tap | Always one short tap, however long the key is held | Levelling skills, weapon switch on the wheel |
| Move stick | Four direction keys drive a virtual stick; a sprint key throws it further; a *follow cursor* key points it at the cursor | Movement (WASD, or hold the right button as in a PC MOBA) |
| Mouse look | The mouse drags a finger inside the look area to turn the camera; one key toggles it, another gives the cursor back while held. Separate vertical sensitivity, inverted axis, and its own sensitivity while aiming down sights | Shooters |
| Aimed skill | Hold the key and move the mouse to aim, release to cast; or cast at once on press | MOBA skills |
| Skill cancel | Drags the held skill onto the cancel area and lifts it | MOBAs |
| Swipe | One press = one swipe from the first point to the second | Dashes, opening panels |
| Layer switch | Touches nothing: switches to another key layer while held, or on/off per press | Driving, swimming, the backpack |
| Sequence | One press taps several points in turn, one step apart; can repeat while held | Buying items, multi-button combos |
| Pinch | Two fingers spread or close around a point; bound to the wheel by default | Zooming a map or a scope |
| Chat | Taps the chat box and lets the keyboard type into the iPhone; `Enter` sends and returns | In-match chat |
| Cross | Adds four buttons in a cross at once, on the four arrow keys | Games with separate direction buttons |

The move stick also has a **Ramp** (it eases out to the full throw, for racing games) and a
**Gamepad stick** setting (an analog stick drives it by how far it is pushed). Gamepad buttons are
assigned like keys: pick a key slot in the editor and press the button on the pad.

Buttons, skills, cancel, swipe and layer switches also take a **press style**: normal, double press,
long press (about 0.3 s) or short press. One key can carry two actions, for example a short press of
`F` to pick up and a long press to open a door.

### Starter profiles

In the editor, **From template…** creates a layout for two genres:

- **Shooter** (PUBG Mobile, Free Fire…): WASD with Shift to sprint, mouse look (`` ` `` toggles
  it, hold `Alt` for the cursor), left button fires and steers the aim, right button aims down
  sights at a lower sensitivity, plus action keys.
- **MOBA** (Arena of Valor…): WASD or hold the right button to move, `Q` `E` `R` as skills aimed
  with the cursor, `X` cancels, `Space` attacks.

The positions in a template are only a starting point. Every game, phone and player has a
different layout, so each control needs to be dragged onto its real place on your screen.

The [`profiles/`](profiles/) folder holds more profiles by genre (shooter, MOBA, racing);
**Profile > Import a profile…** opens straight into it, and **Export this profile…** saves yours to
a file to share. A profile records the screen shape it was arranged for; opened on a differently
shaped screen (another iPhone, an iPad) it is refitted so every control keeps its distance from
its screen edge.

### Testing a profile outside a match

Turn on **Show touches (map test)** in the Key mapping card: every finger the app is sending
appears as a dot on the picture, so you can press a key and see where it lands. It also works
without an iPhone (`iDeskRemote.exe --demo --landscape`).

![The touch test view](docs/touch-test.png)
<p align="center"><sub>Holding W, Space and Q with the cursor above and to the right of the character: the three blue dots are the fingers being sent.</sub></p>

Profiles are text files in `dist\keymaps`; they can be edited by hand and shared. Format:
[docs/KEYMAP.md](docs/KEYMAP.md).

> **A note on game rules.** Some games do not allow mouse and keyboard play, or match such
> players separately. Using key mapping in online games is at your own risk.

## Shortcuts

| Key | Action |
|---|---|
| `F1` | Key mapping on / off |
| `F2` | Open / close the map editor |
| `F3` | Home button |
| `F4` | Hide / show the panel |
| `F5` | Reload the profile; reconnect after an error |
| `F11` | Full screen |
| Drag up from the bottom of the picture | Release: Home. Pause on the way: App Switcher |
| `Alt` + drag / `Alt` + wheel | Move / resize the pop-out view |

## Streaming with OBS

**Pop out** moves the view into its own window named `iDeskRemote View`, frameless and with
square corners. In OBS add a *Window Capture* source, pick `[iDeskRemote.exe]: iDeskRemote View`
and the *Windows 10 (1903 and up)* method. Mouse and keyboard keep controlling the iPhone in the
pop-out window.

## Latency

The design aims to add nothing on the PC side:

- Presses and releases are sent at once; moves are coalesced, so input never queues up.
- In mouse look two fingers take turns, so the camera does not hitch when a finger reaches the
  edge of the look area.
- The input thread and the bridge run above normal priority.
- Video is decoded on the GPU and presented without queueing.

Reference figures from one test setup (iPhone 14, iOS 26.2):

| Stage | Result |
|---|---|
| Touch: from the app receiving it to the report being written to the device link | about 2 ms median |
| Video: from USB receive to on screen (the earlier default, one frame pipelined) | about 18–21 ms |

The **Low-latency video** setting (on by default) removes one frame of waiting in the GPU
readback, about 17 ms at 60 fps. If the picture stutters while the GPU is busy (recording,
streaming), turn it off under Settings > Performance. The time the iPhone takes to process a
touch and encode the picture cannot be measured or reduced from the PC.

## Build from source

You need Visual Studio 2022 Build Tools (C++), CMake and Python 3.11+.

```powershell
git clone https://github.com/xdre4m524/iDeskRemote.git
cd iDeskRemote
.\scripts\build.ps1
```

The script builds the video core and the app, runs the tests and lays out `dist\`. Then:

```powershell
.\dist\iDeskRemote.exe
```

Useful arguments: `--demo` (look at the interface without a device), `--demo --landscape`,
`--setup` (run the iPhone setup steps again).

## Architecture

```
Keyboard / mouse ──► iDeskRemote.exe ──► touch queue ──► input bridge (Python) ──► iPhone
                          ▲                                (CoreDevice, Universal HID)
iPhone ──USB──► iPhoneMirror.Core.dll (capture, decode, D3D11 presentation, audio)
```

| Folder | Contents |
|---|---|
| `app/` | The app: windows, control panel, map editor, key mapping engine, touch queue |
| `bridge/` | A wrapper around the upstream bridge (no clipboard polling, orientation reporting, latency statistics) |
| `upstream/` | A copy of iPhoneMirror: the video core and the HID bridge. Changes: [docs/UPSTREAM_CHANGES.md](docs/UPSTREAM_CHANGES.md) |
| `profiles/` | A library of key map profiles by genre |
| `scripts/` | Build, driver install, bridge environment, icon generation |
| `tests/` | Device-free tests: key mapping engine, touch queue, H.264, bridge protocol |

## Troubleshooting

| Symptom | What to do |
|---|---|
| Sound but no picture | The iPhone is locked: unlock it and keep the screen on |
| "Does not support iOS 27 yet" | The app has not been able to capture from a phone on iOS 27, so it does not connect. To try anyway, set `allow_unsupported_ios = 1` in `dist\idesk.cfg` |
| The iPhone "did not answer" when connecting | Restart the iPhone, unlock it and replug; if that does not help, use an Apple/MFi cable or another USB port |
| Control does not start | Press *Show the setup steps* in the Control card; check Trust and Developer Mode |
| Touches land rotated in landscape | Settings > Touch > *Turn*: pick 0°, 90°, 180° or 270° |
| The iPhone disappears from Windows after quick close/reopen cycles | Replug the cable |

Logs: `dist\idesk.log` (app), `dist\bridge.log` (bridge), `%TEMP%\iPhoneMirror-capture.log`
(video core). Please remove UDIDs and personal details from logs before attaching them to a report.

## Contributing

Report bugs and suggest features through
[Issues](https://github.com/xdre4m524/iDeskRemote/issues); pull requests are welcome. Key map
profiles for specific games are a useful contribution too. Before submitting, run
`.\scripts\build.ps1` to make sure the tests still pass.

## License and acknowledgments

iDeskRemote is released under [GPL-3.0-only](LICENSE): you are free to use, study, modify and
redistribute it, provided the licence is kept and the source of modified versions is published.

The project stands on:

- [iPhoneMirror](https://github.com/RayrenSX/iPhoneMirror) by RayrenSX (GPL-3.0-only): the USB
  capture core and the HID bridge.
- [pymobiledevice3](https://github.com/doronz88/pymobiledevice3): communication with iOS devices.
- [libusb-win32](https://github.com/mcuee/libusb-win32): the USB filter driver.

Full list: [upstream/THIRD_PARTY_NOTICES.md](upstream/THIRD_PARTY_NOTICES.md).

iPhone, iOS and AirPlay are trademarks of Apple Inc. This project is not affiliated with or
endorsed by Apple.
