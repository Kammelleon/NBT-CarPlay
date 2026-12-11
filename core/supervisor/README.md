<!-- SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 -->
# core/supervisor

The phone launch code in `plugins/carplay/launch/` and `plugins/android-auto/launch/` shares these
`native_service` modules with `apps/supervisor/`. They start programs and handle status, the journal,
log limits, the phone on USB, the decoder handshake and the car's configuration.

## Licence

These modules use PolyForm-Noncommercial-1.0.0 and link only into `native_service`.
GPL programs must not include them. `tools/check/includes.py` enforces this rule.
