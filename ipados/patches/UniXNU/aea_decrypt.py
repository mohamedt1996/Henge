#!/usr/bin/env python3
"""Decrypt an Apple Encrypted Archive (AEA profile 1, symmetric) on Linux, as macOS /usr/bin/aea decrypt does.

  aea_decrypt.py info  IN.aea                       print the auth data keys (and the key URL)
  aea_decrypt.py key   IN.aea --pem KEY.pem         print base64:<symmetric key> from the fcs-response (HPKE, P-256)
  aea_decrypt.py decrypt IN.aea OUT [--key base64:...|--pem KEY.pem] [-j N]

Format as in blacktop/ipsw pkg/aea (MIT): HKDF-SHA256 key tree, AES-256-CTR, HMAC-SHA256 over every header and segment.
"""
import argparse
import base64
import hashlib
import hmac
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib
import lzma
from concurrent.futures import ThreadPoolExecutor

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from cryptography.hazmat.primitives.kdf.hkdf import HKDF, HKDFExpand


def hkdf(ikm, salt, info, length):
    return HKDF(hashes.SHA256(), length, salt or None, info).derive(ikm)


def hkdf_extract(salt, ikm):
    return hmac.new(salt or b'\0' * 32, ikm, hashlib.sha256).digest()


def hkdf_expand(prk, info, length):
    return HKDFExpand(hashes.SHA256(), length, info).derive(prk)


def header_key(blob):  # MAC[32] Key[32] IV[16]
    return blob[:32], blob[32:64], blob[64:80]


def ctr(data, key, iv):
    d = Cipher(algorithms.AES(key), modes.CTR(iv)).decryptor()
    return d.update(data) + d.finalize()


def mac_with_salt(key, data, salt=b''):
    m = hmac.new(key, digestmod=hashlib.sha256)
    m.update(salt)
    m.update(data)
    m.update(struct.pack('<Q', len(salt)))
    return m.digest()


def auth_data(path):
    with open(path, 'rb') as f:
        head = f.read(12)
        if head[:4] != b'AEA1':
            raise SystemExit(f'{path}: not an AEA archive')
        profile, size = struct.unpack('<II', head[4:12])
        raw = f.read(size)
    entries, at = {}, 0
    while at < len(raw):
        (n,) = struct.unpack('<I', raw[at:at + 4])
        key, _, value = raw[at + 4:at + n].partition(b'\0')
        entries[key.decode()] = value
        at += n
    return profile, raw, entries


# HPKE base mode (RFC 9180): DHKEM(P-256, HKDF-SHA256), HKDF-SHA256, AES-256-GCM, empty info and aad.
KEM_SUITE = b'KEM' + struct.pack('>H', 0x0010)
HPKE_SUITE = b'HPKE' + struct.pack('>HHH', 0x0010, 0x0001, 0x0002)


def labeled_extract(suite, salt, label, ikm):
    return hkdf_extract(salt, b'HPKE-v1' + suite + label + ikm)


def labeled_expand(suite, prk, label, info, length):
    return hkdf_expand(prk, struct.pack('>H', length) + b'HPKE-v1' + suite + label + info, length)


def hpke_open(private_key, enc, ciphertext):
    peer = ec.EllipticCurvePublicKey.from_encoded_point(ec.SECP256R1(), enc)
    dh = private_key.exchange(ec.ECDH(), peer)
    pk_rm = private_key.public_key().public_bytes(serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint)
    eae_prk = labeled_extract(KEM_SUITE, b'', b'eae_prk', dh)
    shared = labeled_expand(KEM_SUITE, eae_prk, b'shared_secret', enc + pk_rm, 32)
    psk_id_hash = labeled_extract(HPKE_SUITE, b'', b'psk_id_hash', b'')
    info_hash = labeled_extract(HPKE_SUITE, b'', b'info_hash', b'')
    context = b'\x00' + psk_id_hash + info_hash
    secret = labeled_extract(HPKE_SUITE, shared, b'secret', b'')
    key = labeled_expand(HPKE_SUITE, secret, b'key', context, 32)
    nonce = labeled_expand(HPKE_SUITE, secret, b'base_nonce', context, 12)
    return AESGCM(key).decrypt(nonce, ciphertext, b'')


def symmetric_key(path, pem):
    _, _, entries = auth_data(path)
    if 'encryption_key' in entries:
        return bytes.fromhex(entries['encryption_key'].decode())
    response = json.loads(entries['com.apple.wkms.fcs-response'])
    private_key = serialization.load_pem_private_key(open(pem, 'rb').read(), None)
    return hpke_open(private_key, base64.b64decode(response['enc-request']), base64.b64decode(response['wrapped-key']))


class Lzfse:
    """liblzfse through ctypes when there is one, else the lzfse command per segment."""
    def __init__(self):
        import ctypes, ctypes.util
        self.lib = None
        for name in (os.environ.get('LIBLZFSE'), ctypes.util.find_library('lzfse'), '/opt/unixnu-linux/lib/liblzfse.so'):
            if name and (os.path.exists(name) or '/' not in name):
                try:
                    self.lib = ctypes.CDLL(name)
                    break
                except OSError:
                    pass
        self.ctypes = ctypes
        self.cli = shutil.which('lzfse') or ('/opt/unixnu-linux/bin/lzfse' if os.path.exists('/opt/unixnu-linux/bin/lzfse') else None)

    def decode(self, data, size):
        if self.lib:
            c = self.ctypes
            out = c.create_string_buffer(size + 1)
            self.lib.lzfse_decode_buffer.restype = c.c_size_t
            self.lib.lzfse_decode_scratch_size.restype = c.c_size_t
            scratch = c.create_string_buffer(self.lib.lzfse_decode_scratch_size())
            n = self.lib.lzfse_decode_buffer(out, c.c_size_t(size + 1), data, c.c_size_t(len(data)), scratch)
            if n != size:
                raise ValueError(f'lzfse: {n} bytes, expected {size}')
            return out.raw[:size]
        if not self.cli:
            raise SystemExit('LZFSE segments need liblzfse or the lzfse command')
        out = subprocess.run([self.cli, '-decode'], input=data, capture_output=True, check=True).stdout
        if len(out) != size:
            raise ValueError(f'lzfse: {len(out)} bytes, expected {size}')
        return out


def murmur64(data):
    m, mask = 0xc6a4a7935bd1e995, (1 << 64) - 1
    h = (0xE2236FDC26A5F6D2 ^ (len(data) * m)) & mask
    full = len(data) // 8 * 8
    for (k,) in struct.iter_unpack('<Q', data[:full]):
        k = (k * m) & mask
        k ^= k >> 47
        k = (k * m) & mask
        h = ((h ^ k) * m) & mask
    rest = data[full:]
    for i, b in enumerate(rest):
        h ^= b << (8 * i)
    if rest:
        h = (h * m) & mask
    h ^= h >> 47
    h = (h * m) & mask
    return h ^ (h >> 47)


def decrypt(path, out_path, key, jobs):
    profile, raw_auth, _ = auth_data(path)
    if profile & 0xffffff != 1:
        raise SystemExit(f'profile {profile & 0xffffff}: only profile 1 (symmetric encryption) is supported')
    size = os.path.getsize(path)
    f = open(path, 'rb')
    f.seek(12 + len(raw_auth))
    main_salt = f.read(32)
    main_key = hkdf(key, main_salt, b'AEA_AMK' + struct.pack('<I', profile), len(key))
    enc_root = f.read(32 + 48 + 32)
    root_mac, root_data, cluster_mac = enc_root[:32], enc_root[32:80], enc_root[80:]
    rmac_key, rkey, riv = header_key(hkdf(main_key, b'', b'AEA_RHEK', 80))
    m = hmac.new(rmac_key, digestmod=hashlib.sha256)
    m.update(cluster_mac + raw_auth + root_data + struct.pack('<Q', 32 + len(raw_auth)))
    if not hmac.compare_digest(m.digest(), root_mac):
        raise SystemExit('root header HMAC mismatch: wrong key')
    root = ctr(root_data, rkey, riv)
    file_size, enc_size, seg_size, per_cluster = struct.unpack('<QQII', root[:24])
    compression, checksum = chr(root[24]), root[25]
    if enc_size != size:
        raise SystemExit(f'encrypted size {enc_size} != file size {size}')
    csum_len = {0: 0, 1: 8, 2: 32}[checksum]
    print(f'aea: {file_size} bytes, segments {seg_size} x {per_cluster}/cluster, compression {compression!r}, checksum {checksum}',
          file=sys.stderr)
    lz = Lzfse() if compression == 'e' else None
    entry = 8 + csum_len
    headers_len = entry * per_cluster
    offset = f.tell()
    written = 0
    out = open(out_path + '.partial', 'wb')
    pool = ThreadPoolExecutor(jobs)

    def segment(job):
        prk, index, header, smac, data = job
        mac_key, k, iv = header_key(hkdf_expand(prk, b'AEA_SK' + struct.pack('<I', index), 80))
        if not hmac.compare_digest(mac_with_salt(mac_key, data), smac):
            raise SystemExit(f'segment {index} HMAC mismatch')
        data = ctr(data, k, iv)
        dsize, csize = struct.unpack('<II', header[:8])
        if csize != dsize:
            if compression == 'e':
                data = lz.decode(data, dsize)
            elif compression == 'z':
                data = zlib.decompress(data)
            elif compression == 'x':
                data = lzma.decompress(data)
            else:
                raise SystemExit(f'compression {compression!r} is not supported')
        if checksum == 2 and hashlib.sha256(data).digest() != header[8:40]:
            raise SystemExit(f'segment {index} checksum mismatch')
        if checksum == 1 and murmur64(data) != struct.unpack('<Q', header[8:16])[0]:
            raise SystemExit(f'segment {index} checksum mismatch')
        return data

    cluster = 0
    while written < file_size:
        ckey = hkdf(main_key, b'', b'AEA_CK' + struct.pack('<I', cluster), len(main_key))
        cmac_key, ck, civ = header_key(hkdf(ckey, b'', b'AEA_CHEK', 80))
        f.seek(offset)
        block = f.read(headers_len + 32 + 32 * per_cluster)
        headers, macs = block[:headers_len], block[headers_len:]
        if not hmac.compare_digest(mac_with_salt(cmac_key, headers, macs), cluster_mac):
            raise SystemExit(f'cluster {cluster} HMAC mismatch')
        cluster_mac = macs[:32]
        headers = ctr(headers, ck, civ)
        offset += len(block)
        prk = hkdf_extract(b'', ckey)
        batch = []
        for index in range(per_cluster):
            header = headers[index * entry:(index + 1) * entry]
            dsize, csize = struct.unpack('<II', header[:8])
            expected = min(seg_size, file_size - written)
            if dsize != expected:
                raise SystemExit(f'segment {index} of cluster {cluster}: size {dsize}, expected {expected}')
            if expected == 0:
                continue
            f.seek(offset)
            batch.append((prk, index, header, macs[32 + 32 * index:64 + 32 * index], f.read(csize)))
            offset += csize
            written += expected
            if len(batch) >= jobs * 4:
                for data in pool.map(segment, batch):
                    out.write(data)
                batch = []
        for data in pool.map(segment, batch):
            out.write(data)
        cluster += 1
        print(f'aea: {written * 100 // file_size}%', file=sys.stderr, end='\r')
    pad_mac_key, _, _ = header_key(hkdf(main_key, b'', b'AEA_PAK', 80))
    f.seek(offset)
    pm = hmac.new(pad_mac_key, digestmod=hashlib.sha256)
    while chunk := f.read(1 << 20):
        pm.update(chunk)
    if not hmac.compare_digest(pm.digest(), cluster_mac):
        raise SystemExit('padding HMAC mismatch')
    out.close()
    if os.path.getsize(out_path + '.partial') != file_size:
        raise SystemExit('output size mismatch')
    os.rename(out_path + '.partial', out_path)
    print(f'\naea: wrote {out_path}', file=sys.stderr)


def main():
    p = argparse.ArgumentParser()
    p.add_argument('command', choices=['info', 'key', 'decrypt'])
    p.add_argument('input')
    p.add_argument('output', nargs='?')
    p.add_argument('--pem')
    p.add_argument('--key')
    p.add_argument('-j', type=int, default=os.cpu_count() or 4)
    a = p.parse_args()
    if a.command == 'info':
        profile, _, entries = auth_data(a.input)
        print('profile', profile & 0xffffff)
        for k, v in entries.items():
            print(k, v.decode() if k.endswith('url') else f'({len(v)} bytes)')
    elif a.command == 'key':
        print('base64:' + base64.b64encode(symmetric_key(a.input, a.pem)).decode())
    else:
        if a.key:
            key = base64.b64decode(a.key.removeprefix('base64:'))
        else:
            key = symmetric_key(a.input, a.pem)
        decrypt(a.input, a.output, key, a.j)


if __name__ == '__main__':
    main()
