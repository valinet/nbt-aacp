#!/usr/bin/env python3
"""Generate a private USB link key (Python cryptography package) and print its Android public key."""
import argparse
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'installer'))
from usblink_key import generate_key


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path, nargs='?', default=Path('usblink.key'))
    args = parser.parse_args()
    public, private = generate_key()
    fd = os.open(args.output, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, 'wb') as stream:
        stream.write(private)
    print(public)


if __name__ == '__main__':
    main()
