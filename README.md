# Radio-solarography

Демон записи спектральных сессий с RTL-SDR в бинарный формат **LSF v1**.

Программа захватывает IQ-поток (librtlsdr), строит спектральные кадры через
ExactFFT (`src\ExactFFT.c`, окно **BLACKMAN_HARRIS_92dBPS**), агрегирует их
за окно накопления и непрерывно дописывает результат в LSF-файл.
Единственный режим работы — запись сессии; все параметры задаются в
командной строке.

## Автор

Згода Алексей Викторович, позывной **UB3DXV**.

Библиотека ExactFFT (`src\ExactFFT.c/.h`) — Дробанов Артём Федорович, позывной **R1QAE**.

## Возможности

- захват IQ с RTL-SDR через lock-free кольцевой буфер (8 МиБ, политика
  «вытеснять старые» при отставании consumer);
- FFT с окном BLACKMAN-HARRIS 92 дБ, нормализация 1/N, уровни в дБ;
- агрегация спектров за окно накопления: **Mean / MaxHold / Percentile**;
- запись в LSF v1 (float32, дБ, fftshift, little-endian) с немедленным
  flush каждой строки — устойчивость к обрыву;
- sidecar `.json` с расширенной метаинформацией при штатном закрытии;
- остановка по Ctrl+C (или SIGTERM); кодовая страница консоли
  переключается в UTF-8 автоматически.

Проверено на реальном оборудовании: RTL-SDR Blog V4 (R828D), Windows 10/11 x64.

## Структура

```
src\SdrSource.h/.cpp         - захват IQ-потока с RTL-SDR (поток-читалка +
                               кольцевой буфер 8 МиБ, счётчики head/tail)
src\FftAnalyzer.h/.cpp       - обёртка ExactFFT (IQ uint8 -> [-1,1) -> FFT ->
                               магнитуды, дБ, пол -160 дБ)
src\SpectrumAggregator.h/.cpp- агрегация спектров за окно накопления
                               (Mean/MaxHold/Percentile)
src\LsfWriter.h/.cpp         - writer файла LSF v1 (заголовок 64 байта +
                               поток float32, sidecar .json)
src\ExactFFT.c/.h            - библиотека ExactFFT (в .h добавлен guard
                               #ifndef __cplusplus для совместимости с C++)
src\main.cpp                 - CLI: запись LSF-сессии (единственный режим)
check_lsf.py                 - проверка/чтение файла LSF из Python (stdlib)
LSF_SPEC.md                    - полная спецификация формата LSF v1
third_party\Library\         - librtlsdr 2.0.3 + libusb 1.0.30 (win-64,
                               conda-forge) + MSVC runtime DLL: include\,
                               lib\rtlsdr.lib, bin\*.dll (в репозиторий
                               НЕ коммитится - см. раздел "Сборка")
third_party\fetch_deps.py    - скрипт повторного скачивания зависимостей
build.ps1                    - скрипт сборки (mingw-w64 / w64devkit)
build.sh                      - скрипт сборки для Linux / Raspberry Pi (gcc)
bin\                         - готовый exe и DLL
```

## Требования

- **Железо:** любой RTL-SDR (RTL2832U + тюнер); драйвер устройства (для Windows) —
  Zadig → WinUSB/libusbK (как для обычного rtl-sdr).
- **Сборка (Windows):** mingw-w64 (w64devkit); пути к g++ настраиваются
  в `build.ps1`.
- **Сборка (Linux / Raspberry Pi):** gcc/g++ + `librtlsdr-dev`; скрипт
  `build.sh` (см. раздел «Сборка»).
- **Чтение LSF:** Смотрите https://github.com/the10882/RaSo-viewer.

## Сборка

### Windows

1. **Зависимости** (каталог `third_party\Library` в репозитории отсутствует):

   ```powershell
   pip install zstandard        # нужен один раз для распаковки .conda
   python third_party\fetch_deps.py
   ```

   Скрипт скачает и распакует rtl-sdr 2.0.3 и libusb 1.0.30 (win-64,
   conda-forge) с проверкой SHA256. **MSVC runtime DLL** (`msvcp140.dll`,
   `vcruntime140.dll`, `vcruntime140_1.dll`) скрипт не скачивает — их нужно
   положить в `third_party\Library\bin` вручную (например, из состава
   VC++ Redistributable или из `C:\Windows\System32`).

2. **Компиляция:**

Требуется mingw-w64 (g++/gcc): либо в `PATH`, либо укажите каталог
тулчейна ключом `-ToolchainDir`:

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1
# или, если g++ не в PATH:
powershell -ExecutionPolicy Bypass -File build.ps1 -ToolchainDir C:\w64devkit\bin
```

Результат: `bin\radio_solarography.exe` + все DLL из `third_party\Library\bin`
(`rtlsdr.dll`, `libusb-1.0.dll` и MSVC runtime: `msvcp140.dll`,
`vcruntime140.dll`, `vcruntime140_1.dll` — нужны DLL-кам librtlsdr/libusb).

### Linux / Raspberry Pi

Зависимости (Debian / Raspberry Pi OS / Ubuntu):

```bash
sudo apt update
sudo apt install build-essential librtlsdr-dev libatomic1
```

`libatomic1` нужна на **32-битных** системах (Raspberry Pi OS 32-bit): там
64-битные атомарные операции не выполняются аппаратно и выносятся GCC в
эту библиотеку. На 64-битных (aarch64/x86_64) она не требуется — `build.sh`
подхватывает её только если найдена.

Сборка — системная librtlsdr вместо `third_party\Library`:

```bash
./build.sh
```

Результат: `bin/radio_solarography` (без `.exe`). Запуск — так же,
только путь к бинарнику без расширения:

```bash
./bin/radio_solarography --freq 100000000 --rate 2048000
```

Windows-специфичный код ExactFFT и консоли спрятан под `#ifdef _WIN32`,
поэтому одни и те же исходники собираются обеими системами
(`build.ps1` — Windows/mingw-w64, `build.sh` — Linux/gcc).

## Быстрый запуск

```powershell
.\bin\radio_solarography.exe --freq 100000000 --rate 2048000
```

Запись пойдёт в `session.lsf` (в текущем каталоге). Остановка — **Ctrl+C**;
после штатного закрытия рядом появится sidecar `session.json`.

Пример с параметрами:

```powershell
.\bin\radio_solarography.exe --freq 433920000 --rate 1024000 `
    --accum 2 --fft-size 8192 --agg mean --out survey.lsf
```

## Параметры командной строки

| Параметр          | По умолчанию  | Описание |
|-------------------|---------------|----------|
| `--freq <Гц>`     | *обязательно* | средняя (несущая) частота |
| `--rate <Гц>`     | *обязательно* | частота дискретизации IQ |
| `--accum <сек>`   | 10            | время накопления одной строки LSF |
| `--fft-size <n>`  | 32768         | размер FFT N: степень двойки, ≥ 64 |
| `--agg <метод>`   | maxhold       | `mean` \| `maxhold` \| `percentile` |
| `--pct <n>`       | 50            | процентиль для `--agg percentile` (0..100) |
| `--out <файл>`    | session.lsf   | имя LSF-файла |
| `--help`, `-h`    | —             | справка и выход |

**Коды возврата:** `0` — успешное завершение (в т.ч. по Ctrl+C);
`1` — ошибка открытия устройства/файла LSF или обрыв приёма/записи
во время сессии;
`2` — неверные аргументы (не заданы `--freq`/`--rate`, N не степень двойки и т.п.).

Методы агрегации (`--agg`):

- `mean` — бескогерентное усреднение **мощностей**: среднее арифметическое
  мощностей (квадратов линейных магнитуд) по M кадрам, затем перевод
  мощности в дБ (`10·log10`);
- `maxhold` — поэлементный максимум линейных магнитуд за окно;
- `percentile` — k-й перцентиль по дБ-спектрам за окно (k — `--pct`);
  хранит все спектры окна в памяти (~`accum × rate × 4` байт; при
  N=32768, rate=2.048 МГц и accum=10 с — ~80 МБ).

Усиление тюнера: **AGC** (авто). Фиксированное усиление, ppm и индекс
устройства пока задаются только defaults в `SdrConfig` (`src\SdrSource.h`).

## Остановка и sidecar

- Каждая строка агрегата дописывается и **сразу flush**'ится на диск —
  при обрыве уже записанные данные сохраняются.
- Ctrl+C (или SIGTERM) — штатное завершение: дописывается частичная строка
  (если в текущем окне уже были кадры; в sidecar помечается полями
  `last_row_partial` / `last_row_frames` / `last_row_duration_ms`),
  пишется sidecar `<имя>.json`, устройство закрывается.
- **Важно:** не завершайте процесс жёстко (TerminateProcess / «Снять
  задачу» с принуждением) во время USB-передачи — можно «повесить»
  endpoint устройства (ошибки libusb −7/−9, вплоть до отключения с шины).
  Используйте только Ctrl+C.
- Sidecar пишется **только при штатном закрытии**; при жёстком kill его
  не будет.

Поля sidecar `.json`: `format`, `version`, `generator`, `byte_order`,
`data_type`, `units`, `bin_order`, `header_size_bytes`, `row_size_bytes`,
`rows_written`, `center_freq_hz`, `sample_rate_hz`, `fft_size`,
`accumulation_ms`, `agg_type`, `agg_name`, `start_time_unix_ms`,
`device_index`, `gain_db`, `agc`, `ppm_correction`, `antenna_info`,
`binary_file`; при `agg_type = 2` присутствует также `percentile`
(значение квантиля); если последняя строка получена из неполного окна
(остановка прервала накопление), присутствуют `last_row_partial`,
`last_row_frames`, `last_row_duration_ms`.

## Формат LSF v1

Бинарный, append-only, **Little-Endian**, без трейлера — число строк
определяется по физическому размеру файла.

Полная спецификация формата — в файле **[LSF_SPEC.md](LSF_SPEC.md)**.

### Заголовок — 64 байта

| Смещение | Размер | Поле                | Тип / значение |
|----------|--------|---------------------|----------------|
| 0        | 4      | `magic`             | `"LSF1"` |
| 4        | 4      | `version`           | u32 = 1 |
| 8        | 8      | `center_freq_hz`    | u64 |
| 16       | 8      | `sample_rate_hz`    | u64 |
| 24       | 4      | `fft_size`          | u32 (N) |
| 28       | 4      | `accumulation_ms`   | u32 |
| 32       | 4      | `agg_type`          | u32: 0=Mean, 1=MaxHold, 2=Percentile |
| 36       | 4      | `reserved_1`        | = 0 |
| 40       | 8      | `start_time_unix_ms`| u64 (Unix-время, мс) |
| 48       | 16     | `reserved_2`        | = 0 |

Python-структура заголовка: `struct.unpack_from('<4sIQQIII4xQ16s', d, 0)`.

Значение `pct` для `agg_type=2` в заголовке не предусмотрено — оно есть
только в sidecar `.json`.

### Тело

- непрерывный поток `float32` (значения в дБ, нижний пол −160 дБ);
- строка = `fft_size × 4` байт (при N=32768 — 131072 байта);
- порядок бинов — **fftshift**: элемент 0 — граница −fs/2, элемент N/2 — DC,
  далее до +fs/2;
- частота бина i: `(i − N/2) × sample_rate_hz / N` (Гц от несущей).

### Чтение из Python (stdlib)

```python
import struct, array

with open('session.lsf', 'rb') as f:
    d = f.read()

magic, ver, cf, sr, n, acc_ms, agg, t0 = \
    struct.unpack_from('<4sIQQIII4xQ', d, 0)

half = n // 2
rows = (len(d) - 64) // (n * 4)

# первая строка: float32-дБ, порядок fftshift
row = array.array('f')
row.frombytes(d[64:64 + n * 4])

# пик первой строки (игнорируя DC и левый край)
mx = max(range(1, half), key=lambda i: row[i])
print('rows:', rows)
print('peak:', round((mx - half) * sr / n / 1e3, 3), 'kHz,',
      round(row[mx], 2), 'dB')
```

### Проверка файла

```powershell
python check_lsf.py session.lsf
```

Выводит поля заголовка, число строк (по размеру файла), пик и края первой
строки, min/max.

## Замечания

- Разрешение спектра: `fs / N` (при 2.048 МГц и N=32768 — 62.5 Гц/бин);
  кадр длится `N / fs` ≈ 16 мс.
- Раскладка спектра до fftshift: бин 0 — DC, бины 1..N/2 — положительные
  частоты, N/2+1..N-1 — отрицательные (`FftAnalyzer::binFrequency`);
  в файл строка пишется уже с fftshift.
- Уровни в дБ: 20·log10(|X|/N), нижний пол −160 дБ.
- При DUMP_MODE библиотека ExactFFT создаёт каталог `VS_C.dump` в текущем
  каталоге (штатное поведение ExactFFT).
- Если consumer не успевает за RTL-SDR, старые отсчёты вытесняются
  (счётчик — `SdrSource::bytesDropped`). При переполнении кольца
  содержимое кадра может быть не только устаревшим, но и частично
  перезаписанным свежими отсчётами.
- В заголовок LSF и во все частотные вычисления попадает **фактическая**
  частота дискретизации (`rtlsdr_get_sample_rate()`), которая может
  отличаться от запрошенной из-за квантования тюнера (о расхождении
  программа печатает предупреждение).
- Повторный запуск с тем же `--out` завершается ошибкой, если целевой
  файл уже существует и не пуст, — защита от затирания предыдущей сессии.
- Консольная выдача — UTF-8; программа сама вызывает
  `SetConsoleOutputCP(65001)`, ручной `chcp 65001` не нужен.
