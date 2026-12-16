# -*- coding: utf-8 -*-
"""Проверка и чтение LSF v1: заголовок, размер, пик первого ряда.
Автор: Згода Алексей Викторович (UB3DXV)."""
import struct, array, sys, json
path = sys.argv[1] if len(sys.argv) > 1 else 'test_session.lsf'
d = open(path, 'rb').read()
magic, ver, cf, sr, fft, acc, agg, t0, r2 = struct.unpack_from('<4sIQQIII4xQ16s', d, 0)
print('magic:', magic.decode(), ' version:', ver)
print('center_freq_hz:', cf, ' sample_rate_hz:', sr)
print('fft_size:', fft, ' accumulation_ms:', acc, ' agg_type:', agg)
print('start_time_unix_ms:', t0)
print('reserved_2 all zero:', all(b == 0 for b in r2))
row_bytes = fft * 4
rows, rem = divmod(len(d) - 64, row_bytes)
print('file size:', len(d), '=> rows:', rows, ' remainder:', rem)
row1 = array.array('f'); row1.frombytes(d[64:64 + row_bytes])
half = fft // 2
mx = max(range(1, half), key=lambda i: row1[i])
print('row1 peak: idx', mx, '->', round((mx - half) * sr / fft / 1000, 3), 'kHz offset,', round(row1[mx], 2), 'dB')
print('row1[0] (левый край, -fs/2):', round(row1[0], 2), 'dB ; row1[half] (DC):', round(row1[half], 2), 'dB')
print('min/max row1:', round(min(row1), 2), '/', round(max(row1), 2), 'dB')
