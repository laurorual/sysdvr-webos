# SysDVR WebOS

A native Nintendo Switch streaming client for **LG webOS TVs**.

The app now supports two streaming backends:

- **SysDVR** in TCP Bridge mode (720p30 H.264 + PCM audio)
- **Switch Frame Tap** in Network mode (H.264 + PCM audio, up to 720p60/1080p60 depending on the console/game)

Both backends use the LG hardware H.264 decoder through NDL DirectMedia. Switch Frame Tap video is paced from the console's presentation timestamps, while its SDL audio queue adapts to underruns and drops stale PCM after transport stalls.

> This is an unofficial community project and is not affiliated with Nintendo,
> LG, SysDVR, or Switch Frame Tap.

## Features

- H.264 hardware-decoded video through NDL DirectMedia
- PCM stereo audio at 48 kHz
- automatic LAN discovery for both SysDVR and Switch Frame Tap
- optional Switch Frame Tap gamepad forwarding to the console
- local Switch Frame Tap diagnostic-report capture
- unified console/server-selection UI
- automatic reconnect after sleep, server restart, or transient transport failure
- multiple-console discovery
- detailed diagnostic logging and TCP transport metrics
- no FFmpeg required on the TV

### SysDVR backend

- Uses TCP Bridge ports 9911 (video) and 9922 (audio)
- Protocol 02/03 support
- Shared NDL audio/video timeline for timestamp-based A/V sync
- 720p30 capture from the Switch capture service

### Switch Frame Tap backend (beta)

- Uses UDP 9951 discovery + TCP 9950 streaming
- SFTR v2 support, including Switch Frame Tap v0.7.20+ controller capability and v0.7.24+ diagnostic reports
- console-timestamp video pacing with a bounded frame queue and adaptive latency target
- adaptive SDL PCM S16LE stereo 48 kHz queue to reduce underruns without allowing stale audio to accumulate
- optional SFTI controller forwarding when **Controls from the viewer** (`viewer_input = 1`) is enabled on the Switch
- forwards the first SDL-recognized game controller; configurable mappings and multi-controller selection are not included yet
- SFTG diagnostic reports can be requested with F2 on an external keyboard and are saved locally on the TV (8 MiB maximum; never uploaded)
- accepts the v0.7.16 crop flags; does not opt into client-side cropping (`SFTC`), so the Switch scales/crops for the viewer
- reports upstream status messages (e.g., no game, keyboard open, unsupported game) on the waiting screen
- H.264 IDR/P-frame recovery with fresh-keyframe requests (`SFTK`)
- dynamic 720p/1080p decoder reconfiguration
- transport diagnostics for slow payloads, receive-queue depth and TCP state
- bounded TCP connect timeout so failed reconnect attempts do not hang for many seconds

Switch Frame Tap itself is still under active development. During testing, transport stalls were reproduced with its official PC client as well as this webOS client, so current stream instability can originate on the Switch/server side rather than the TV client.

## Requirements

- LG TV with **webOS 4+**
- Developer Mode or a compatible homebrew environment
- Nintendo Switch on the same local network
- One of:
  - SysDVR configured for **TCP Bridge**, or
  - Switch Frame Tap configured for **Network** streaming
- 5 GHz Wi-Fi or Ethernet is recommended

A Switch Lite can use Switch Frame Tap at 720p. 1080p support is implemented in the webOS client but still needs broader real-hardware testing with dock-capable consoles.

## Controls

| Remote input | Action |
| --- | --- |
| Up / Down | Select a discovered server |
| OK | Connect |
| Left | Return / cancel |
| Left while streaming | Return to server selector |
| F2 on an external keyboard while streaming | Request a diagnostic report (v0.7.24+) |

The dedicated LG **Back** button may be intercepted by webOS and show the
system close-app dialog, so the application uses **Left** as its in-app return
action. F2 is not available on the standard LG remote, so requesting a diagnostic report requires a connected external keyboard.

## Discovery and server selection

SysDVR and Switch Frame Tap are discovered at the same time. If both servers
are available on the same Switch, they appear as separate selectable entries so
you can choose the backend explicitly.

A manual IP supplied through `launch-test.sh` is currently treated as a
**SysDVR** target. Switch Frame Tap is normally found automatically through its
UDP beacon.

## Build

Set the webOS native toolchain path and build:

```bash
WEBOS_TOOLCHAIN_FILE="/path/to/toolchainfile.cmake" \
./scripts/build-webos.sh
```

The generated `.ipk` will be placed under `dist/` when `ares-package` is
available.

## Install

### Homebrew Channel (recommended)

The **[webOS Homebrew Channel](https://github.com/webosbrew/webos-homebrew-channel)**
can install SysDVR WebOS and check for future updates. The project has its
own Homebrew repository, so you do **not** need to wait for approval in the
official webOSbrew catalog.

**One-time migration for existing Homebrew Channel users (v1.1.2 and older):**
Starting with v1.1.3, SysDVR WebOS uses the publisher-specific package ID
`io.github.laurorual.sysdvrwebos.client` instead of `io.github.sysdvrwebos.client`, following the official catalog's
namespace guidance. webOS identifies installed apps by this ID, so Homebrew
Channel treats v1.1.3 as a separate app rather than an in-place update.
Before installing v1.1.3, open Homebrew Channel and uninstall the previous
**SysDVR** entry. Then refresh the repositories and install the new entry
from the custom repository or official catalog. This prevents both app IDs
from remaining installed at the same time. Once v1.1.3 is installed, future
updates work normally without uninstalling it again.

1. Open **Homebrew Channel** on your LG TV.
2. Go to **Settings → Repositories → Add repository**.
3. Enter this repository URL:

   ```text
   https://raw.githubusercontent.com/laurorual/sysdvr-webos/main/repo.json
   ```

4. Confirm **Add repository**, then return to the main app list. Refresh
   the repositories if SysDVR WebOS does not appear immediately.
5. Select **SysDVR WebOS** (shown as **SysDVR** on the TV launcher)
   and choose **Install**.
6. Launch the app, ensure SysDVR TCP Bridge or Switch Frame Tap Network mode
   is running on your Switch, and select the discovered server.

**Updates:** With this repository enabled, Homebrew Channel checks the
[latest GitHub release](https://github.com/laurorual/sysdvr-webos/releases/latest)
through its manifest. Open the app's entry in Homebrew Channel and choose
**Update** when a newer version is offered. The one-time uninstall/reinstall
described above is only required when moving from the old package ID to
v1.1.3; subsequent updates are in-place.

**Official catalog:** An [application submission](https://github.com/webosbrew/apps-repo/pull/259)
is pending review. If SysDVR WebOS eventually becomes available in the
default Homebrew Channel catalog, you can use that listing instead of adding
this custom repository. Enabling both repositories may show duplicate entries.

If Homebrew Channel reports **"Invalid file checksum"**, refresh the
repository list and fully close/reopen Homebrew Channel before retrying.
The v1.1.2 release fixes an earlier packaging issue in which an IPK was
replaced without changing its version; releases are now immutable. If the
error persists with the latest release, please
[open an issue](https://github.com/laurorual/sysdvr-webos/issues) with
the version shown and any available error details.

### Manual installation (webOS Developer Mode / SDK)

Alternatively, download the latest
[ARM IPK](https://github.com/laurorual/sysdvr-webos/releases/latest)
or build it from source, then install from the project checkout:

```bash
./scripts/install-webos.sh tv
```

Replace `tv` with the device name configured in your `ares` device list.
The manual method requires the webOS CLI and a configured development
connection to your TV.

## Run

```bash
./scripts/launch-test.sh tv
```

A manual SysDVR IP can optionally be supplied:

```bash
./scripts/launch-test.sh tv 192.168.1.50
```

Normally this is unnecessary because the app discovers supported servers automatically.

## Diagnostic logs

Use the portable **[SysDVR WebOS Log Collector](tools/log-collector/README.md)**
for **Windows, macOS, and Linux**. It automatically discovers LG TVs on the
network (or accepts a manual IP), prepares portable SSH dependencies, and
downloads the last app-launch log. **Node.js and the webOS SDK are not needed.**

**Python 3.9+ required.** From the repository root:

```bash
python3 tools/log-collector/get_sysdvr_log.py
```

On Windows, run `tools/log-collector/run_windows.bat`; on Linux run
`tools/log-collector/run_linux.sh`; on macOS run
`tools/log-collector/run_mac.command`.

At first use, enable **Key Server** in the TV's **Developer Mode** app if
prompted; enter its six-character passphrase and verify the SSH fingerprint.
The encrypted key is saved locally for reuse. **After a successful download,
the TV name/IP are remembered**, so pressing Enter selects the last used TV
on subsequent runs. Choose S to search again or M to type a new IP.

The log is written as a timestamped `sysdvr-webos_*.log` in the collector
directory. Share only this `.log` file when reporting an issue. **Never share
`log_DATA`**, because it contains SSH credentials. The app maintains one
log file, replaced on each launch, with a capture limit of **60 minutes or
4 MiB**. A new app release is not required to use the collector.

## Release status

**v1.3.0 beta** combines three improvements since v1.2.0:

- The active stream now closes when webOS moves the app to the background. Returning to the app shows the console selector; choose a console to start streaming again.
- Runtime NDL DirectMedia API selection adds support for webOS 4 while retaining the API 2 player for webOS 5+.
- Frame Tap's adaptive pacer samples console-frame age at arrival, preventing its latency target from rising artificially over a session.

The contributor reports testing Back/Home stream cleanup on an LG TV, Frame Tap video/audio on one webOS 4.10 Realtek TV, and the pacer over Wi-Fi at 720p60. Their reported pacer target remained around 17–19 ms for two minutes. These are contributor-reported results, not a claim that every supported firmware and hardware combination has been validated.

**Compatibility notes:** webOS 4 API 1 does not accept presentation timestamps, so the TV displays frames when the pacer submits them. Frame Tap video/audio has been tested on one webOS 4.10 (Realtek k5lp) television; the SysDVR backend has not yet been tested on webOS 4. The API 2 runtime path for webOS 5+ also needs broader physical validation after this refactoring.

The project remains a **beta release**. Frame Tap and its upstream sysmodule are still evolving, and the app has not been independently verified across all supported TVs, firmware versions, and streaming backends. Please share the app log and webOS version when reporting issues.

Homebrew Channel upgrades from v1.1.3 onward remain in-place; the one-time uninstall/reinstall is required only for installations from v1.1.2 or older due to the package-ID migration introduced in v1.1.3.

## Credits

- [exelix11](https://github.com/exelix11) for SysDVR.
- [TomasUribe](https://github.com/TomasUribe) for Switch Frame Tap and its public SFTR protocol/client implementation.
- The webOSbrew community for the native webOS toolchain and Homebrew ecosystem.
- ChatGPT for implementation, review and debugging assistance during the porting work.
