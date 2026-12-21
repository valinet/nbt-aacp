"""Generate the Android debugging key used by the USB link."""
import base64
import struct


def generate_key():
    # cryptography is installed with the installer's SSH library, Paramiko.
    from cryptography.hazmat.primitives.asymmetric import rsa

    numbers = rsa.generate_private_key(public_exponent=65537, key_size=2048).private_numbers()
    n = numbers.public_numbers.n
    n0inv = (-pow(n, -1, 1 << 32)) % (1 << 32)
    # Android's RSAPublicKey structure uses little-endian integers.
    blob = struct.pack('<II', 64, n0inv)
    blob += n.to_bytes(256, 'little') + pow(2, 4096, n).to_bytes(256, 'little')
    blob += struct.pack('<I', numbers.public_numbers.e)
    public = base64.b64encode(blob).decode('ascii') + ' usblink@nbt'
    private = 'USBLINK-KEY 1\nn %0512x\nd %0512x\npub %s\n' % (n, numbers.d, public)
    return public, private.encode('ascii')
