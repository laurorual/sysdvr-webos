# Architecture

`sysdvr-webos` keeps one webOS UI/session layer and selects one of two streaming backends per discovered entry.

## Discovery

- SysDVR: UDP 19999 (`SysDVR|...`)
- Switch Frame Tap: UDP 9951 (`SFTAP1 ...`)

The source IP of each datagram is treated as authoritative. The session registry keeps the backend identity as part of the device key, so SysDVR and Frame Tap running on the same Switch can coexist as two selector entries.

## SysDVR path

```text
TCP 9911 video ─┐
                 ├─ SysDVR protocol parser ─ NDL DirectMedia shared timeline
TCP 9922 audio ─┘
```

Both streams use SysDVR timestamps and feed the same DirectMedia player.

## Switch Frame Tap path

```text
TCP 9950 / SFTR v2
   ├─ H.264 video ─ console-age timeline ─ bounded pacer ─ NDL DirectMedia
   ├─ PCM 48 kHz stereo ─ adaptive, bounded SDL audio queue
   ├─ status packets ─ waiting-screen status text
   ├─ viewer-input capability ─ SDL GameController poll ─ SFTI over TCP
   └─ SFTG report chunks ─ validation ─ local report file
```

### Video and audio timing

For each video frame, the client reconstructs its presentation time from the packet arrival time and SFTR v2 `console_age_us`. A dedicated pacer schedules NDL submission against a rolling 95th-percentile latency estimate, bounded to a 10–120 ms target with a 40 ms startup target. Original console presentation timestamps are retained for NDL PTS. The frame queue is bounded by 32 frames and 24 MiB.

Audio remains on SDL's PCM queue. Playback begins with a 40 ms cushion; the cushion adapts after underruns and recovers after stable playback, with a 160 ms hard queue ceiling. Stale incoming PCM is discarded rather than flushing audio that is already queued. The audio buffer resets after long stalls and console source restarts.

### Controller input and diagnostic reports

SFTI controller polling stays on the SDL/UI thread. The console's viewer-input capability is read from video/status headers; normal PCM packets do not alter that state. SFTI, SFTK keyframe requests and SFTG report requests share a TCP send mutex so their bytes cannot interleave.

SFTG report chunks are validated separately from PCM audio and are never sent to the audio device. Reports are stored under SDL's app preference-data directory, with an 8 MiB total limit. The current report trigger is F2 on an external keyboard; there is no remote-friendly LG remote shortcut yet. The client does not upload report files.

The backend continues to request fresh keyframes with `SFTK` after discontinuities, waits for an IDR before resuming dependent P-frames, and recreates the NDL decoder when the encoded resolution changes. It does not opt into SFTC client-side cropping; the Switch performs picture cropping/scaling.

## Reconnect policy

Transport failures return to the common preferred-console reconnect state. Frame Tap TCP connection attempts use a bounded timeout, preventing a dead sender from blocking the UI for the operating system's full TCP connect timeout.

## Logging

The app uses a single launch log. Frame Tap adds slow-payload timing, receive-queue depth and TCP state/RTT metrics where the platform exposes them, plus pacing/audio counters and the local path of any completed or partial SFTG report.
