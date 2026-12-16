/*----------------------------------------------------------------------+
 |  filename:   SdrSource.cpp                                           |
 |--------------------------------------------------------------------- |
 |  author:     Згода Алексей Викторович (UB3DXV)                       |
 |  purpose:    Захват комплексных IQ-отсчётов с RTL-SDR (librtlsdr)    |
 +----------------------------------------------------------------------*/

#include "SdrSource.h"

#include <rtl-sdr.h>

#include <chrono>
#include <cstring>

//----------------------------------------------------------------------
//- Кольцевой буфер: запись - поток-читалка, чтение - потребитель.
//- head_/tail_ - суммарные счётчики байтов; реальные позиции - head_ & mask.
//----------------------------------------------------------------------

SdrSource::SdrSource()
    : dev_(NULL)
    , ring_(RING_CAPACITY)
    , head_(0)
    , tail_(0)
    , running_(false)
    , stopRequested_(false)
    , readerFailed_(false)
    , bytesDropped_(0)
    , framesDelivered_(0)
    , actualCenterFreq_(0)
    , actualSampleRate_(0)
{
}

SdrSource::~SdrSource()
{
    close();
}

void SdrSource::setError(const std::string& msg)
{
    std::lock_guard<std::mutex> lk(errMtx_);
    lastError_ = msg;
}

bool SdrSource::open(const SdrConfig& cfg)
{
    //- Повторный open(): сначала корректно завершить предыдущую сессию
    //- (иначе присваивание в joinable-поток -> std::terminate)
    close();

    cfg_ = cfg;
    {
        std::lock_guard<std::mutex> lk(errMtx_);
        lastError_.clear();
    }

    //- librtlsdr принимает частоту как uint32: выше - молчаливое усечение
    if(cfg.centerFreqHz > 0xFFFFFFFFull)
    {
        setError("частота " + std::to_string(cfg.centerFreqHz) +
                 " Гц вне диапазона librtlsdr (макс. 4294967295 Гц)");
        return false;
    }

    //---- Поиск устройства
    uint32_t count = rtlsdr_get_device_count();
    if(count == 0)
    {
        setError("Устройство RTL-SDR не найдено (rtlsdr_get_device_count() == 0)");
        return false;
    }
    if(cfg.deviceIndex >= count)
    {
        setError("Индекс устройства " + std::to_string(cfg.deviceIndex) +
                 " вне диапазона [0; " + std::to_string(count - 1) + "]");
        return false;
    }

    //---- Открытие и настройка
    if(rtlsdr_open(&dev_, cfg.deviceIndex) != 0)
    {
        setError("rtlsdr_open() вернул ошибку");
        return false;
    }

    if(rtlsdr_set_center_freq(dev_, (uint32_t)cfg.centerFreqHz) != 0)
        setError("Предупреждение: rtlsdr_set_center_freq() не выполнен");

    if(rtlsdr_set_sample_rate(dev_, cfg.sampleRateHz) != 0)
    {
        rtlsdr_close(dev_); dev_ = NULL;
        setError("Не удалось выставить частоту дискретизации " +
                 std::to_string(cfg.sampleRateHz) + " Гц");
        return false;
    }

    //- Фактическая скорость выборки (тоже квантуется тюнером):
    //- используется потребителем вместо запрошенной
    uint32_t ar = rtlsdr_get_sample_rate(dev_);
    actualSampleRate_ = (ar != 0) ? ar : cfg.sampleRateHz;

    if(rtlsdr_set_freq_correction(dev_, cfg.ppmCorrection) != 0)
        setError("Предупреждение: rtlsdr_set_freq_correction() не выполнен");

    if(cfg.gainDb < 0)
    {
        // Автоматическая регулировка усиления
        rtlsdr_set_tuner_gain_mode(dev_, 0);
        rtlsdr_set_agc_mode(dev_, 1);
    }
    else
    {
        // Фиксированное усиление
        rtlsdr_set_tuner_gain_mode(dev_, 1);
        if(rtlsdr_set_tuner_gain(dev_, cfg.gainDb) != 0)
            setError("Предупреждение: rtlsdr_set_tuner_gain(" +
                     std::to_string(cfg.gainDb) + ") не выполнен");
    }

    //---- Фактическая несущая (после квантования PLL тюнером)
    actualCenterFreq_ = rtlsdr_get_center_freq(dev_);

    //---- Сброс буферов и запуск потока-читалки
    rtlsdr_reset_buffer(dev_);

    head_.store(0, std::memory_order_relaxed);
    tail_.store(0, std::memory_order_relaxed);
    stopRequested_.store(false, std::memory_order_relaxed);
    readerFailed_.store(false, std::memory_order_relaxed);
    running_.store(true, std::memory_order_release);

    reader_ = std::thread(&SdrSource::readerLoop, this);
    return true;
}

void SdrSource::close()
{
    if(running_.load(std::memory_order_acquire))
    {
        stopRequested_.store(true, std::memory_order_release);
        if(reader_.joinable())
            reader_.join();
        running_.store(false, std::memory_order_release);
    }
    if(dev_ != NULL)
    {
        rtlsdr_close(dev_);
        dev_ = NULL;
    }
}

//----------------------------------------------------------------------
//- Поток-читалка: непрерывно забирает данные из USB и складывает
//- в кольцевой буфер. При переполнении - старые отсчёты отбрасываются.
//----------------------------------------------------------------------
void SdrSource::readerLoop()
{
    const int kChunkBytes = 16384;   // ~8 мс complex-IQ при 2.048 МВыб/с
    std::vector<uint8_t> chunk(kChunkBytes);

    while(!stopRequested_.load(std::memory_order_acquire))
    {
        int nRead = 0;
        int rc = rtlsdr_read_sync(dev_, chunk.data(), kChunkBytes, &nRead);

        if(rc != 0)
        {
            if(stopRequested_.load(std::memory_order_acquire))
                break;   // нормальная остановка во время блокирующего чтения
            //- Сначала фиксируем текст ошибки, потом ставим флаг:
            //- потребитель по acquire-чтению readerFailed_ увидит
            //- корректно опубликованный lastError_
            setError("rtlsdr_read_sync() вернул код " + std::to_string(rc));
            readerFailed_.store(true, std::memory_order_release);
            break;
        }
        if(nRead > 0)
            pushData(chunk.data(), (size_t)nRead);
    }
}

//----------------------------------------------------------------------
//- Запись данных в кольцевой буфер с вытеснением старых отсчётов.
//- tail_ пишут ОБЕ стороны (продюсер при вытеснении, потребитель при
//- чтении), поэтому его продвижение выполняется через CAS-цикл:
//- ни одна сторона не «откатывает» параллельное продвижение другой.
//----------------------------------------------------------------------
void SdrSource::pushData(const uint8_t* data, size_t n)
{
    const size_t mask = RING_CAPACITY - 1;

    //- Чанк больше всего буфера: храним только последние RING_CAPACITY байт,
    //- остальные отбрасываем (иначе второй memcpy переполнил бы ring_)
    if(n > RING_CAPACITY)
    {
        bytesDropped_.fetch_add(n - RING_CAPACITY, std::memory_order_relaxed);
        data += n - RING_CAPACITY;
        n     = RING_CAPACITY;
    }

    size_t head = head_.load(std::memory_order_relaxed);
    size_t tail = tail_.load(std::memory_order_acquire);

    size_t freeSpace = RING_CAPACITY - (head - tail);
    if(n > freeSpace)
    {
        // Потребитель не успевает - вытесняем самое старое.
        // tail может параллельно продвинуть потребитель (readFrame),
        // поэтому CAS: при промахе tail перечитан и вычитаем drop заново.
        size_t drop = n - freeSpace;
        size_t cur  = tail;
        for(;;)
        {
            size_t want = cur + drop;
            if(want > head)   //- потребитель уже прочитал почти всё - не даём обогнать head
                want = head;
            if(tail_.compare_exchange_weak(cur, want, std::memory_order_release))
                break;
            //- при промахе cur == актуальное значение tail_; повтор
        }
        bytesDropped_.fetch_add(drop, std::memory_order_relaxed);
    }

    size_t pos   = head & mask;
    size_t first = (n < RING_CAPACITY - pos) ? n : (RING_CAPACITY - pos);

    memcpy(&ring_[pos], data, first);
    if(n > first)
        memcpy(&ring_[0], data + first, n - first);

    head_.store(head + n, std::memory_order_release);
}

//----------------------------------------------------------------------
//- Чтение целого кадра потребителем.
//----------------------------------------------------------------------
bool SdrSource::readFrame(uint8_t* dst, size_t nComplex, int timeoutMs)
{
    const size_t mask = RING_CAPACITY - 1;
    const size_t need = nComplex * 2;   // I/Q - по байту на канал
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);

    //---- Ожидаем накопления кадра
    while(head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire) < need)
    {
        if(stopRequested_.load(std::memory_order_acquire))
            return false;
        if(readerFailed_.load(std::memory_order_acquire))
            return false;   // поток-читалка упал - см. lastError()
        if(std::chrono::steady_clock::now() >= deadline)
            return false;   // таймаут
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    //---- Копирование (может разрываться на два участка)
    size_t tail  = tail_.load(std::memory_order_relaxed);
    size_t pos   = tail & mask;
    size_t first = (need < RING_CAPACITY - pos) ? need : (RING_CAPACITY - pos);

    memcpy(dst, &ring_[pos], first);
    if(need > first)
        memcpy(dst + first, &ring_[0], need - first);

    //- Продвижение tail_ через CAS: не откатываем параллельный сдвиг
    //- продюсера при вытеснении (иначе потребитель перечитает данные).
    //- Если за время копирования продюсер вытеснил хвост так, что
    //- cur + need > head, копия уже частично перезаписана: ставим tail_
    //- на head (потребитель «догоняет» продюсера, повторного чтения
    //- старых байт не будет), а перезаписанные байты учитываем в
    //- bytesDropped_ (лучше пропуск, чем заведомо неверные данные)
    {
        size_t cur = tail;
        for(;;)
        {
            size_t head = head_.load(std::memory_order_acquire);
            size_t want;
            size_t lost = 0;
            if(cur + need <= head)
            {
                want = cur + need;
            }
            else
            {
                want = head;
                lost = cur - tail;   //- байты, затёртые продюсером до чтения
            }
            if(tail_.compare_exchange_weak(cur, want, std::memory_order_release))
            {
                if(lost != 0)
                    bytesDropped_.fetch_add(lost, std::memory_order_relaxed);
                break;
            }
            //- при промахе cur == актуальное значение tail_; повтор
        }
    }
    ++framesDelivered_;
    return true;
}