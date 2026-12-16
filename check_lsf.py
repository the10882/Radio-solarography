# -*- coding: utf-8 -*-
"""Проверка и чтение LSF v1: заголовок, размер, пик первого ряда.
Читатель следует спеке LSF_SPEC.md §10: проверяет магию, версию,
разумность полей и предупреждает об обрезанном файле.
Автор: Згода Алексей Викторович (UB3DXV)."""
import struct, array, sys


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else 'test_session.lsf'
    with open(path, 'rb') as f:
        d = f.read()

    #- Минимум - заголовок (64 байта), иначе разбор бессмысленен
    if len(d) < 64:
        print('ОШИБКА: файл короче заголовка LSF v1 (< 64 байт):', len(d))
        return 1

    magic, ver, cf, sr, fft, acc, agg, t0, r2 = \
        struct.unpack_from('<4sIQQIII4xQ16s', d, 0)

    #- Проверки по спеке §10
    if magic != b'LSF1' or ver != 1:
        print('ОШИБКА: файл не является LSF v1 (magic=%r, version=%d)' % (magic, ver))
        return 1
    if fft < 64 or (fft & (fft - 1)) != 0:
        print('ОШИБКА: fft_size должен быть степенью двойки >= 64:', fft)
        return 1
    if sr <= 0 or acc <= 0 or agg > 2:
        print('ОШИБКА: sample_rate_hz/accumulation_ms/agg_type вне диапазона '
              '(sr=%d, acc=%d, agg=%d)' % (sr, acc, agg))
        return 1

    print('magic:', magic.decode(), ' version:', ver)
    print('center_freq_hz:', cf, ' sample_rate_hz:', sr)
    print('fft_size:', fft, ' accumulation_ms:', acc, ' agg_type:', agg)
    print('start_time_unix_ms:', t0)
    print('reserved_2 all zero:', all(b == 0 for b in r2))

    row_bytes = fft * 4
    rows, rem = divmod(len(d) - 64, row_bytes)
    print('file size:', len(d), '=> rows:', rows, ' remainder:', rem)
    if rem:
        print('ВНИМАНИЕ: файл обрезан — использовать только первые',
              rows, 'целых ряда')

    if rows == 0:
        print('Внимание: в файле нет ни одного целого ряда')
        return 0

    row1 = array.array('f')
    row1.frombytes(d[64:64 + row_bytes])
    half = fft // 2

    #- Пик по всей полосе (обе полусферы), как в main.cpp:
    #- исключаются DC (индекс half), его соседи (half±1) и Найквист (индекс 0)
    skip = {0, (half - 1) % fft, half, (half + 1) % fft}
    mx = max((i for i in range(fft) if i not in skip), key=lambda i: row1[i])
    print('row1 peak: idx', mx, '->',
          round((mx - half) * sr / fft / 1000, 3), 'kHz offset,',
          round(row1[mx], 2), 'dB')
    print('row1[0] (левый край, -fs/2):', round(row1[0], 2),
          'dB ; row1[half] (DC):', round(row1[half], 2), 'dB')
    print('min/max row1:', round(min(row1), 2), '/', round(max(row1), 2), 'dB')
    return 0


if __name__ == '__main__':
    sys.exit(main())