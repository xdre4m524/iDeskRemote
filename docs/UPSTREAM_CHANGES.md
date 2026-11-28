# Changes to the vendored iPhoneMirror sources

`upstream/` is a copy of [RayrenSX/iPhoneMirror](https://github.com/RayrenSX/iPhoneMirror) at
commit `6ad13174` (GPL-3.0-only). iDeskRemote builds `iPhoneMirror.Core.dll` and the USB
configuration helper from it and runs its Python HID bridge. The copy is unmodified except for
the changes below, each marked with an "iDeskRemote change" comment in the source.

| File | Date | Change |
|---|---|---|
| `src/Core/src/Media/H264.h`, `H264.cpp` | 2026-11-28 | Added `h264::sps_without_reordering`, which rewrites an H.264 SPS to declare `max_num_reorder_frames = 0`. |
| `src/Core/src/Media/MediaFoundationDecoder.cpp` | 2026-11-28 | H.264 parameter sets are passed to the decoder through `sps_without_reordering`. `IDESK_H264_KEEP_SPS=1` restores the original SPS. |
| `src/Core/src/Media/MediaFoundationDecoder.cpp` | 2026-11-28 | `IDESK_IMMEDIATE_READBACK=1` makes the decoder read each frame back from the GPU as soon as it is decoded instead of pipelining the readback by one frame. The app sets it from its "low-latency video" setting. |

The Python bridge (`upstream/tools/`) is not modified. iDeskRemote's adjustments to it live in
`bridge/idesk_bridge.py`, which wraps the upstream entry point at run time: it switches off the
bridge's clipboard polling, reports the phone's interface orientation to the app, and logs touch
latency statistics.
