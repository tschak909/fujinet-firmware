# pico/osic1p

FujiNet for the OSI Challenger 1P and Superboard II: an RP2354B card on the 600 board's 40-pin J1,
in place of the Model 610 accessory board, that serves 24K of RAM, the 610's mini-floppy interface
with FujiNet slots as its drives, and a FujiBus pipe, and relays them over USB CDC to an ESP32-S3.

## How it fits

The ESP32-S3 side is `BUILD_RS232` with USB host transport, and C1P disks mount as `OSIDisk`
(`.65d`, [lib/media/disk/](../../lib/media/disk/)). The card answers:

- $2000-$7FFF, three 8K blocks of RAM in the RP's SRAM;
- $C000-$C003 and $C010-$C011, the 610's 6820 PIA and 6850 ACIA, playing `.65d` tracks at the
  drive's bit rate; drives A and B are slots 1 and 2, so the ROM's D boots slot 1;
- $C200-$C203, the FujiBus pipe (`pico/common/include/fuji_pipe.h`) for programs and CONFIG, whose
  CONTROL also takes the card's settings.

Each RAM block and the floppy turn on or off from CONFIG (kept in the RP's flash), and a DIP switch
forces RAM or the floppy off, for a machine with a real 610. J1 carries no RESET, so the card takes
the CPU's fetch of its reset vector for one. A C1P switched back on asks the ESP32 for CONFIG in
slot 1 again.

## Build

```sh
./build.sh                          # 6502 clients and their boot disks -> build/client (cc65)
./build-cart.sh [--baked]           # RP2354B firmware -> build/fw-*/fujiosic1p.uf2
make -C firmware/host_test          # host tests
tools/fetch-disks.sh                # OS-65D, PICO-DOS, CP/M-65, the floppy test -> build/disks
emu/apply.sh ~/Workspace/mame-osi   # graft the card into MAME as c1pfn, then:
                                    #   make SUBTARGET=osi SOURCES=src/mame/osi/osi.cpp
./run.sh os65d33 [--async] [--native] [--trace] [--set KEY=VALUE]
./run.sh os65d33 --show             # the same in a MAME window at real speed, left open
./run.sh boot client:fnhello.65d disk:os65d33.65d   # a window with these in slots 1, 2...
```

`run.sh` talks to a fujinet-pc on `$FUJINET_TCP` (default `127.0.0.1:1960`) and drives
`emu/scenarios/<name>.steps` with `emu/c1ptext.lua`. `client:` names come from `build/client`,
`disk:` from `build/disks`. `--native` boots osiemu, with its own 610, on `tools/mk65d.py os5`
copies of the same images; it needs an osiemu that reads `OSIEMU_SCRIPT`, which upstream lacks.

## Notes

- core1 decodes in Phi1 and drives as Phi2 rises, calling nothing; the '245's output enable and DD
  are gated by Phi2 and R/W in hardware, so the bus is let go at Phi2's fall whatever core1 does.
- Read timing is checked only by `test_timing` against datasheet numbers: the stock 0.98 MHz 6502
  and a 6502A at 1.97 MHz are met in the worst case.
- A revolution is 200 ms. The index stays off until the track under the head is in the RP, so a
  slow fetch only lengthens a wait the ROM and OS-65D make anyway.
- A `.65d` packs its sectors with no gaps, so a sector rewrite lands on the sector it replaces
  rather than where the time says; a new sector goes where the head is, as on a disk.
- The pin map is FujiNet-C1P Rev0's (fujinet-hardware `OSI-Challenger-1P/FujiNet-C1P-Rev0`).
