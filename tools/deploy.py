#!/usr/bin/env python3
# license:BSD-3-Clause
"""Send the MAME payload to an ELF loader on the PS5 and show its output.

Usage: deploy.py <ps5 address> [elf] [--port 9021]

The loader (elfldr, websrv, etc.) runs the ELF it receives on its TCP
port; whatever MAME prints comes back on the same connection until the
payload exits or Ctrl+C is pressed.  The same lines are also written to
mame.log in MAME's home directory on the console.
"""

import argparse
import pathlib
import socket
import sys

DEFAULT_ELF = pathlib.Path(__file__).resolve().parent.parent / "dist" / "prosperoarcade.elf"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("host", help="PS5 IP address")
    parser.add_argument("elf", nargs="?", default=str(DEFAULT_ELF), help="payload to send (default: %(default)s)")
    parser.add_argument("--port", type=int, default=9021, help="ELF loader port (default: %(default)s)")
    args = parser.parse_args()

    payload = pathlib.Path(args.elf).read_bytes()
    print(f"sending {args.elf} ({len(payload)} bytes) to {args.host}:{args.port}")

    with socket.create_connection((args.host, args.port), timeout=30) as sock:
        sock.sendall(payload)
        sock.shutdown(socket.SHUT_WR)
        sock.settimeout(None)
        try:
            while True:
                data = sock.recv(4096)
                if not data:
                    break
                sys.stdout.write(data.decode("utf-8", errors="replace"))
                sys.stdout.flush()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
