/*----------------------------------------------------------------------+
|  filename:   LsfWriter.h                                              |
|----------------------------------------------------------------------- |
|  author:     Згода Алексей Викторович (UB3DXV)                         |
|  purpose:    Запись накопленных спектров в файл формата LSF v1         |
|              (бинарный, append-only, Little-Endian, без трейлера)      |
+----------------------------------------------------------------------*/

#ifndef _lfswriter_h
#define _lfswriter_h

#include <cstdint>
#include <string>

//---------------------------------------------
//- Параметры заголовка LSF v1 и sidecar-метаданных
//---------------------------------------------
struct LsfConfig {
    uint64_t    centerFreqHz   = 0;      // опорная частота (центр полосы), Гц
    uint64_t    sampleRateHz   = 0;      // частота дискретизации SDR, Гц
    uint32_t    fftSize        = 0;      // размер FFT (бинов в строке)
    uint32_t    accumulationMs = 0;      // время накопления одной строки, мс
    uint32_t    aggType        = 0;      // 0 = Mean, 1 = MaxHold, 2 = Percentile
    uint32_t    percentile     = 50;     // значение квантиля для aggType == 2

    // Метаданные для sidecar (.json); в бинарный файл НЕ пишутся
    int         gainDb         = -1;     // усиление тюнера, дБ (-1 = AGC)
    int         ppmCorrection  = 0;      // поправка кварца, ppm
    uint32_t    deviceIndex    = 0;      // индекс устройства RTL-SDR
    std::string antennaInfo;             // произвольная заметка об антенне/приёмнике
};

//---------------------------------------------
//- Писатель файла LSF v1.
//-
//- open()     - создаёт файл и пишет 64-байтный заголовок;
//- writeRow() - дописывает одну строку спектра (fftSize значений
//-              float32, дБ, порядок бинов fftshift: от -fs/2 до +fs/2;
//-              на входе - исходная раскладка с DC в бине 0);
//- close()    - сбрасывает данные на диск и пишет sidecar <имя>.json.
//-
//- Файл не имеет трейлера: число строк определяется из физического
//- размера файла (размер строки = fftSize * 4 байт).
//- Если процесс аварийно завершился, файл просто обрывается.
//---------------------------------------------
class LsfWriter {
public:
    static const uint32_t HEADER_SIZE = 64;

    LsfWriter();
    ~LsfWriter();

    // Создать файл path и записать заголовок.
    bool open(const std::string& path, const LsfConfig& cfg);

    // Дописать одну строку. magDb - магнитуды в дБ, N = fftSize значений,
    // исходная раскладка бинов (bin 0 - DC). Перестановка (fftshift)
    // и приведение к float32 выполняются внутри.
    bool writeRow(const double* magDb, int N);

    // Отметить последнюю записанную строку как неполную (окно
    // накопления прервано остановкой): в sidecar .json добавляются
    // поля last_row_partial / last_row_frames / last_row_duration_ms.
    void markLastRowPartial(uint64_t frames, uint64_t durationMs);

    // Сбросить буфер, закрыть бинарный файл, записать sidecar .json.
    void close();

    uint64_t        rowsWritten()      const { return rowsWritten_;    }
    const std::string& lastError()     const { return lastError_;      }
    const std::string& sidecarPath()   const { return sidecarPath_;    }

private:
    bool writeSidecar();

    std::string path_;
    std::string sidecarPath_;
    LsfConfig   cfg_;
    uint64_t    startUnixMs_;
    uint64_t    rowsWritten_;
    bool        lastRowPartial_;      // последняя строка из неполного окна
    uint64_t    lastRowFrames_;       // кадров в ней
    uint64_t    lastRowDurationMs_;   // её фактическая длительность, мс
    std::string lastError_;
    void*       file_;      // FILE*, непрозрачно для заголовка
};

#endif