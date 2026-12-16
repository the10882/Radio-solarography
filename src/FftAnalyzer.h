/*----------------------------------------------------------------------+
 |  filename:   FftAnalyzer.h                                           |
 |--------------------------------------------------------------------- |
 |  author:     Згода Алексей Викторович (UB3DXV)                       |
 |  purpose:    Обёртка ExactFFT для спектрального анализа IQ-потока    |
 |              (N = 32768, окно BLACKMAN_HARRIS_92dbPS по умолчанию)    |
 +----------------------------------------------------------------------*/

#ifndef _fktanalyzer_h
#define _fktanalyzer_h

#include <cstddef>
#include <cstdint>
#include <vector>

#include "ExactFFT.h"

//---------------------------------------------
//- API ExactFFT (реализация в FFT/ExactFFT.c, компилируется как C).
//- Параметры-"bool" объявлены как int: в C ExactFFT.h определяет
//- "typedef int bool", поэтому ABI функций соответствует int.
//---------------------------------------------
extern "C" {
    CFFT_Object* CFFT_Constructor_Cosine(int frameWidth, int cosTW, int polyDiv2);
    CFFT_Object* CFFT_Constructor_Kaiser(int frameWidth, double beta, int polyDiv2);

    void CFFT_Process(double *FFT_S, int FFT_S_Offset, double *FFT_T,
                      int useTaperWindow, int recoverAfterTaperWindow,
                      int useNorm, int direction, int usePolyphase,
                      CFFT_Object *fftObj);

    void CFFT_Explore(double *FFT_T, double *MagL, double *MagR, double *ACH,
                      double *ArgL, double *ArgR, double *PhaseLR,
                      int usePolyphase, CFFT_Object *fftObj);

    void CFFT_ComplexExplore(double *FFT_T, double *Mag, double *Arg,
                             int usePolyphase, int isMirror,
                             CFFT_Object *fftObj);

    void CFFT_Destructor(CFFT_Object *fftObj);
}

//---------------------------------------------
//- Спектральный анализатор на базе ExactFFT.
//-
//- Принимает кадр комплексных IQ-отсчётов в формате librtlsdr
//- (чередующиеся байты I/Q, uint8), нормализует их в диапазон
//- [-1; 1), прогоняет через ExactFFT с взвешивающим окном и
//- возвращает полнополосный спектр магнитуд в дБ.
//-
//- Конструктор бросает std::invalid_argument, если объект ExactFFT
//- не удалось создать (невалидные N / тип окна / нехватка памяти).
//-
//- Раскладка результата (CFFT_ComplexExplore, isMirror = FALSE):
//-   bin 0        - постоянная составляющая (DC),
//-   bin i        - положительная частота  i * fs / N,
//-   bin N - i    - отрицательная частота -i * fs / N.
//---------------------------------------------
class FftAnalyzer {
public:
    // N          - количество точек FFT (степень двойки, по умолчанию 32768)
    // cosTW      - тип взвешивающего окна (enum CosTW из ExactFFT.h)
    explicit FftAnalyzer(int N = 32768, int cosTW = BLACKMAN_HARRIS_92dbPS);
    ~FftAnalyzer();

    // Обработать кадр IQ-данных (2 * nComplex байт, чередование I/Q, uint8).
    // magDb - выходной массив минимум на N значений (магнитуды, дБ).
    void processIQ(const uint8_t* iq, size_t nComplex, double* magDb);

    // Частота i-го узла спектра относительно несущей, Гц.
    double binFrequency(int bin, double sampleRateHz) const;

    int    N()    const { return N_; }
    int    cosTW() const { return cosTW_; }

private:
    int    N_;
    int    cosTW_;
    CFFT_Object* fft_;
    std::vector<double> fftS_;   // нормализованный вход (re/im)
    std::vector<double> fftT_;   // коэффициенты FFT (re/im)
    std::vector<double> mag_;    // магнитуды (линейные)
};

#endif