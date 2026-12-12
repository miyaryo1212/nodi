# Licences

This repository holds software and hardware, under two licences.

| Part | Licence | Text |
|---|---|---|
| `firmware/`, `host/` (software) | MIT | [LICENSES/MIT.txt](LICENSES/MIT.txt) |
| `.github/` (CI configuration) | MIT | [LICENSES/MIT.txt](LICENSES/MIT.txt) |
| `hardware/`, `case/` (hardware design files and the scripts that generate them) | CERN-OHL-P-2.0 | [LICENSES/CERN-OHL-P-2.0.txt](LICENSES/CERN-OHL-P-2.0.txt) |
| `docs/`, `README.md`, this file | follows the part it describes; where that is unclear, MIT | |

Source files carry an `SPDX-License-Identifier` line. Files that cannot (KiCad files, STL,
gerbers, pictures) are covered by the table above.

Copyright (c) 2026 miyaryo1212

## Notices for the hardware (CERN-OHL-P-2.0)

The licence text is the authority on what you may do and under which conditions; this file does
not restate or summarise them. Read sections 3 (copying, modifying and conveying the source) and
4 (making and conveying products) of [LICENSES/CERN-OHL-P-2.0.txt](LICENSES/CERN-OHL-P-2.0.txt).
Both sections refer to "Notices". For the design in `hardware/` and `case/`, these are the Notices:

    usb-status-lamp: board (hardware/) and case (case/)
    Copyright (c) 2026 miyaryo1212

    This source describes Open Hardware and is licensed under the
    CERN-OHL-P v2.

    You may redistribute and modify this source and make products using
    it under the terms of the CERN-OHL-P v2
    (https://ohwr.org/cern_ohl_p_v2.txt).

    This source is distributed WITHOUT ANY EXPRESS OR IMPLIED WARRANTY,
    INCLUDING OF MERCHANTABILITY, SATISFACTORY QUALITY AND FITNESS FOR A
    PARTICULAR PURPOSE. Please see the CERN-OHL-P v2 for applicable
    conditions.

    Source location: https://github.com/miyaryo1212/usb-status-lamp

The same Notices are in this file only, not repeated inside each KiCad or OpenSCAD file; the
text files among them carry an SPDX line that points here through the table above. If you pass
on the design files or products made from them, pass on these Notices with them (a copy of this
section, or a reference to where it can be read, such as the source location above). If you
modify the design, section 3.3 of the licence says what to add.

## Other notes

- The board uses footprints from the KiCad standard libraries (embedded in
  `hardware/usb-status-lamp.kicad_pcb`). Those libraries are CC BY-SA 4.0 with an exception that
  lets designs using them be licensed freely; the library files themselves are not copied here.
- The licences cover the design. They do not grant any right to USB vendor or product IDs: the
  firmware ships with the pid.codes test PID, which must not be used on devices that are
  distributed or sold (see README, 今後).
- No warranty, as both licence texts say. This design has not been built or tested as hardware.
