/*----------------------------------------------------------------------+
 |  filename:   SdrSource.h                                             |
 |--------------------------------------------------------------------- |
 |  author:     Згода Алексей Викторович (UB3DXV)                       |
 |  purpose:    Захват комплексных IQ-отсчётов с RTL-SDR (librtlsdr)    |
 +----------------------------------------------------------------------*/

#ifndef _sdrsource_h
#define _sdrsource_h

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// Непрозрачный тип устройства из rtl-sdr.h (определение в .cpp)
struct rtlsdr_dev;

//---------------------------------------------
//- Конфигурация захвата RTL-SDR
//---------------------------------------------
struct SdrConfig {
    uint32_t deviceIndex   = 0;          // Индекс устройства (см. rtlsdr_get_device_count)
    uint64_t centerFreqHz  = 100000000;  // несущая частота, Гц
    uint32_t sampleRateHz  = 2048000;    // частота дискретизации комплексного IQ, Гц
    int      gainDb        = -1;         // усиление тюнера, дБ; < 0 - автоматика (AGC)
    int      ppmCorrection = 0;          // поправка на смещение кварца, ppm
};

//---------------------------------------------
//- Источник IQ-данных RTL-SDR
//-
//- Отдельный поток-читалка непрерывно вытягивает данные из
//- rtlsdr_read_sync() и складывает их в безголовый (overwrite)
//- кольцевой буфер. Потребитель забирает целые кадры via readFrame().
//- Формат кадра: чередующиеся байты I/Q (uint8), как отдаёт librtlsdr.
//-
//- ВНИМАНИЕ: политика «вытеснять старые» означает, что при переполнении
//- кольца (потребитель не успевает) содержимое отданного кадра может быть
//- не только устаревшим, но и частично перезаписанным свежими отсчётами.
//- Если такой перегон произошёл во время readFrame(), tail_ догоняет head_
//- (повторного чтения не будет), а потерянные байты учитываются в
//- bytesDropped().
//---------------------------------------------
class SdrSource {
public:
    // Размер кольцевого буфера, байт (степень двойки).
    // 8 МиБ ~ 0.8 с комплексных отсчётов при 2.048 МВыб/с.
    static const size_t RING_CAPACITY = 1u << 23;

    SdrSource();
    ~SdrSource();

    // Открыть устройство и настроить по cfg.
    // Возвращает true при успехе; подробность ошибки - в lastError().
    bool open(const SdrConfig& cfg);

    // Остановить поток-читалку и закрыть устройство.
    void close();

    // Прочитать один кадр из nComplex комплексных отсчётов
    // (2 * nComplex байт чередующихся I/Q) в буфер dst.
    // Возвращает false по таймауту / остановке / ошибке.
    bool readFrame(uint8_t* dst, size_t nComplex, int timeoutMs = 3000);

    bool     isRunning()     const { return running_.load(std::memory_order_acquire); }
    // true, если поток-читалка завершился из-за ошибки чтения устройства
    bool     readerFailed()  const { return readerFailed_.load(std::memory_order_acquire); }
    uint64_t framesDelivered() const { return framesDelivered_; }
    uint64_t bytesDropped()   const { return bytesDropped_.load(std::memory_order_relaxed); }
    // Возвращает копию под мьютексом: lastError_ может писаться потоком-читалкой
    std::string lastError() const
    {
        std::lock_guard<std::mutex> lk(errMtx_);
        return lastError_;
    }

    // Фактически выставленная частота (после open()), Гц
    uint64_t actualCenterFreqHz() const { return actualCenterFreq_; }
    // Фактическая частота дискретизации (после open()), Гц;
    // может отличаться от запрошенной из-за квантования тюнера
    uint32_t actualSampleRateHz() const { return actualSampleRate_; }

private:
    void readerLoop();
    void pushData(const uint8_t* data, size_t n);
    void setError(const std::string& msg);

    struct rtlsdr_dev* dev_;

    std::vector<uint8_t> ring_;        // кольцевой буфер (размер = RING_CAPACITY)
    alignas(64) std::atomic<size_t> head_;   // сколько байт записано (суммарно)
    alignas(64) std::atomic<size_t> tail_;   // сколько байт прочитано (суммарно)

    std::atomic<bool> running_;
    std::atomic<bool> stopRequested_;
    std::atomic<bool> readerFailed_;          // ошибка потока-читалки (после setError!)
    std::atomic<uint64_t> bytesDropped_;
    uint64_t framesDelivered_;

    std::thread reader_;
    SdrConfig   cfg_;
    uint64_t    actualCenterFreq_;
    uint32_t    actualSampleRate_;
    std::string lastError_;
    mutable std::mutex errMtx_;               // защищает lastError_
};

#endif