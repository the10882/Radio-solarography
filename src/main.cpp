/*----------------------------------------------------------------------+
|  filename:   main.cpp                                                 |
|----------------------------------------------------------------------- |
|  author:     Згода Алексей Викторович (UB3DXV)                         |
|  purpose:    Запись спектральных сессий RTL-SDR в формат LSF v1.      |
|              Единственный режим работы программы.                     |
|                                                                       |
|  Обязательные параметры:                                              |
|     --freq <Гц>   средняя (несущая) частота                           |
|     --rate <Гц>   частота дискретизации IQ                            |
|   Без обоих параметров запуск отклоняется.                            |
|                                                                       |
|  Опции:                                                               |
|     --accum <сек>    время накопления одной строки (по умолчанию 10)  |
|     --fft-size <n>   размер FFT N, степень двойки (по умолчанию 32768)|
|     --agg <метод>    mean | maxhold | percentile (по умолчанию maxhold)|
|     --pct <n>        процентиль для --agg percentile (по умолчанию 50)|
|     --out <файл>     имя LSF-файла (по умолчанию session.lsf)         |
|                                                                       |
|  Остановка записи: Ctrl+C (sidecar .json пишется при закрытии).       |
+----------------------------------------------------------------------*/

#include <atomic>
#include <chrono>
#include <cerrno>
#include <cinttypes>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "FftAnalyzer.h"
#include "LsfWriter.h"
#include "SdrSource.h"
#include "SpectrumAggregator.h"

//---------------------------------------------
//- Минимальное объявление API консоли (без <windows.h>,
//- чтобы не тянуть его макросы). Переключает кодовую
//- страницу ВЫВОДА консоли на UTF-8, чтобы кириллица
//- в PowerShell/CMD отображалась корректно без ручного
//- "chcp 65001". Если консоли нет (вывод перенаправлен) -
//- просто возвращает ошибку, что нас не волнует.
//- На Linux не нужно: терминал уже работает в UTF-8.
//---------------------------------------------
#ifdef _WIN32
extern "C" int __stdcall SetConsoleOutputCP(unsigned int codePage);
#endif

//---------------------------------------------
//- Константы задачи
//---------------------------------------------
static const int FFT_COS_TW = BLACKMAN_HARRIS_92dbPS; // окно ExactFFT

static std::atomic<bool> g_stop(false);
void onSignal(int) { g_stop.store(true); }

//---------------------------------------------
//- Печать справки
//---------------------------------------------
void printUsage(const char* exe)
{
    printf("Radio-solarography: запись спектральных сессий в формате LSF v1\n\n");
    printf("Использование: %s --freq <Гц> --rate <Гц> [опции]\n\n", exe);
    printf("  --freq <Гц>       средняя частота (ОБЯЗАТЕЛЬНО)\n");
    printf("  --rate <Гц>       частота дискретизации IQ (ОБЯЗАТЕЛЬНО)\n");
    printf("  --accum <сек>     время накопления одной строки (по умолчанию 10)\n");
    printf("  --fft-size <n>    размер FFT N, степень двойки (по умолчанию 32768)\n");
    printf("  --agg <метод>     усреднение: mean | maxhold | percentile\n");
    printf("                    (по умолчанию maxhold)\n");
    printf("  --pct <n>         процентиль для --agg percentile (по умолчанию 50)\n");
    printf("  --out <файл>      имя LSF-файла (по умолчанию session.lsf)\n");
    printf("\nОстановка записи: Ctrl+C. Sidecar <имя>.json создаётся при закрытии.\n");
}

//---------------------------------------------
//- Строгий разбор целого беззнакового аргумента:
//- пустая строка, знак, лишний хвост, переполнение -
//- ошибка (strtoull() молча принял бы "-8" как 2^64-8).
//---------------------------------------------
static bool parseU64(const char* s, uint64_t* out)
{
    if(s == NULL || *s == '\0' || *s == '-' || *s == '+')
        return false;
    char* end = NULL;
    errno = 0;
    unsigned long long v = strtoull(s, &end, 10);
    if(errno != 0 || end == s || *end != '\0')
        return false;
    *out = (uint64_t)v;
    return true;
}

//- Строгий разбор вещественного аргумента (аналогично parseU64)
static bool parseDouble(const char* s, double* out)
{
    if(s == NULL || *s == '\0')
        return false;
    char* end = NULL;
    errno = 0;
    double v = strtod(s, &end);
    if(errno != 0 || end == s || *end != '\0')
        return false;
    *out = v;
    return true;
}

//---------------------------------------------
//- main: разбор параметров -> открытие SDR -> запись LSF до Ctrl+C
//---------------------------------------------
int main(int argc, char* argv[])
{
#ifdef _WIN32
    //- Кодировка консоли - UTF-8 (иначе кириллица в PS/CMD - абракадабра)
    SetConsoleOutputCP(65001); // CP_UTF8
#endif

    SdrConfig   cfg;
    bool        haveFreq   = false;
    bool        haveRate   = false;
    double      accumSec   = 10.0;     // время накопления строки, с
    int         fftN       = 32768;    // размер FFT
    int         aggType    = 1;        // 0 = Mean, 1 = MaxHold, 2 = Percentile
    uint32_t    percentile = 50;       // процентиль для aggType == 2
    std::string lsfPath    = "session.lsf";

    //- Разбор аргументов командной строки
    for(int i = 1; i < argc; ++i)
    {
        std::string arg = argv[i];
        auto next = [&]() -> const char* {
            if(i + 1 >= argc) { printf("Ошибка: для %s нужен аргумент\n", arg.c_str()); exit(2); }
            return argv[++i];
        };
        if(arg == "--freq")
        {
            if(!parseU64(next(), &cfg.centerFreqHz))
            {
                printf("Ошибка: --freq должен быть неотрицательным целым числом (Гц)\n");
                return 2;
            }
            haveFreq = true;
        }
        else if(arg == "--rate")
        {
            uint64_t v = 0;
            if(!parseU64(next(), &v) || v == 0 || v > 0xFFFFFFFFull)
            {
                printf("Ошибка: --rate должен быть целым числом 1..4294967295 Гц\n");
                return 2;
            }
            cfg.sampleRateHz = (uint32_t)v;
            haveRate = true;
        }
        else if(arg == "--accum")
        {
            if(!parseDouble(next(), &accumSec))
            {
                printf("Ошибка: --accum должен быть вещественным числом (сек)\n");
                return 2;
            }
        }
        else if(arg == "--fft-size")
        {
            uint64_t v = 0;
            if(!parseU64(next(), &v))
            {
                printf("Ошибка: --fft-size должен быть целым числом\n");
                return 2;
            }
            //- Кадр 2*N байт не может быть больше кольцевого буфера приёма
            if(v < 64 || 2ull * v > (uint64_t)SdrSource::RING_CAPACITY)
            {
                printf("Ошибка: --fft-size должен быть >= 64, кадр 2*N - "
                       "не больше кольцевой буфера (%" PRIu64 " бинов максимум)\n",
                       (uint64_t)SdrSource::RING_CAPACITY / 2);
                return 2;
            }
            fftN = (int)v;
        }
        else if(arg == "--agg")
        {
            std::string v = next();
            if     (v == "mean")       aggType = 0;
            else if(v == "maxhold")    aggType = 1;
            else if(v == "percentile") aggType = 2;
            else
            {
                printf("Ошибка: --agg принимает mean | maxhold | percentile\n");
                return 2;
            }
        }
        else if(arg == "--pct")
        {
            uint64_t v = 0;
            if(!parseU64(next(), &v) || v > 100)
            {
                printf("Ошибка: --pct должен быть целым числом 0..100\n");
                return 2;
            }
            percentile = (uint32_t)v;
        }
        else if(arg == "--out")      lsfPath    = next();
        else if(arg == "--help" || arg == "-h") { printUsage(argv[0]); return 0; }
        else
        {
            printf("Неизвестная опция: %s\n", arg.c_str());
            printUsage(argv[0]);
            return 2;
        }
    }

    //- Обязательные параметры
    if(!haveFreq)
    {
        fprintf(stderr, "Ошибка: не задана средняя частота (--freq <Гц>)\n\n");
        printUsage(argv[0]);
        return 2;
    }
    if(!haveRate)
    {
        fprintf(stderr, "Ошибка: не задана частота дискретизации (--rate <Гц>)\n\n");
        printUsage(argv[0]);
        return 2;
    }

    //- Проверка значений
    //- librtlsdr принимает частоту как uint32: выше - молчаливое усечение
    if(cfg.centerFreqHz > 0xFFFFFFFFull)
    {
        fprintf(stderr, "Ошибка: --freq вне диапазона librtlsdr (макс. 4294967295 Гц)\n");
        return 2;
    }
    if(fftN < 64 || (fftN & (fftN - 1)) != 0)
    {
        fprintf(stderr, "Ошибка: --fft-size должен быть степенью двойки (>= 64)\n");
        return 2;
    }
    if(percentile > 100)
    {
        fprintf(stderr, "Ошибка: --pct должен быть в диапазоне 0..100\n");
        return 2;
    }

    //- Окно накопления: не менее 1 мс (иначе пустой цикл без сна и
    //- без записей) и без переполнения uint32 в миллисекундах
    if(accumSec <= 0.0 || accumSec * 1000.0 > 4294967295.0)
    {
        fprintf(stderr, "Ошибка: --accum должен быть положительным\n");
        return 2;
    }
    const uint32_t accumMs = (uint32_t)(accumSec * 1000.0);
    if(accumMs < 1)
    {
        fprintf(stderr, "Ошибка: --accum слишком мал: минимум 1 мс\n");
        return 2;
    }
    const char*    aggNames[3] = { "Mean", "MaxHold", "Percentile" };

    //- Реакция на Ctrl+C / Ctrl+Break (SIGBREAK - стандартная клавиша
    //- остановки консольных приложений Windows; без неё процесс,
    //- получивший Ctrl+Break, аварийно завершается без sidecar .json).
    //- На Linux SIGBREAK отсутствует: достаточно SIGINT (Ctrl+C) и SIGTERM.
    signal(SIGINT,    onSignal);
#ifdef _WIN32
    signal(SIGBREAK,  onSignal);
#endif
    signal(SIGTERM,   onSignal);

    //- Открытие источника
    SdrSource sdr;
    printf("Открываю RTL-SDR: index=%u, f=%" PRIu64 " Гц, fs=%u Гц, gain=%s, ppm=%d\n",
           cfg.deviceIndex, cfg.centerFreqHz, cfg.sampleRateHz,
           cfg.gainDb < 0 ? "AGC" : "", cfg.ppmCorrection);

    if(!sdr.open(cfg))
    {
        fprintf(stderr, "ОШИБКА: %s\n", sdr.lastError().c_str());
        return 1;
    }

    double centerHz = (double)sdr.actualCenterFreqHz();
    if(centerHz != (double)cfg.centerFreqHz)
        printf("Внимание: фактически выставленная частота %.6f МГц (квантование PLL)\n",
               centerHz / 1e6);

    //- Фактическая частота дискретизации тоже квантуется тюнером:
    //- в LSF-заголовок и все частотные вычисления берём её
    uint32_t rateHz = sdr.actualSampleRateHz();
    if(rateHz == 0)
        rateHz = cfg.sampleRateHz;   //- подстраховка: API вернул 0
    if(rateHz != cfg.sampleRateHz)
        printf("Внимание: фактически выставленная частота дискретизации %u Гц "
               "(квантование тюнера)\n", rateHz);

    //- Создание LSF-файла (заголовок 64 байта)
    LsfConfig wc;
    wc.centerFreqHz   = (uint64_t)centerHz;
    wc.sampleRateHz   = rateHz;
    wc.fftSize        = (uint32_t)fftN;
    wc.accumulationMs = accumMs;
    wc.aggType        = (uint32_t)aggType;
    wc.percentile     = percentile;
    wc.gainDb         = cfg.gainDb;
    wc.ppmCorrection  = cfg.ppmCorrection;
    wc.deviceIndex    = cfg.deviceIndex;

    LsfWriter writer;
    if(!writer.open(lsfPath, wc))
    {
        fprintf(stderr, "ОШИБКА: %s\n", writer.lastError().c_str());
        return 1;
    }

    double resolutionHz = (double)rateHz / (double)fftN;
    printf("Запись LSF v1: %s\n", lsfPath.c_str());
    printf("FFT: N=%d, окно BLACKMAN_HARRIS_92dB, разрешение %.4f Гц/бин, "
           "кадр = %.2f мс\n",
           fftN, resolutionHz, 1000.0 * fftN / (double)rateHz);
    printf("Строка = %u мс накопления, усреднение: %s", accumMs, aggNames[aggType]);
    if(aggType == 2)
        printf(" (%u-й процентиль)", percentile);
    printf("; Ctrl+C - остановка\n");
    if(aggType == 2)
        printf("Внимание: percentile хранит спектры окна в памяти (~%.0f МБ)\n",
               accumSec * (double)rateHz * 4.0 / 1e6);
    printf("\n");
    //- Основной цикл: окно накопления -> агрегат -> строка LSF
    std::unique_ptr<FftAnalyzer> analyzer;
    try
    {
        analyzer.reset(new FftAnalyzer(fftN, FFT_COS_TW));
    }
    catch(const std::exception& e)
    {
        fprintf(stderr, "Ошибка инициализации FFT: %s\n", e.what());
        return 1;
    }
    std::vector<uint8_t> iq((size_t)fftN << 1);
    std::vector<double>  magDb((size_t)fftN);
    std::vector<double>  rowDb((size_t)fftN);

    SpectrumAggregator agg(fftN, aggType, percentile);

    uint64_t windowNo = 0;
    int      exitCode = 0;    //- 1 - обрыв приёма/записи (см. коды возврата)
    while(!g_stop.load(std::memory_order_acquire))
    {
        //- Граница окна накопления
        auto tWinStart = std::chrono::steady_clock::now();
        auto tWinEnd = tWinStart + std::chrono::milliseconds(accumMs);

        agg.reset();
        uint64_t frames = 0;
        bool ioError = false;
        while(!g_stop.load(std::memory_order_acquire) &&
              std::chrono::steady_clock::now() < tWinEnd)
        {
            if(!sdr.readFrame(iq.data(), (size_t)fftN))
            {
                if(g_stop.load(std::memory_order_acquire))
                    break;
                if(sdr.readerFailed())
                    fprintf(stderr, "Ошибка приёма данных: %s\n", sdr.lastError().c_str());
                else
                    fprintf(stderr, "Таймаут приёма данных от RTL-SDR\n");
                ioError = true;
                break;
            }
            analyzer->processIQ(iq.data(), (size_t)fftN, magDb.data());
            agg.add(magDb.data());
            ++frames;
        }
        if(ioError)
        {
            exitCode = 1;
            break;
        }

        //- Окно прервано командой остановки ДО истечения tWinEnd:
        //- строка будет неполной - помечаем это для sidecar .json
        //- (иначе читатель принял бы её за полное accumulation_ms окно)
        bool partialWindow = !g_stop.load(std::memory_order_acquire) ? false :
                             (std::chrono::steady_clock::now() < tWinEnd);

        if(agg.count() > 0)
        {
            agg.result(rowDb.data());
            if(!writer.writeRow(rowDb.data(), fftN))
            {
                fprintf(stderr, "ОШИБКА записи LSF: %s\n", writer.lastError().c_str());
                exitCode = 1;
                break;
            }
            ++windowNo;

            //- Неполная последняя строка (остановка прервала окно) -
            //- факт и её длительность уходят в sidecar
            if(partialWindow)
            {
                uint64_t durMs = (uint64_t)std::chrono::duration_cast<
                    std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - tWinStart).count();
                writer.markLastRowPartial(frames, durMs);
            }

            //- Краткий отчёт по строке: пик по ВСЕЙ полосе (исключая
            //- DC, соседние с ней бины 1 и N-1 и бины Найквиста N/2);
            //- отрицательные частоты (бины N/2+1..N-1) учитываются
            int    peakBin = 2;
            double peakDb  = rowDb[2];
            for(int i = 2; i < fftN; ++i)
            {
                if(i == fftN / 2 || i == fftN - 1)
                    continue;
                if(rowDb[(size_t)i] > peakDb) { peakDb = rowDb[(size_t)i]; peakBin = i; }
            }

            //- Смещение от несущей: binFrequency сама отображает
            //- бины N/2+1..N-1 в отрицательные частоты
            double offsetHz = analyzer->binFrequency(peakBin, (double)rateHz);

            printf("строка %6" PRIu64 " | кадров: %6" PRIu64 " | пик %+.3f кГц "
                   "(абс. %.6f МГц) | %8.2f дБ\n",
                   windowNo, frames, offsetHz / 1000.0,
                   (centerHz + offsetHz) / 1e6, peakDb);
        }
    }

    //- Итоги: flush + sidecar .json, закрытие устройства
    writer.close();
    sdr.close();
    printf("\nГотово. Строк записано: %" PRIu64 ", sidecar: %s\n",
           writer.rowsWritten(), writer.sidecarPath().c_str());
    return exitCode;
}