# SysDVR WebOS v1.2.0 beta

## Highlights

- **Smoother Switch Frame Tap video pacing:** frame presentation is scheduled from SFTR v2 console timestamps, with a bounded adaptive latency estimate and queue.
- **Adaptive audio buffering:** SDL audio starts with a small cushion, adapts after underruns, and discards stale incoming PCM to keep latency bounded.
- **Switch controller forwarding (SFTI):** forward the first SDL-recognized game controller to Switch Frame Tap when **Controls from the viewer** is enabled on the console.
- **Local diagnostic reports (SFTG):** request a Switch Frame Tap diagnostic report with F2 on an external keyboard. The report is saved locally on the TV, with an 8 MiB limit; it is not uploaded.
- **TCP keepalive compatibility:** empty Frame Tap keepalive headers are consumed without terminating the stream.

## Requirements and limitations

- Controller forwarding requires Switch Frame Tap v0.7.20 or newer and `viewer_input = 1` / **Controls from the viewer** enabled.
- Diagnostic report capture requires Switch Frame Tap v0.7.24 or newer.
- Only the first SDL-recognized GameController is used. Controller selection and custom button mappings are not included.
- F2 requires an external keyboard; the standard LG remote does not provide an F2 key.
- The SysDVR backend is unchanged.

## Validation status

Host protocol/pacer tests and the webOS ARM cross-build passed in GitHub Actions. **No end-to-end test with a physical Switch and LG TV was performed for this release.** Audio/video synchronization, controller forwarding and the SFTG report round-trip remain to be verified on real hardware.
