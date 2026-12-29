"""HIKARI DEMAKE KIT - file-format reader for CRI audio in a user's own install.

  AFS  archive: "AFS\\0", u32 count, then count x (u32 offset, u32 size), little endian.
  ADX  stream : decoded by ../adxdec.c (standard ADX, 4-bit, unencrypted).
  AIX  layered: "AIXF" header, then "AIXP" chunks (u32be size after the first 8 bytes, u8 stream
                index, u8 stream count, ...; data from +0x10) carrying interleaved ADX streams.
Format reader only: no knowledge of which sound plays when.
"""
import ctypes
import os
import struct
import subprocess

import numpy as np

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
_lib = None


def _load():
    global _lib
    if _lib is None:
        src = os.path.join(HERE, 'adxdec.c')
        so = os.path.join(HERE, '_adx.so')
        if not os.path.exists(so):
            subprocess.run(['cc', '-O2', '-shared', '-fPIC', '-o', so, src], check=True)
        _lib = ctypes.CDLL(so)
        _lib.adx_info.restype = ctypes.c_int
        _lib.adx_decode.restype = ctypes.c_int
    return _lib


def afs_entries(path):
    """-> [(offset, size)] of an AFS archive."""
    with open(path, 'rb') as f:
        h = f.read(8)
        if h[:4] != b'AFS\0':
            raise ValueError(path + ': not an AFS archive')
        n = struct.unpack_from('<I', h, 4)[0]
        t = f.read(8 * n)
    return [struct.unpack_from('<II', t, 8 * i) for i in range(n)]


def afs_read(path, entry):
    with open(path, 'rb') as f:
        f.seek(entry[0])
        return f.read(entry[1])


def adx_info(data):
    info = (ctypes.c_int * 6)()
    if _load().adx_info(data, len(data), info):
        return None
    return {'data_off': info[0], 'channels': info[1], 'rate': info[2], 'samples': info[3],
            'encrypted': bool(info[5] & 8)}


def adx_decode(data):
    """ADX bytes -> (rate, int16 array (samples, channels))."""
    inf = adx_info(data)
    if inf is None:
        raise ValueError('not a standard ADX stream')
    if inf['encrypted']:
        raise ValueError('encrypted ADX is not supported')
    out = np.zeros(inf['samples'] * inf['channels'], np.int16)
    n = _load().adx_decode(data, len(data), out.ctypes.data_as(ctypes.c_void_p), inf['samples'])
    if n < 0:
        raise ValueError('ADX decode failed (%d)' % n)
    return inf['rate'], out[:n * inf['channels']].reshape(n, inf['channels'])


def aix_streams(data):
    """AIX bytes -> list of ADX byte streams (one per layer)."""
    if data[:4] != b'AIXF':
        raise ValueError('not an AIX file')
    i = data.find(b'AIXP')
    streams = {}
    while 0 <= i < len(data) - 16 and data[i:i + 4] == b'AIXP':
        size = struct.unpack_from('>I', data, i + 4)[0]
        sid = data[i + 8]
        streams.setdefault(sid, bytearray()).extend(data[i + 0x10:i + 8 + size])
        i += 8 + size
    return [bytes(streams[k]) for k in sorted(streams)]


def to_ds(rate, pcm, out_rate=22050):
    """int16 (n, ch) -> signed 8-bit mono at out_rate (low-pass + linear resample)."""
    x = pcm.astype(np.float32).mean(1)
    if rate != out_rate:
        if rate > out_rate:     # simple low-pass before decimation (windowed sinc)
            fc = 0.45 * out_rate / rate
            k = np.arange(-32, 33)
            h = np.sinc(2 * fc * k) * np.hamming(len(k))
            x = np.convolve(x, h / h.sum(), mode='same')
        t = np.arange(0, len(x) - 1, rate / out_rate)
        x = np.interp(t, np.arange(len(x)), x)
    return np.clip(np.round(x / 256.0), -128, 127).astype(np.int8)


def write_hda(path, rate, s8):
    """HDKA v1: 'HDKA', u16 version 1, u16 format 0 (s8 mono PCM), u32 rate, u32 samples, data at 16."""
    with open(path, 'wb') as f:
        f.write(struct.pack('<4sHHII', b'HDKA', 1, 0, rate, len(s8)))
        f.write(s8.tobytes())
