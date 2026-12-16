/*----------------------------------------------------------------------+
|  filename:   LsfWriter.cpp                                            |
|----------------------------------------------------------------------- |
|  author:     Згода Алексей Викторович (UB3DXV)                         |
|  purpose:    Запись файла формата LSF v1                               |
|                                                                       |
|  Формат (спецификация v1):                                            |
|   - бинарный, append-only, Little-Endian (x86/ARM - нативный порядок);|
|   - заголовок 64 байта: magic "LSF1", version, center_freq_hz,        |
|     sample_rate_hz, fft_size, accumulation_ms, agg_type,              |
|     reserved_1, start_time_unix_ms, reserved_2[16];                   |
|   - тело: непрерывный поток float32 (дБ), строка = fft_size * 4 байт, |
|     порядок бинов fftshift (от -fs/2 до +fs/2);                       |
|   - трейлера нет: число строк = (размер - 64) / (fft_size * 4);       |
|   - sidecar .json (то же имя, расширение .json) содержит расширенную   |
|     метаинформацию и пишется при close().                             |
+----------------------------------------------------------------------*/

//- 64-битные файловые смещения на 32-битных системах (файлы > 2 ГБ):
//- должно быть определено ДО включения любых заголовков
#if !defined(_WIN32) && !defined(_FILE_OFFSET_BITS)
#define _FILE_OFFSET_BITS 64
#endif

#include "LsfWriter.h"

#include <cinttypes>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <vector>

LsfWriter::LsfWriter()
    : startUnixMs_(0)
    , rowsWritten_(0)
    , lastRowPartial_(false)
    , lastRowFrames_(0)
    , lastRowDurationMs_(0)
    , file_(NULL)
{
}

LsfWriter::~LsfWriter()
{
    close();
}

//------------------------------------------------------------------------------
//- Создание файла и запись 64-байтного заголовка.
//- Поля копируются через memcpy: целевая платформа (x86/ARM Windows)
//- использует little-endian, как требует спецификация.
//------------------------------------------------------------------------------
bool LsfWriter::open(const std::string& path, const LsfConfig& cfg)
{
    //- Валидация параметров по спеке LSF v1 (§10): не допускаем заголовок,
    //- по которому читатель поделит на 0 или не сможет интерпретировать
    if(cfg.fftSize < 64 || (cfg.fftSize & (cfg.fftSize - 1)) != 0)
    {
        lastError_ = "fft_size должен быть степенью двойки >= 64";
        return false;
    }
    if(cfg.sampleRateHz == 0)
    {
        lastError_ = "sample_rate_hz должен быть > 0";
        return false;
    }
    if(cfg.accumulationMs == 0)
    {
        lastError_ = "accumulation_ms должен быть > 0";
        return false;
    }
    if(cfg.aggType > 2)
    {
        lastError_ = "agg_type вне диапазона 0..2";
        return false;
    }

    //- Защита от затирания предыдущей сессии: непустой файл не трогаем.
    //- 64-битный размер: на Windows ftell()/long - 32-битные, и файл
    //- больше 2 ГБ (долгие сессии) был бы ошибочно признан пустым.
    //- На POSIX - fseeko/ftello (+ _FILE_OFFSET_BITS=64 выше).
    FILE* probe = fopen(path.c_str(), "rb");
    if(probe != NULL)
    {
#ifdef _WIN32
        _fseeki64(probe, 0, SEEK_END);
        long long sz = _ftelli64(probe);
#else
        fseeko(probe, 0, SEEK_END);
        long long sz = (long long)ftello(probe);
#endif
        fclose(probe);
        if(sz > 0)
        {
            lastError_ = "файл уже существует и не пуст: " + path +
                         " (укажите другое имя --out или удалите файл)";
            return false;
        }
    }

    cfg_   = cfg;
    path_  = path;
    lastError_.clear();
    sidecarPath_.clear();

    FILE* f = fopen(path.c_str(), "wb");
    if(f == NULL)
    {
        lastError_ = "не удалось создать файл " + path;
        return false;
    }
    file_ = f;

    startUnixMs_ = (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();

    unsigned char hdr[HEADER_SIZE];
    memset(hdr, 0, HEADER_SIZE);                       // reserved - нули

    memcpy(hdr + 0,  "LSF1", 4);                       // 0:  magic
    uint32_t version = 1;                              // 4:  version
    memcpy(hdr + 4,  &version,            4);
    memcpy(hdr + 8,  &cfg_.centerFreqHz,  8);          // 8:  center_freq_hz
    memcpy(hdr + 16, &cfg_.sampleRateHz,  8);          // 16: sample_rate_hz
    memcpy(hdr + 24, &cfg_.fftSize,       4);          // 24: fft_size
    memcpy(hdr + 28, &cfg_.accumulationMs,4);          // 28: accumulation_ms
    memcpy(hdr + 32, &cfg_.aggType,       4);          // 32: agg_type
                                                       // 36: reserved_1 = 0
    memcpy(hdr + 40, &startUnixMs_,       8);          // 40: start_time_unix_ms
                                                       // 48: reserved_2[16] = 0

    if(fwrite(hdr, 1, HEADER_SIZE, (FILE*)file_) != HEADER_SIZE)
    {
        lastError_ = "ошибка записи заголовка " + path;
        fclose((FILE*)file_); file_ = NULL;
        return false;
    }
    fflush((FILE*)file_);

    rowsWritten_ = 0;
    lastRowPartial_ = false;
    lastRowFrames_ = 0;
    lastRowDurationMs_ = 0;
    return true;
}

//------------------------------------------------------------------------------
//- Одна строка: fftshift + float32, немедленный flush (append-only,
//- устойчивость к обрыву: данные остаются на диске).
//------------------------------------------------------------------------------
bool LsfWriter::writeRow(const double* magDb, int N)
{
    if(file_ == NULL)
    {
        lastError_ = "файл LSF не открыт";
        return false;
    }
    if(N != (int)cfg_.fftSize)
    {
        lastError_ = "размер строки не совпадает с fft_size заголовка";
        return false;
    }

    //- fftshift: out[i] = in[(i + N/2) % N];
    //- out[0] - бин N/2 (частота -fs/2), out[N/2] - DC, out[N-1] - -fs/2 + 1 бин
    const int half = N / 2;
    std::vector<float> row((size_t)N);
    for(int i = 0; i < N; ++i)
        row[(size_t)i] = (float)magDb[(i + half) % N];

    size_t wn = fwrite(row.data(), sizeof(float), (size_t)N, (FILE*)file_);
    if(wn != (size_t)N)
    {
        lastError_ = "ошибка записи строки в " + path_;
        return false;
    }
    fflush((FILE*)file_);
    ++rowsWritten_;
    return true;
}

//------------------------------------------------------------------------------
//- Отметка: последняя записанная строка получена из неполного окна
//- (накопление прервано остановкой). Факт уходит в sidecar .json.
//------------------------------------------------------------------------------
void LsfWriter::markLastRowPartial(uint64_t frames, uint64_t durationMs)
{
    lastRowPartial_   = true;
    lastRowFrames_    = frames;
    lastRowDurationMs_ = durationMs;
}

//------------------------------------------------------------------------------
//- Закрытие: flush + sidecar .json (то же имя, расширение .json)
//------------------------------------------------------------------------------
void LsfWriter::close()
{
    if(file_ != NULL)
    {
        fflush((FILE*)file_);
        fclose((FILE*)file_);
        file_ = NULL;
        writeSidecar();
    }
}

//- Экранирование строки для JSON
static void jsonWriteString(FILE* f, const std::string& s)
{
    fputc('"', f);
    for(size_t i = 0; i < s.size(); ++i)
    {
        char c = s[i];
        if(c == '"' || c == '\\')
            fprintf(f, "\\%c", c);
        else if((unsigned char)c >= 0x20)
            fputc(c, f);
        // управляющие символы пропускаем
    }
    fputc('"', f);
}

//- Имя sidecar: заменить расширение у бинарного файла на .json
static std::string sidecarName(const std::string& path)
{
    size_t sep = path.find_last_of("\\/");
    size_t dot = path.find_last_of('.');
    if(dot != std::string::npos && (sep == std::string::npos || dot > sep))
        return path.substr(0, dot) + ".json";
    return path + ".json";
}

bool LsfWriter::writeSidecar()
{
    sidecarPath_ = sidecarName(path_);

    //- Имя бинарного файла без каталога (для поля binary_file)
    size_t sep = path_.find_last_of("\\/");
    std::string baseName = (sep == std::string::npos)
                         ? path_ : path_.substr(sep + 1);

    const char* aggName = (cfg_.aggType == 0) ? "mean"
                        : (cfg_.aggType == 1) ? "max_hold"
                        : (cfg_.aggType == 2) ? "percentile" : "unknown";

    FILE* f = fopen(sidecarPath_.c_str(), "wb");
    if(f == NULL)
    {
        lastError_ = "не удалось создать sidecar " + sidecarPath_;
        return false;
    }

    fprintf(f, "{\n");
    fprintf(f, "  \"format\": \"LSF\",\n");
    fprintf(f, "  \"version\": 1,\n");
    fprintf(f, "  \"generator\": \"radio_solarography\",\n");
    fprintf(f, "  \"byte_order\": \"little_endian\",\n");
    fprintf(f, "  \"data_type\": \"float32\",\n");
    fprintf(f, "  \"units\": \"dB\",\n");
    fprintf(f, "  \"bin_order\": \"fftshift (-fs/2 .. +fs/2)\",\n");
    fprintf(f, "  \"header_size_bytes\": %u,\n", HEADER_SIZE);
    fprintf(f, "  \"row_size_bytes\": %u,\n", cfg_.fftSize * 4u);
    fprintf(f, "  \"rows_written\": %" PRIu64 ",\n", rowsWritten_);
    if(lastRowPartial_)
        fprintf(f, "  \"last_row_partial\": true,\n"
                   "  \"last_row_frames\": %" PRIu64 ",\n"
                   "  \"last_row_duration_ms\": %" PRIu64 ",\n",
                lastRowFrames_, lastRowDurationMs_);
    fprintf(f, "  \"center_freq_hz\": %" PRIu64 ",\n", cfg_.centerFreqHz);
    fprintf(f, "  \"sample_rate_hz\": %" PRIu64 ",\n", cfg_.sampleRateHz);
    fprintf(f, "  \"fft_size\": %u,\n", cfg_.fftSize);
    fprintf(f, "  \"accumulation_ms\": %u,\n", cfg_.accumulationMs);
    fprintf(f, "  \"agg_type\": %u,\n", cfg_.aggType);
    fprintf(f, "  \"agg_name\": \"%s\",\n", aggName);
    if(cfg_.aggType == 2)
        fprintf(f, "  \"percentile\": %u,\n", cfg_.percentile);
    fprintf(f, "  \"start_time_unix_ms\": %" PRIu64 ",\n", startUnixMs_);
    fprintf(f, "  \"device_index\": %u,\n", cfg_.deviceIndex);
    fprintf(f, "  \"gain_db\": %d,\n", cfg_.gainDb);
    fprintf(f, "  \"agc\": %s,\n", cfg_.gainDb < 0 ? "true" : "false");
    fprintf(f, "  \"ppm_correction\": %d,\n", cfg_.ppmCorrection);
    fprintf(f, "  \"antenna_info\": ");
    jsonWriteString(f, cfg_.antennaInfo);
    fprintf(f, ",\n");
    fprintf(f, "  \"binary_file\": ");
    jsonWriteString(f, baseName);
    fprintf(f, "\n}\n");

    fclose(f);
    return true;
}