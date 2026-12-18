# Known issues

- LG's dedicated Back button can be intercepted by webOS before SDL receives it. Use **Left** inside the app.
- Switch Frame Tap is still evolving. Intermittent stalls and connection drops have also been reproduced with its official PC client; the webOS client reconnects automatically but cannot repair a stalled upstream sender.
- Frame Tap controller forwarding requires Switch Frame Tap v0.7.20+ and **Controls from the viewer** (`viewer_input = 1`) enabled on the console. Only the first SDL-recognized GameController is used; controller selection and configurable button mappings are not implemented.
- Frame Tap diagnostic reports require Switch Frame Tap v0.7.24+. The current trigger is F2 on an external keyboard; the standard LG remote has no F2 action.
- Frame Tap crop flags are accepted for forward compatibility. The webOS client does not send SFTC and relies on the Switch to perform picture cropping/scaling.
- Console-timestamp video pacing and adaptive audio buffering passed host tests, but their audio/video synchronization has not yet been checked end-to-end on a physical Switch and LG TV.
- Switch Frame Tap 1080p decoding is implemented but still needs broader real-hardware testing with dock-capable consoles.
- Some LG firmware logs harmless NDL/GStreamer warnings such as unsupported OMX properties or failed real-time scheduler requests.
