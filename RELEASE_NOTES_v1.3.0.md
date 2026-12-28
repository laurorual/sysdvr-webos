# SysDVR WebOS v1.3.0 beta

This beta release includes the three community contributions merged after v1.2.0. It is intended for wider testing, especially across different LG webOS generations.

## Highlights

- **Stop streaming when the app enters the background.** Pressing Home, switching apps, or otherwise backgrounding SysDVR WebOS now closes the active SysDVR or Frame Tap session. This releases the TV decoder and lets the Switch stop streaming. Returning to the app shows the console selector; streaming does not reconnect until a console is selected again.
- **webOS 4 compatibility.** The app detects the available NDL DirectMedia API at runtime and selects the matching player implementation. One IPK now supports webOS 4 and newer. On webOS 4, Frame Tap audio uses PulseAudio on systems where SDL's webOS audio driver is affected by the documented Realtek/libkadaptor crash.
- **More stable Frame Tap latency.** The pacer now measures console-frame age when frames arrive, instead of sampling after its own scheduling delay. This prevents the adaptive latency target from increasing artificially during a session.

## Compatibility and limitations

- Requires an LG TV running **webOS 4 or newer**.
- The webOS 4 API 1 path uses separate NDL video and audio sinks and does not accept presentation timestamps. Frame Tap video is therefore submitted according to the pacer's schedule rather than timestamped by NDL.
- The PR contributor reports successful Frame Tap video/audio playback on one LG 43UM7400PLB running webOS 4.10 (Realtek k5lp). The SysDVR backend has not yet been tested on webOS 4.
- The webOS 5+ API 2 player is retained, but the new runtime-selection/refactoring path still needs broader testing on physical webOS 5+ TVs.
- Frame Tap remains beta and may still exhibit stalls originating in the Switch-side streaming service or local network.
- Existing Frame Tap requirements remain unchanged: controller forwarding requires Switch Frame Tap v0.7.20+ and `viewer_input = 1`; diagnostic reports require v0.7.24+ and F2 on an external keyboard.

## Validation

- The PRs passed the repository's host CI checks, and their author reports successful ARM builds without new client warnings.
- For the background handling change, the contributor reports that Back/Home closes the stream in about 0.2 seconds on an LG TV.
- For the pacer change, the contributor reports a 720p60 Wi-Fi test with the target latency stable around 17–19 ms over two minutes, instead of continuing to climb.
- The webOS 4 test was performed on one TV as described above. This release has not yet been independently validated across all supported webOS generations, devices, and both streaming backends. Please report regressions with the app log and your TV's webOS version.

## Build note

The build fetches a pinned `webos-userland` revision for NDL declarations and a link-time symbol stub. The stub is not bundled as a runtime dependency; the TV firmware provides the NDL library.

**This is a beta release for community testing.** The SysDVR backend remains the more mature streaming path; Switch Frame Tap and its upstream sysmodule are still evolving.
