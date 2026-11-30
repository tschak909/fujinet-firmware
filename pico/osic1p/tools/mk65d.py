#!/usr/bin/env python3
"""mk65d.py -- OSI 5.25" disk images for the Challenger 1P card.

A .65d holds 40 tracks of 2304 bytes: the bytes the 610's ACIA reads, one after
another from the index, with no gaps or timing. The card plays byte n of a track
in frame slot n, LEAD_BITS after the index hole ends.

    mk65d.py boot BOOT.BIN PROGRAM.BIN OUT [--load ADDR] [--entry ADDR] [--needs-ram]
             [--tracks N]
        A boot disk: track 0 is BOOT.BIN (boot.s, at $0E00) with its "FN65" block
        filled in, and PROGRAM.BIN follows from track 1 as one OS-65D sector of up to
        8 pages a track. Without --tracks it is as short as the program allows.
    mk65d.py pattern OUT [--tracks N] [--salt N]
        Each track an OS-65D header and one 8-page sector whose byte n is
        (track * 7 + n + salt) & 255: a disk the floppy test can check.
    mk65d.py os5 IN.65d OUT.os5
        osiemu's bitstream image of the same disk, frames placed where the card
        plays them, for booting the disk in osiemu.
    mk65d.py from-os5 IN.os5 OUT.65d
        The frames of each track of an osiemu image, packed from byte 0.
"""
import argparse
import sys

TRACK = 2304
TRACKS = 40
FRAME_BITS = 11       # start, 8 data, even parity, stop
REV_BITS = 25000      # 125 kbit/s for 200 ms
HOLE_BITS = 687       # osiemu's 5.5 ms index hole
LEAD_BITS = 22        # the card's 176 us from the end of the hole to slot 0
SLOTS = (REV_BITS - HOLE_BITS - LEAD_BITS) // FRAME_BITS  # 2208 frames before the next hole
BOOT_AT = 0x0E00
PAGE = 256
SECTOR_PAGES = 8
OS5_MAGIC = b"OSIDISKBITSTREAM"
OS5_TRACK = 0x0D00
OS5_HEADER = 256


def number(text):
    return int(text, 0)


def bcd(value):
    return (value // 10) << 4 | value % 10


def sector_track(track, data):
    """An OS-65D track: header, then sector 1 holding data (whole pages)."""
    pages = len(data) // PAGE
    body = bytes([0x43, 0x57, bcd(track), 0x58, 0x76, 0x01, pages]) + data + b"\x47\x53"
    return body + bytes(TRACK - len(body))


def boot(args):
    loader = bytearray(open(args.boot, "rb").read())
    program = open(args.program, "rb").read()
    info = loader.find(b"FN65")
    if info < 0:
        sys.exit("mk65d: the loader has no FN65 block")
    pages = (len(program) + PAGE - 1) // PAGE
    if pages > 255 or args.load + pages * PAGE > 0x10000:
        sys.exit("mk65d: the program doesn't fit at %04X" % args.load)
    pos = info + 4
    loader[pos:pos + 2] = args.load.to_bytes(2, "little")
    loader[pos + 2:pos + 4] = (args.entry if args.entry is not None else args.load).to_bytes(2, "little")
    loader[pos + 4] = pages
    loader[pos + 5] = 1 if args.needs_ram else 0
    boot_pages = (len(loader) + PAGE - 1) // PAGE
    track0 = bytes([BOOT_AT >> 8, BOOT_AT & 0xFF, boot_pages]) + bytes(loader)
    image = track0 + bytes(TRACK - len(track0))
    program += bytes(pages * PAGE - len(program))
    chunk = SECTOR_PAGES * PAGE
    for track, start in enumerate(range(0, len(program), chunk), start=1):
        image += sector_track(track, program[start:start + chunk])
    tracks = len(image) // TRACK
    if args.tracks:
        if args.tracks < tracks:
            sys.exit("mk65d: the program needs %d tracks" % tracks)
        for track in range(tracks, args.tracks):
            image += sector_track(track, bytes(chunk))
        tracks = args.tracks
    open(args.out, "wb").write(image)
    print("mk65d: %s: %d tracks, %d program pages at %04X" % (args.out, tracks, pages, args.load))


def pattern(args):
    image = b""
    for track in range(args.tracks):
        data = bytes((track * 7 + idx + args.salt) & 0xFF for idx in range(SECTOR_PAGES * PAGE))
        image += sector_track(track, data)
    open(args.out, "wb").write(image)
    print("mk65d: %s: %d pattern tracks" % (args.out, args.tracks))


def put_bit(track_bits, pos, value):
    byte_pos, bit_pos = divmod(pos, 8)
    mask = 0x80 >> bit_pos
    if value:
        track_bits[byte_pos] |= mask
    else:
        track_bits[byte_pos] &= ~mask


def get_bit(track_bits, pos):
    byte_pos, bit_pos = divmod(pos, 8)
    return (track_bits[byte_pos] >> (7 - bit_pos)) & 1


def frame_bits(value):
    data = [(value >> idx) & 1 for idx in range(8)]
    return [0] + data + [sum(data) & 1, 1]


def to_os5(args):
    image = open(args.image, "rb").read()
    if len(image) % TRACK:
        sys.exit("mk65d: %s is not whole 2304-byte tracks" % args.image)
    tracks = len(image) // TRACK
    out = bytearray(OS5_MAGIC + bytes([1, 0, 1]))
    out += b"\xFF" * (OS5_HEADER - len(out))
    for track in range(tracks):
        track_bits = bytearray(b"\xFF" * OS5_TRACK)
        data = image[track * TRACK:track * TRACK + SLOTS]
        if any(image[track * TRACK + SLOTS:(track + 1) * TRACK]):
            print("mk65d: track %d has data past slot %d, never played" % (track, SLOTS))
        for slot, value in enumerate(data):
            start = HOLE_BITS + LEAD_BITS + slot * FRAME_BITS
            for offset, bit in enumerate(frame_bits(value)):
                put_bit(track_bits, start + offset, bit)
        out += track_bits
    open(args.out, "wb").write(out)
    print("mk65d: %s: %d tracks" % (args.out, tracks))


def decode_track(track_bits):
    frames = bytearray()
    pos = 0
    while pos + FRAME_BITS <= REV_BITS:
        if get_bit(track_bits, pos):
            pos += 1
            continue
        value = 0
        for idx in range(8):
            value |= get_bit(track_bits, pos + 1 + idx) << idx
        frames.append(value)
        pos += FRAME_BITS
    return frames


def from_os5(args):
    raw = open(args.image, "rb").read()
    if raw[:16] != OS5_MAGIC or raw[16] != 1 or raw[17] != 0:
        sys.exit("mk65d: %s is not a 40-track 5.25\" osiemu image" % args.image)
    first = raw[18] * 256
    out = bytearray()
    for track in range(TRACKS):
        track_bits = raw[first + track * OS5_TRACK:first + (track + 1) * OS5_TRACK]
        frames = decode_track(track_bits)
        if len(frames) > TRACK:
            sys.exit("mk65d: track %d has %d frames" % (track, len(frames)))
        out += frames + bytes(TRACK - len(frames))
    open(args.out, "wb").write(out)
    print("mk65d: %s: %d tracks" % (args.out, TRACKS))


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    cmd = sub.add_parser("boot")
    cmd.add_argument("boot")
    cmd.add_argument("program")
    cmd.add_argument("out")
    cmd.add_argument("--load", type=number, default=0x2000)
    cmd.add_argument("--entry", type=number)
    cmd.add_argument("--needs-ram", action="store_true")
    cmd.add_argument("--tracks", type=int)
    cmd.set_defaults(func=boot)
    cmd = sub.add_parser("pattern")
    cmd.add_argument("out")
    cmd.add_argument("--tracks", type=int, default=TRACKS)
    cmd.add_argument("--salt", type=number, default=0)
    cmd.set_defaults(func=pattern)
    cmd = sub.add_parser("os5")
    cmd.add_argument("image")
    cmd.add_argument("out")
    cmd.set_defaults(func=to_os5)
    cmd = sub.add_parser("from-os5")
    cmd.add_argument("image")
    cmd.add_argument("out")
    cmd.set_defaults(func=from_os5)
    args = parser.parse_args()
    args.func(args)


if __name__ == "__main__":
    main()
