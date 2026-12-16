/*----------------------------------------------------------------------+
 |  filename:   FftAnalyzer.cpp                                         |
 |--------------------------------------------------------------------- |
 |  author:     Згода Алексей Викторович (UB3DXV)                       |
 |  purpose:    Обёртка ExactFFT для спектрального анализа IQ-потока    |
 +----------------------------------------------------------------------*/

//- ВАЖНО: стандартные заголовки подключаем ДО "FftAnalyzer.h":
//- ExactFFT.h определяет макросы min/max, которые ломают
//- последующее развёртывание <string>/<stdexcept> в C++.
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "FftAnalyzer.h"

FftAnalyzer::FftAnalyzer(int N, int cosTW)
    : N_(N)
    , cosTW_(cosTW)
    , fft_(NULL)
{
    //---- Конструктор ExactFFT: обычное (не полифазное) комплексное FFT
    fft_ = CFFT_Constructor_Cosine(N_, cosTW_, NOT_USING_POLYPHASE);
    if(fft_ == NULL)
        throw std::invalid_argument(
            "CFFT_Constructor_Cosine(): не удалось создать объект FFT "
            "(проверьте N и тип окна)");

    fftS_.resize((size_t)N_ << 1);   // re/im, чередование
    fftT_.resize((size_t)N_ << 1);
    mag_. resize((size_t)N_);
}

FftAnalyzer::~FftAnalyzer()
{
    if(fft_ != NULL)
        CFFT_Destructor(fft_);
}

//----------------------------------------------------------------------
//-IQ (uint8, чередование I/Q) -> нормализация -> ExactFFT -> магнитуды, дБ
//----------------------------------------------------------------------
void FftAnalyzer::processIQ(const uint8_t* iq, size_t nComplex, double* magDb)
{
    //---- Нормализация 8-битных IQ в диапазон [-1; 1)
    const size_t count = (nComplex < (size_t)N_) ? nComplex : (size_t)N_;
    for(size_t i = 0; i < count; ++i)
    {
        fftS_[(i << 1) + 0] = ((double)iq[(i << 1) + 0] - 127.5) / 128.0;  // Re (I)
        fftS_[(i << 1) + 1] = ((double)iq[(i << 1) + 1] - 127.5) / 128.0;  // Im (Q)
    }
    //- Хвост короткого кадра обнуляем: иначе в спектр попадут
    //- устаревшие отсчёты предыдущего кадра
    for(size_t i = count; i < (size_t)N_; ++i)
    {
        fftS_[(i << 1) + 0] = 0.0;
        fftS_[(i << 1) + 1] = 0.0;
    }

    //---- Прямой проход ExactFFT:
    //     с взвешивающим окном, с нормализацией 1/N
    CFFT_Process(fftS_.data(), 0, fftT_.data(),
                 USING_TAPER_WINDOW, FALSE,
                 USING_NORM, DIRECT, NOT_USING_POLYPHASE, fft_);

    //---- Полнополосные магнитуды (линейные), раскладка: bin 0 - DC,
    //     bin i - +частота, bin N-i - -частота
    CFFT_ComplexExplore(fftT_.data(), mag_.data(), NULL,
                        NOT_USING_POLYPHASE, FALSE, fft_);

    //---- Перевод в дБ (пол -160 дБ, чтобы избежать -inf в нулях)
    const double floor_ = 1e-8;
    for(int i = 0; i < N_; ++i)
        magDb[i] = 20.0 * log10(mag_[i] > floor_ ? mag_[i] : floor_);
}

//----------------------------------------------------------------------
//- Частота узла спектра относительно несущей, Гц
//----------------------------------------------------------------------
double FftAnalyzer::binFrequency(int bin, double sampleRateHz) const
{
    int k = (bin <= (N_ >> 1)) ? bin : (bin - N_);
    return (double)k * sampleRateHz / (double)N_;
}