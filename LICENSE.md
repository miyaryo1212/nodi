# Licences

This repository holds software and hardware, under two licences.

| Part | Licence | Text |
|---|---|---|
| `firmware/`, `host/` (software) | MIT | [LICENSES/MIT.txt](LICENSES/MIT.txt) |
| `hardware/`, `case/` (hardware design files and the scripts that generate them) | CERN-OHL-P-2.0 | [LICENSES/CERN-OHL-P-2.0.txt](LICENSES/CERN-OHL-P-2.0.txt) |
| `docs/`, `README.md` | follows the part it describes; where that is unclear, MIT | |

Source files carry an `SPDX-License-Identifier` line. Files that cannot (KiCad files, STL,
gerbers, pictures) are covered by the table above.

Copyright (c) 2026 miyaryo1212

## Notes

- The board uses footprints from the KiCad standard libraries (embedded in
  `hardware/usb-status-lamp.kicad_pcb`). Those libraries are CC BY-SA 4.0 with an exception that
  lets designs using them be licensed freely; the library files themselves are not copied here.
- The licences cover the design. They do not grant any right to USB vendor or product IDs: the
  firmware ships with the pid.codes test PID, which must not be used on devices that are
  distributed or sold (see README, 今後).
- CERN-OHL-P asks that you keep the notices, and, if you distribute products, tell recipients
  where the design files can be found. It comes with no warranty; this design has not been
  built or tested as hardware yet.
