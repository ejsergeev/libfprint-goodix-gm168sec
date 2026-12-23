# gm168-matchd — vendor-engine matching for the GM168SEC driver

The `goodixgm168sigfm` driver can hand matching to the sensor vendor's own engine
(`GoodixEngineAdapter.dll`, algorithm `Milan_v_3.02.00.20`), the one Windows Hello uses on
this sensor. The engine runs out of process, under Wine, in a sandboxed service; libfprint
only talks to it over a root-only Unix socket.

**The DLL is not in this repository and must not be redistributed.** Copy it from your own
Windows installation of the sensor driver:
`C:\Windows\System32\DriverStore\FileRepository\wbdiusb.inf_amd64_*\GoodixEngineAdapter.dll`.
Only the exact build named above is accepted; every call layout was recovered from it.

## Install

    sudo apt install wine64 gcc-mingw-w64-x86-64 make gcc
    make
    sudo make install
    sudo make install-dll DLL=/mnt/c/Windows/System32/DriverStore/FileRepository/wbdiusb.inf_amd64_<id>/GoodixEngineAdapter.dll
    sudo make enable          # first start creates a Wine prefix in /var/lib/gm168-matchd
    sudo systemctl restart fprintd

Then enrol again (`fprintd-enroll`): while `/run/gm168-matchd.sock` exists, enrolment uses the
engine and stores a `GXDL` template. A `GXDL` print can only be verified with the matcher
running — if it is down, verification fails with an error instead of falling back. Prints
enrolled earlier with SIGFM keep working through SIGFM. `FP_GM168_MATCHD=0` in fprintd's
environment turns the engine off for new enrolments.

## Native engine (no Wine)

The relay can also drive a **native** engine that speaks the same stdio protocol,
with no Wine and no vendor DLL. Pass `--native` and point `--engine` at the binary:

    gm168-matchd --native --socket /run/gm168-matchd.sock --engine /path/to/engine

In native mode the engine is executed directly (no `--dll` is read). This is how the
open clean-room matcher [`gm168sec-open-matcher`](https://github.com/ejsergeev/gm168sec-open-matcher)
is used as the engine. Everything below describes the vendor-engine (Wine) path.

## What it does, and where that comes from

Behaviour mirrors what the Windows driver does with the same engine (constants read from its
binaries, call shapes from its own call sites):

| | value | source |
|---|---|---|
| frame | 80 x 64, 16-bit, row-major; dark reference from the driver | sensor / driver |
| samples per template | 12 | `SamplesNumPerTemplate` default |
| poor image | quality < 25 or coverage < 65, judged only when a frame does not match | `MinImageQuality`, `MinImageCoverage` |
| enrolment duplicate | new sample overlaps the enrolled ones by more than 85 % → dropped, user asked to move | `MaxOverlayRatio` (which of the engine's two overlap figures Windows compares is an assumption; either one above 85 is refused here) |
| accept | the engine's own decision (`identifyImage` returns a candidate index) | engine |
| learning | `templateStudy` after every match; the updated template is saved | engine caller |

Replaying a capture taken on Windows reproduces the Windows scores exactly (13 of 13). On
three recorded Linux sessions (fresh 12-sample template each, learning on): 67 of 71 genuine
touches accepted, 0 of 69 impostor touches. Recorded sessions cannot be asked to move the
finger, so they understate what a live, overlap-guided enrolment gives.

Learned templates live in `/var/lib/fprint/goodix-gm168-gxdl-<sha>.bin`, keyed by the
enrolled print. Deleting a print in fprintd does not remove its file; delete it by hand.

## Protocol

Little endian. Request `u32 op, u32 len, payload`; reply `i32 status, u32 len, payload`.
A raw frame is 10240 bytes.

| op | request payload | reply payload |
|---|---|---|
| 1 INIT | dark frame | engine version string |
| 2 QUALITY | frame | `u8 quality, coverage, usable, 0` |
| 3 ENROLL_BEGIN | — | `u8 target, 0, 0, 0` |
| 4 ENROLL_ADD | frame, `u8 force, 0, 0, 0` | `u8 quality, coverage, count, target, overlap_a, overlap_b, 0, 0` |
| 5 ENROLL_FINISH | — | packed template |
| 6 IDENTIFY | frame, `u8 learn, 0, 0, 0`, `u32 n`, n × (`u32 len`, packed template) | `i32 index, i32 score, u8 quality, coverage, usable, updated` then, if updated, `u32 len`, packed template |

Status: 0 ok, 1 bad request, 2 not initialised, 3 engine error, 4 poor image, 5 bad template,
6 duplicate, 7 engine restarted (send INIT again; an enrolment in progress is lost).

The engine's preprocessor keeps state across frames and copies the dark frame at start, so
the relay restarts the engine process when INIT arrives with a different dark frame.

## Testing without the sensor

`replay-test.py` replays a recorded session (raw frames dumped with
`FP_GM168_SIGFM_DUMP_DIR`) through the engine or a running daemon:

    WINEDEBUG=-all ./replay-test.py wine64 ./gm168-matchd-engine.exe Z:/path/GoodixEngineAdapter.dll -- \
        dark.bin session/enroll session/genuine session/impostor
