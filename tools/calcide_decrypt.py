#!/usr/bin/env python3
"""Decrypt (or encrypt) CalcIDE .enc files on a PC: the same format as the
`encrypt` and `decrypt` commands on the PicoCalc (see src/crypt.c).

    python3 tools/calcide_decrypt.py FILE.enc [OUT]
    python3 tools/calcide_decrypt.py --encrypt FILE [-b 128|256|512] [OUT]

Pure Python, no packages needed. The password is asked for."""
import getpass
import hashlib
import hmac
import os
import struct
import sys

MAGIC = b"CIDENC1\0"
HDR = 8 + 2 + 4 + 16 + 12


def _rotl(v, n):
    return ((v << n) & 0xFFFFFFFF) | (v >> (32 - n))


def chacha20(key, nonce, data, keybits=256):
    """ChaCha20 (RFC 8439), counter starting at 1; keybits 128 uses the
    "expand 16-byte k" variant with the 16-byte key repeated"""
    const = b"expand 16-byte k" if keybits == 128 else b"expand 32-byte k"
    k = key[:16] * 2 if keybits == 128 else key[:32]
    state = list(struct.unpack("<4I", const)) + list(struct.unpack("<8I", k)) + [1] + list(struct.unpack("<3I", nonce))
    out = bytearray()
    for off in range(0, len(data), 64):
        x = state[:]
        for _ in range(10):
            for a, b, c, d in ((0, 4, 8, 12), (1, 5, 9, 13), (2, 6, 10, 14), (3, 7, 11, 15),
                               (0, 5, 10, 15), (1, 6, 11, 12), (2, 7, 8, 13), (3, 4, 9, 14)):
                x[a] = (x[a] + x[b]) & 0xFFFFFFFF; x[d] = _rotl(x[d] ^ x[a], 16)
                x[c] = (x[c] + x[d]) & 0xFFFFFFFF; x[b] = _rotl(x[b] ^ x[c], 12)
                x[a] = (x[a] + x[b]) & 0xFFFFFFFF; x[d] = _rotl(x[d] ^ x[a], 8)
                x[c] = (x[c] + x[d]) & 0xFFFFFFFF; x[b] = _rotl(x[b] ^ x[c], 7)
        ks = struct.pack("<16I", *[(x[i] + state[i]) & 0xFFFFFFFF for i in range(16)])
        block = data[off:off + 64]
        out += bytes(a ^ b for a, b in zip(block, ks))
        state[12] = (state[12] + 1) & 0xFFFFFFFF
    return bytes(out)


def keys(password, salt, rounds):
    master = hashlib.pbkdf2_hmac("sha256", password.encode(), salt, rounds, 32)
    k1 = hmac.new(master, b"calcide enc 1", "sha256").digest()
    k2 = hmac.new(master, b"calcide enc 2", "sha256").digest()
    km = hmac.new(master, b"calcide mac", "sha256").digest()
    return k1, k2, km


def decrypt(blob, password):
    if len(blob) < HDR + 32 or blob[:8] != MAGIC:
        raise ValueError("not a CalcIDE encrypted file")
    bits, rounds = struct.unpack("<HI", blob[8:14])
    salt, nonce = blob[14:30], blob[30:42]
    body, tag = blob[HDR:-32], blob[-32:]
    k1, k2, km = keys(password, salt, rounds)
    if not hmac.compare_digest(hmac.new(km, blob[:-32], "sha256").digest(), tag):
        raise ValueError("wrong password, or the file was changed")
    data = chacha20(k1, nonce, body, 128 if bits == 128 else 256)
    if bits == 512:
        data = chacha20(k2, bytes([nonce[0] ^ 0x80]) + nonce[1:], data)
    return data


def encrypt(data, password, bits=256, rounds=20000):
    salt, nonce = os.urandom(16), os.urandom(12)
    k1, k2, km = keys(password, salt, rounds)
    body = chacha20(k1, nonce, data, 128 if bits == 128 else 256)
    if bits == 512:
        body = chacha20(k2, bytes([nonce[0] ^ 0x80]) + nonce[1:], body)
    head = MAGIC + struct.pack("<HI", bits, rounds) + salt + nonce
    return head + body + hmac.new(km, head + body, "sha256").digest()


def main(argv):
    if len(argv) >= 2 and argv[0] == "--encrypt":
        bits, args = 256, argv[1:]
        if "-b" in args:
            i = args.index("-b")
            bits = int(args[i + 1])
            del args[i:i + 2]
        src = args[0]
        out = args[1] if len(args) > 1 else src + ".enc"
        pw = getpass.getpass("Password: ")
        if pw != getpass.getpass("Again:    "):
            sys.exit("the passwords are not the same")
        open(out, "wb").write(encrypt(open(src, "rb").read(), pw, bits))
        print("encrypted to", out)
        return
    if not argv:
        sys.exit(__doc__)
    src = argv[0]
    out = argv[1] if len(argv) > 1 else (src[:-4] if src.endswith(".enc") else src + ".dec")
    try:
        data = decrypt(open(src, "rb").read(), getpass.getpass("Password: "))
    except ValueError as e:
        sys.exit("decrypt: %s" % e)
    open(out, "wb").write(data)
    print("decrypted to", out)


if __name__ == "__main__":
    main(sys.argv[1:])
