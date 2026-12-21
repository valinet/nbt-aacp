"""Race a local SSH fixture against an absent USB stream, then reverse the routes."""
import socket
import subprocess
import sys
import tempfile
import threading
import time
import paramiko

class Server(paramiko.ServerInterface):
    def check_auth_password(self, username, password):
        assert (username, password) == ('root', 'fixture')
        return paramiko.AUTH_SUCCESSFUL

    def check_channel_request(self, kind, channel):
        return paramiko.OPEN_SUCCEEDED if kind == 'session' else 1

    def check_channel_exec_request(self, channel, command):
        def send():
            time.sleep(.01)
            if command.endswith(b"nbt-aa-slot-info'"):
                channel.sendall(b'running=a\n')
            channel.send_exit_status(0)
            channel.close()
        threading.Thread(target=send, daemon=True).start()
        return True

key = paramiko.RSAKey.generate(2048)
def serve(sock):
    with paramiko.Transport(sock) as transport:
        transport.add_server_key(key)
        transport.start_server(server=Server())
        channels = []
        while transport.is_active():
            c = transport.accept(.3)
            if c:
                channels.append(c)

with tempfile.TemporaryDirectory() as tmp, socket.socket() as listener, socket.socket() as offline:
    listener.bind(('127.0.0.1', 0))
    listener.listen()
    listener.settimeout(15)
    offline.bind(('127.0.0.1', 0))
    with subprocess.Popen([sys.argv[1], '-ea', '-cp', sys.argv[2], 'org.nbtaacp.companion.Integration',
                           'ssh', tmp, str(listener.getsockname()[1]), str(offline.getsockname()[1])]) as phone:
        serve(listener.accept()[0])
        usb = socket.create_connection(('127.0.0.1', 47622), 5)
        usb.sendall(b'USBLINK1 test\n')
        assert usb.makefile('rb').readline() == b'SSH\n'
        usb.sendall(b'OK\n')
        serve(usb)
        assert phone.wait(15) == 0
