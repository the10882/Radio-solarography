#!/usr/bin/env bash
#---------------------------------------------------------------------+
#|  build.sh - сборка Radio-solarography (Linux / Raspberry Pi)       |
#|  author:     Згода Алексей Викторович (UB3DXV)                     |
#|                                                                     |
#|  Требования: build-essential (gcc/g++), librtlsdr-dev              |
#|    Debian / Raspberry Pi OS / Ubuntu:                              |
#|      sudo apt update                                               |
#|      sudo apt install build-essential librtlsdr-dev                |
#|                                                                     |
#|  Запуск:  ./build.sh                                               |
#|  Результат: bin/radio_solarography                                 |
#+----------------------------------------------------------------------+

set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
mkdir -p "$root/build" "$root/bin"

CXX="${CXX:-g++}"
CC="${CC:-gcc}"

#---- 1. Библиотека ExactFFT (чистый C)
"$CC" -c -O2 -o "$root/build/ExactFFT.o" "$root/src/ExactFFT.c"

#---- 2. Модули C++
for src in SdrSource FftAnalyzer SpectrumAggregator LsfWriter main; do
    "$CXX" -c -O2 -std=c++17 -Wall -Wextra \
           -I "$root/src" \
           -o "$root/build/$src.o" \
           "$root/src/$src.cpp"
done

#---- 3. Компоновка (системная librtlsdr; -lm для ExactFFT,
#         -pthread для std::thread - на старых glibc обязателен)
"$CXX" -O2 -o "$root/bin/radio_solarography" \
      "$root/build/ExactFFT.o" \
      "$root/build/SdrSource.o" \
      "$root/build/FftAnalyzer.o" \
      "$root/build/SpectrumAggregator.o" \
      "$root/build/LsfWriter.o" \
      "$root/build/main.o" \
      -lrtlsdr -lm -pthread

echo "Сборка завершена: bin/radio_solarography"