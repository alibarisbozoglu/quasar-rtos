#!/usr/bin/env python3
"""Send an update into the simulated UART of the Ibex demo system (host side of apps/ota-update).

  send_update.py <sim_run_dir> <package.bin> <image.bin> [timeout_s]

Waits until the simulator has created its UART pseudo-terminal (uartdpi prints "/dev/pts/N" to
sim_stdout.log) and the application has printed "ota ready" (ibex_demo_system.log), then writes the update
stream: a 16-byte header (lib/ota/ota_format.h ota_stream_hdr_t: magic "QUPD", package size, image size,
CRC32 of package and image), the package, the image. The pseudo-terminal is put in raw mode, so no byte is
translated. The simulator takes the bytes at its own baud rate (115,200 baud at 50 MHz: 4,340 cycles each).
"""
import os, re, struct, sys, time, tty, zlib

def wait_for(path, pattern, timeout):
    end = time.time() + timeout
    rx = re.compile(pattern)
    while time.time() < end:
        try:
            m = rx.search(open(path, errors="replace").read())
            if m:
                return m
        except FileNotFoundError:
            pass
        time.sleep(0.5)
    sys.exit(f"send_update: timeout waiting for {pattern!r} in {path}")

def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    run_dir, pkg_path, img_path = sys.argv[1:4]
    timeout = float(sys.argv[4]) if len(sys.argv) > 4 else 600
    pkg, img = open(pkg_path, "rb").read(), open(img_path, "rb").read()
    hdr = struct.pack("<4I", 0x44505551, len(pkg), len(img), zlib.crc32(pkg + img) & 0xFFFFFFFF)

    pty = wait_for(os.path.join(run_dir, "sim_stdout.log"), r"(/dev/pts/\d+)", timeout).group(1)
    wait_for(os.path.join(run_dir, "ibex_demo_system.log"), r"ota ready", timeout)
    fd = os.open(pty, os.O_RDWR | os.O_NOCTTY)
    tty.setraw(fd)
    data = hdr + pkg + img
    sent = 0
    while sent < len(data):
        sent += os.write(fd, data[sent:sent + 4096])
    print(f"send_update: {len(data)} bytes to {pty} (package {len(pkg)}, image {len(img)}, "
          f"crc32 0x{zlib.crc32(pkg + img) & 0xFFFFFFFF:08x})")
    # keep the terminal open until the simulator has read everything (closing early can drop data)
    wait_for(os.path.join(run_dir, "ibex_demo_system.log"), r"resetting|result ", timeout)
    os.close(fd)

if __name__ == "__main__":
    main()
