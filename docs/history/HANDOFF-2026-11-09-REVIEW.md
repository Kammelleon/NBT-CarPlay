# Handoff 9.11.2026: Review (resolution, reliability, map in the cluster)

**Status:** Everything is built and stored, **nothing is installed or tested in the car**. The SSH connection to the car
was gone. Access, VM and rules are in the memory notes (`nbt-vm-and-vehicle-access`, `pending-car-tests-…`).

## What is stored

| File | Content |
|---|---|
| `build/aa-entry-20261106/staged-20261109/libNbtAndroidAuto.so` | Plugin: at most one jump command per second, logs "ms since the last focus change" |
| `build/aa-entry-20261106/staged-20261109/native_service` | Failed-attempt counter is reset after a session ≥ 60 s |
| `build/aa-entry-20261106/staged-20261109/decode_runner` | Switch `NBT_DEC_HW=1` for hardware decoding (default stays software) |
| `build/aa-entry-20261106/center-test/nbt_cluster_bench` | Measurement run `--bench`: bitmap speed to the cluster |
| `scripts/car-review-collect.sh` | Collect logs and snapshots, read only |
| `scripts/car-hwdec-ram-test.sh` | RAM test of hardware decoding (`sh -s 1` on, `sh -s 0` off) |

The sources for these are already changed: `aa_entry_plugin.cpp`, `nbt_native_service.c`, `nbt_decode_runner.c`,
`nbt_cluster.cpp`.

## Order in the car

The user logs in via SSH. Car parked, no route active.

1. **Read logs:** send `car-review-collect.sh` through `nbt_request.py` (`"tr -d '\015' | sh"`, `--input-file`,
   `--output-file`).
   - In the plugin log, search for `focus event`, `verify: no hold state focused` and `hold skipped`.
   - Question: Did the evasion command 54 help? Was a command ignored that came shortly after a focus change?
   - Read the snapshots under `snapshots/` (media sound gone, "connected but no picture").
2. **Cluster measurement run:** upload `nbt_cluster_bench` to `/fs/ram3/nbt-center-test`, then
   `LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib ./nbt_cluster_bench --bench` (about 1 minute, `[bench]` lines).
   - Shows: bytes per second on the control channel (tx 0), whether the cluster accepts images on the fast channel (tx 1), and
     whether the areas 0x21/0x1F (221×158) accept bitmaps at all.
   - Decision: only with several images per second is the rebuild for a map worthwhile (own AA video stream for the
     cluster, second decoder). Otherwise clearly decline to the user. Expectation from the drive capture: 1 image every 1–4 s.
3. **Install fixes:** copy the plugin to `build/aa-entry-20261106/NbtAndroidAuto/`, `native_service` and
   `decode_runner` to `build/aa-entry-20261106/`, then `scripts/Update-NbtAaPackage.ps1`. Active after an
   iDrive restart. Then rebuild the installer: `installer/make_payload.py`, `installer/build_windows.ps1`.
4. **Hardware decoding only with the user's OK:** `decode_runner` to `/fs/ram3/nbt-center-test`, then
   `car-hwdec-ram-test.sh` with `sh -s 1`, phone connected.
   - Check: picture present, smoother, `decoder-N.log` ("Video decoded fps").
   - Back: `sh -s 0` or NBT restart. Risk: in the worst case the NBT restarts once.
   - On success add `NBT_DEC_HW=1` to the start line of `scripts/nbt-aa-boot.sh`.

## Findings

- **Resolution:** 800×480 is a hardware limit of the internal video line. 16:9 is already pixel-exact.
- **Decoding:** So far software (`-wd 0`, about 23 frames/s, 27 % CPU). `-wd 1` is untested.
- **Jump command:** Suspicion, not proven: a command in the middle of the iDrive page animation is ignored,
  and then all further ones. In the log of 9.11. the first ignored command was a double at an interval of 50 ms.
- **MOST:** Transfer type 0 = control channel, 1 = asynchronous channel. BMW's own sign (305×44) takes 0.4–1.1 s.
- **Latency risk, not changed:** The video queue may grow to 3 MB. If the decoder falls behind, several seconds of
  delay are possible.

## Still open

Media sound (snapshot needed), lanes from the real phone, speed-limit source (paused), clean installer test,
code signature for the `.exe`.
