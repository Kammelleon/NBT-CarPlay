<!-- SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 -->
# core/knob

Shared knob declarations for the program in `apps/knob/` and its CarPlay part in `plugins/carplay/knob/`.
The definitions live in `apps/knob/` and `plugins/carplay/knob/`, with `log_stamp.cpp` alongside its header here.

Build and run the host tests from the repository root using the commands in their header comments.

```sh
g++ -std=c++11 -Wall -I. core/knob/test_kombi_list_host.cpp -o /tmp/tk && /tmp/tk
g++ -Wall -Wextra -I. -o test_log_stamp_host core/knob/test_log_stamp_host.cpp core/knob/log_stamp.cpp &&
./test_log_stamp_host
```

## Licence

The files are PolyForm-Noncommercial-1.0.0 except for `kombi_list.hpp`, `log_stamp.hpp`, `log_stamp.cpp` and
their host tests, which are GPL-3.0-only. See `NOTICE.md`.
Of the shipped programs, only `nbt_knob` links these files.
`tools/check/check_rules.py` rejects includes from `core/knob/` in GPL-3.0-only programs.
