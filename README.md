# Mic test (`mictest`)

A hardware test for the Goggles N3 (fw `01.00.0900`): sound for the DVR from a USB audio receiver such as the DJI Mic's.
DJI's recorder writes video only; this mod saves the sound as a WAV file beside it and does not touch the video.

- **With the DVR** (setting `with_dvr`, on): while the DVR records and a receiver is plugged into the goggles, its sound
  is recorded and the goggles are kept awake. The file begins where the video begins and is saved next to it as
  `DJI_nnnn.WAV`, or in `/data/tinkerglass/data/mictest/` when the card can't be written.
- **Record mic** (the menu entry): 10 seconds without the DVR; also shows how the last recording with the DVR went.

Put the two together without re-encoding the video:

    ffmpeg -i DJI_0097.MOV -i DJI_0097.WAV -map 0:v -map 1:a -c:v copy -c:a aac -ar 48000 -shortest out.mov

The goggles have one USB port: with a PC connected there is no receiver.

## State

| | |
|---|---|
| Recording from the DJI Mic receiver | validated on one N3, 2026-12-20 (two 10 s takes without gaps) |
| DVR events, the copy to an exFAT card | validated on one N3, 2026-12-20 (two recordings, 17 and 21 s) |
| Alignment | measured there with claps: the sound was 67 to 122 ms early, which `video_late_ms` now makes up for; validated with 0.2.1 (the start of a 312 s recording is within a frame) |
| Staying in sync | The mod compares the video's length with the time it took: "30 fps" videos were taken at 29.97 and play 0.1 % fast (measured with claps over 312 s), so their sound is marked 48048 Hz; those of the analog mod, which corrects their frame times to 59.94 itself after the stop, keep 48000 Hz. The rule picks correctly for five recordings made before it (15 to 312 s); a recording made with it is still to be checked |

## Building

It needs tinkerglass with Goggles N3 support (SDK 1.5), until it is merged the branch of
[tinkerglass#238](https://github.com/tinkerglass-org/tinkerglass/pull/238). With this repository in `mods-external/mictest`:

    ./tg dev pack --dir=mods-external/mictest --platform=zv300

Tests: from a tinkerglass checkout with this mod in `mods-external/mictest` (as a link: with `NODE_PRESERVE_SYMLINKS=1
NODE_PRESERVE_SYMLINKS_MAIN=1`), `tsx --test --test-concurrency=1 mods-external/mictest/test/*.test.ts`.
