# Topper software video qualification

Recorded on 2026-10-26 for the local Windows x64 UCRT64 Release build.
The production topper decoder now uses FFmpeg 8.1.1. Its headers and static
`avcodec`/`avutil` libraries come from the same pinned build as the runtime;
there is no second FFmpeg download or runtime ABI extension. OpenH264 remains
available only in optional comparison tests, with externally supplied headers
and a matching binary. There is no production decoder fallback or selector.

The supported input remains a non-fragmented MP4/MOV containing one H.264
8-bit 4:2:0 track without B frames. Playback remains silent and uses the same
wall clock, looping behavior and integer I420-to-RGB conversion: BT.601 below
720 lines and BT.709 at 720 lines or above. This does not add HEVC topper support.
Runtime decoder qualification is separate from these topper checks.

## Functionality and regressions

Three distinct local 1360 x 768 Baseline clips, containing 540, 301 and 250
frames, matched OpenH264 exactly in every visible I420 plane and converted RGB
byte over three playback cycles. The comparison also passed active reset,
EOF drain, concurrent sessions, retained-frame ownership and close/reopen.
Media is identified by SHA256 below; no game media is included in this repository.

The original eight-frame colored I/P fixture in
[TopperH264Frames.h](../tests/TopperH264Frames.h) provides repeatable coverage
without game files. Required FFmpeg tests check the frozen OpenH264-derived
I420/RGB signatures in [TopperH264Reference.h](../tests/TopperH264Reference.h).
Optional reference tests compare every byte directly. Both passed.

Two failures were reproduced before their fixes and passed afterward:

- A slow VPX texture callback could observe a ring slot while the worker
  overwrote it. Each slot now stays locked throughout conversion or upload.
  The regression delays upload and verifies that the worker reaches slot reuse
  while the uploaded bytes remain unchanged.
- FFmpeg published concealed pictures from incomplete I/P slices that OpenH264
  withheld. Pictures marked `FF_DECODE_ERROR_DECODE_SLICES` are now withheld,
  preserving the last displayed picture. Other accepted output remains eligible.
  The comparison covers missing parameter sets, truncated initial and predicted
  slices, and a damaged predicted slice. Decode results, output readiness and
  visible bytes match; the next complete keyframe matches both before and after
  reset. These checks do not claim identical handling of every malformed stream.

The real `TopperVideoSession` worker also passed repeated playback, source
replacement, stop/restart and texture cleanup using fake VPX callbacks. Required
tests check successful resets, complete-loop frames and zero decode/flush errors.
An actual VPX host session was not run; renderer presentation, cabinet output
and gameplay remain separate validation work.

## Balanced performance comparison

Each clip ran in four pairs, with a separate process for each decoder and
alternating execution order. Each process completed three full playbacks with
equal frame counts. Input
reading, demuxing, access-unit preparation, test-buffer allocation and pixel
comparison were outside the measured loop. The decoder's necessary input copy
and the unchanged RGB conversion were included. Executable, reference decoder
and media hashes were checked before and after the quiet sequential runs.

| Clip SHA256 prefix | Frames per playback | FFmpeg / OpenH264 median decode + conversion time | Approximate open + first picture, FFmpeg / OpenH264 |
|---|---:|---:|---:|
| `9713e7e0d9d67a62` | 540 | 0.8332 | 9.5 / 10.5 ms |
| `9530119c74964bbc` | 301 | 0.7966 | 11.7 / 14.4 ms |
| `554f29848a6b6c71` | 250 | 0.8049 | 11.7 / 16.2 ms |

The inclusive first-picture estimates sum the separately recorded median open
and first-picture times. Opening alone increased from 1.2-1.3 ms with OpenH264
to 2.5-2.6 ms with FFmpeg; the first decoded/converted picture still arrived
sooner. Total decode plus conversion took about 17-20% less elapsed time.
These are Windows measurements of the decoder pipeline, not VPX FPS results
or Linux/macOS performance qualification. The tiny synthetic fixture is a
functional regression, not the performance decision.

Raw comparison, failure-before-fix and performance reports are retained in the
private `software-topper-qualification-20261026` evidence set. Full media hashes
are also listed in the runtime qualification record linked above.

## Reproducing the focused tests

First stage dependencies using the platform recipe in [README.md](../README.md).
These commands use a shell such as MSYS2 UCRT64 on Windows:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --target kiki_topper_decoder_test kiki_topper_playback_required_test kiki_topper_video_test
ctest --test-dir build -R '^kiki_topper_(decoder|playback|frame_lifetime|video|ffmpeg_staging)$' --output-on-failure --no-tests=error
```

The required targets do not compile or load OpenH264. To compare against a
developer-supplied reference, set `OPENH264_BINARY_DIR` to its binary directory
and `OPENH264_HEADER_ROOT` to the parent containing `openh264/wels/codec_api.h`:

```sh
cmake -S . -B build/reference -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
  -DKIKI_TOPPER_OPENH264_DIRECTORY="$OPENH264_BINARY_DIR" \
  -DKIKI_TOPPER_OPENH264_INCLUDE_DIR="$OPENH264_HEADER_ROOT"
cmake --build build/reference --target kiki_topper_decoder_parity_test kiki_topper_playback_test
ctest --test-dir build/reference -R '^kiki_topper_reference_' --output-on-failure --no-tests=error
```

The optional parity executable accepts the reference directory and a local
supported MP4 as positional arguments. Its `--measure reference|ffmpeg`
mode accepts the same two arguments followed by a playback count. Compare
functionality first, then alternate equal-work timing runs without other builds
or tests running. Missing reference headers fail configuration; a missing or
unloadable reference binary fails the comparison rather than skipping it.

The final Windows dependency staging used clean runtime commit
`8f574268ef7df5b29d9dd6151fa7ebf539ac9efb`. With both reference settings empty,
the production build and all 29 CTest tests passed; all 19 Python packaging and
provenance tests passed. After enabling the external reference, all three
parity/damage/playback tests passed with the final FFmpeg default, moved reference
sources and descriptive conversion names. The production symbol check found no
`Wels` or `OpenH264Decoder` symbols, and the verified package excludes Cisco
binaries and separate `avcodec`/`avutil` DLLs.
