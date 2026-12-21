#!/usr/bin/env python3
"""Connect a Termux SSH client to the head unit over its USB link."""
import argparse
import os
import select
import socket
import sys

LOOPBACK = '127.0.0.1'
ADB_PORT = 47622
FORWARD_PORT = 47623


def read_line(conn):
    data = bytearray()
    while len(data) < 64:
        byte = conn.recv(1)
        if not byte:
            break
        data += byte
        if byte == b'\n':
            return bytes(data)
    raise OSError('Incomplete USB link handshake')


def bind(port):
    listener = socket.socket()
    listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    listener.bind((LOOPBACK, port))
    listener.listen(8)
    return listener


def bridge(conn, source, target):
    """Copy in both directions, leaving the reply side open after input EOF."""
    readers = [conn, source]
    while True:
        for ready in select.select(readers, [], [])[0]:
            if ready is conn:
                data = conn.recv(65536)
                if not data:
                    return
                while data:
                    data = data[os.write(target, data):]
            else:
                data = os.read(source, 65536)
                if data:
                    conn.sendall(data)
                else:
                    readers.remove(source)
                    conn.shutdown(socket.SHUT_WR)


def serve(adb_port, local_port):
    import threading

    def relay(client, phone):
        with client, phone:
            try:
                phone.settimeout(5)
                phone.sendall(b'SSH\n')
                if read_line(phone) != b'OK\n':
                    raise OSError('Head unit SSH server is unavailable')
                phone.settimeout(None)
                bridge(phone, client.fileno(), client.fileno())
            except OSError as exc:
                print(exc, file=sys.stderr)

    with bind(adb_port) as adb, bind(local_port) as local:
        pending = []
        print('USB link listening on loopback', file=sys.stderr, flush=True)
        while True:
            ready, _, _ = select.select([adb, local] + pending, [], [])
            # The head unit keeps two idle streams. Readability after the
            # greeting means the remote closed or sent unexpected data.
            for conn in ready:
                if conn in pending:
                    pending.remove(conn)
                    conn.close()
            if adb in ready:
                conn, _ = adb.accept()
                try:
                    conn.settimeout(1)
                    greeting = read_line(conn).split()
                    if len(greeting) != 2 or greeting[0] != b'USBLINK1' or len(pending) >= 2:
                        raise OSError('Unexpected USB link greeting')
                    pending.append(conn)
                except OSError as exc:
                    conn.close()
                    print(exc, file=sys.stderr)
            if local in ready:
                client, _ = local.accept()
                if pending:
                    threading.Thread(target=relay, args=(client, pending.pop(0)), daemon=True).start()
                else:
                    client.close()
                    print('No USB link stream available. Check USB debugging and Android Auto.', file=sys.stderr)


def port_number(value):
    port = int(value)
    if not 1 <= port <= 65535:
        raise argparse.ArgumentTypeError('port must be from 1 to 65535')
    return port


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--proxy', action='store_true', help='bridge stdin/stdout to a running listener')
    mode.add_argument('--listen', type=port_number, metavar='PORT', help='accept SSH clients on this loopback port')
    parser.add_argument('--proxy-port', type=port_number, default=FORWARD_PORT, help='loopback port used by --proxy')
    parser.add_argument('--adb-port', type=port_number, default=ADB_PORT, help=argparse.SUPPRESS)
    args = parser.parse_args()
    try:
        if args.proxy:
            with socket.create_connection((LOOPBACK, args.proxy_port), timeout=5) as conn:
                conn.settimeout(None)
                bridge(conn, sys.stdin.fileno(), sys.stdout.fileno())
        else:
            serve(args.adb_port, args.listen)
    except KeyboardInterrupt:
        pass
    except OSError as exc:
        parser.exit(1, str(exc) + '\n')


if __name__ == '__main__':
    main()
