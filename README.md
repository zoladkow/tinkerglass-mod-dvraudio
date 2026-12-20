# DVR Audio (`zoladkow_dvraudio`)

Sound for the DVR of DJI goggles, from a USB audio receiver such as the DJI Mic's. DJI's recorder writes video only;
this mod saves the sound as a WAV file next to each video, beginning where the video begins and playing at its speed.
The video itself is not changed.

- **With the DVR** (setting `with_dvr`, on): while the DVR records and a receiver is plugged into the goggles, its sound
  is recorded and the goggles are kept awake. It is saved next to the video as `DJI_nnnn.WAV`, or kept on the goggles
  (`/data/tinkerglass/data/zoladkow_dvraudio/`) when the card can't take it.
- **DVR Audio** (the menu entry): tests the microphone (10 seconds, with its level), and tells how the last recording
  with the DVR went. The test is saved in `DVRAUDIO/` on the card.

The goggles have one USB port: with a PC connected there is no receiver.

## Putting sound and video together

On a PC, without re-encoding the video:

    ffmpeg -i DJI_0105.MOV -i DJI_0105.WAV -map 0:v -map 1:a -c:v copy -c:a aac -ar 48000 -shortest DJI_0105-sound.mov

`-ar 48000` matters: the WAV's own sample rate is what keeps it in step with the video (below), and is rarely exactly
48000.

## How it stays in sync

- **Start.** DJI says "recording" up to 1.9 s before the video's first picture, so the beginning is taken from the
  DVR's own time, which DJI tells every half second. A picture reaches the video later than its sound: 95 ms with an O4
  air unit, 65 ms with the analog mod (`contract.json`, `sync`). Which of the two it is, the analog mod's status says.
- **Speed.** The WAV's sample rate is set so it lasts exactly as long as the video. Two things differ from 48 kHz:
  - the video: DJI writes 29.97 fps O4 recordings as 30 fps, which then play 0.1 % fast. The video's length against
    the time it took tells by how much; this also covers recordings that change frame rate partway (O4's low-power
    state, while disarmed, sends 30 fps; armed, 60, and true 60) and those the analog mod retimes after the stop. A
    video ends a little after the stop: 40 ms for O4, 90 ms for analog. Under 30 seconds the length can't tell the
    speed well enough, and the sound keeps the receiver's.
  - the receiver's clock, 100 ppm fast against the goggles' on the one tested: measured from the sound itself
    over at least 2 minutes without a gap.
- A recording DJI splits into several files gets one WAV, named after the first.
- The WAV's header is kept up to date while recording: after a power cut the file plays, and the next recording saves
  it as `DVRAUDIO/dvr-recovered-<date>.WAV` on the card. One cut off in its first 10 seconds begins 2 s before the video.

## State

| | |
|---|---|
| Goggles N3 (fw `01.00.0900`), DJI Mic receiver (2ca3:4011), exFAT card | 0.2.3 (as `mictest`), on one N3, 2026-12-20: three recordings with sound of 1 to 8 min, analog and O4, without a gap; keep-awake with the goggles lying still for over a minute |
| 0.3.0 | on the same N3, 2026-12-20: four recordings (analog 4 min, O4 at 60 fps 4 min, two short), the microphone test on the card; the receiver's clock measured +101 ppm in both long ones, as before |
| Sync, O4 | 60 fps, 4 min, 12 claps: within a frame at both ends, no drift. 30 fps, 8 min (0.2.3): 30 ms by the end, which the receiver's clock now makes up for |
| Sync, analog | 4 and 5 min, 14 claps: start within a frame (65 ms); the picture got 40 to 55 ms ahead by the end, which the 90 ms extra length in 0.3.1 makes up for: **to be checked** |
| Not tested | 0.3.1 on the goggles; an O4 flight; recordings over 8 minutes; split recordings; a power cut; a full card; FAT32 cards; other receivers; the Goggles 3 |

## Goggles 3 and tinkerglass versions

The code doesn't ask which goggles it runs on: what differs between models and tinkerglass versions is in
[`platform.h`](platform.h), marked "tinkerglass #238", and values are in [`contract.json`](contract.json), the same for
every model. Built against tinkerglass `main` (Goggles 3) it compiles; `mod.json` lists only the Goggles N3 (`zv300`)
until it has been tried on a Goggles 3, where it's unknown whether the USB port takes a receiver.

## Other recorders

The sound recorder (`rec/record.c`) knows nothing of DJI. A source tells it when a video starts and stops and,
optionally, the video's own time, in the messages of [`rec/event.h`](rec/event.h); DJI's DVR is one source
([`ui/hook.c`](ui/hook.c)). Another mod's recorder could be another: start this mod's program as `rec dvr` and send
the same messages on its stdin. Not done yet, and to do first: a message that names the video file, for recorders
that don't write to DCIM, and one shared receiver for two recordings at once. Until a second source uses it this is not
a stable interface.

## Building

The Goggles N3 build needs tinkerglass with Goggles N3 support: until it is merged, the branch of
[tinkerglass#238](https://github.com/tinkerglass-org/tinkerglass/pull/238). With this repository in
`mods-external/dvraudio`:

    ./tg dev pack --dir=mods-external/dvraudio --platform=zv300

Tests (26): from a tinkerglass checkout with this mod in `mods-external/dvraudio` (as a link: with
`NODE_PRESERVE_SYMLINKS=1 NODE_PRESERVE_SYMLINKS_MAIN=1`),
`tsx --test --test-concurrency=1 mods-external/dvraudio/test/*.test.ts`.

This mod was called `mictest` up to 0.2.3; it conflicts with it, so remove that one first.
