/*----------------------------------------------------------------------+
|  filename:   SpectrumAggregator.h                                      |
|----------------------------------------------------------------------- |
|  author:     Згода Алексей Викторович (UB3DXV)                         |
|  purpose:    Агрегация спектров магнитуд (дБ) за окно накопления      |
|              для записи строк LSF v1 (Mean / MaxHold / Percentile)     |
+----------------------------------------------------------------------*/

#ifndef _spectrumaggregator_h
#define _spectrumaggregator_h

#include <cstdint>
#include <vector>

//---------------------------------------------
//- Агрегатор спектров.
//-
//- Метод add() принимает спектр магнитуд в дБ (N значений,
//- исходная раскладка бинов: bin 0 - DC). Метод result()
//- возвращает агрегат по всем добавленным спектрам (тоже в дБ).
//-
//- Типы агрегации (совпадают с agg_type формата LSF v1):
//-   0 = Mean       - бескогерентное усреднение мощностей:
//-                     суммирование мощностей (квадрата линейной
//-                     магнитуды), затем перевод мощности в дБ.
//-   1 = MaxHold    - максимум линейной магнитуды по окну, затем дБ.
//-   2 = Percentile - квантиль распределения дБ-значений по окну
//-                     (значение квантиля - параметр, по умолчанию 50).
//-
//- ВНИМАНИЕ: Percentile хранит все спектр окна в памяти:
//- count * N * 4 байт (при 10 с и 16-мс кадрах ~80 МиБ).
//- Mean и MaxHold - постоянная память (по одному массиву на тип).
//---------------------------------------------
class SpectrumAggregator {
public:
    // N        - число бинов; aggType - 0/1/2 (см. выше);
    // percentile - квантиль в процентах для aggType == 2 (0..100)
    SpectrumAggregator(int N, int aggType, uint32_t percentile = 50);

    // Сброс накопленного (начать новое окно)
    void reset();

    // Добавить один спектр магнитуд (дБ, N значений)
    void add(const double* magDb);

    // Агрегат по всем добавленным спектрам -> дБ (outDb минимум N)
    void result(double* outDb) const;

    uint64_t count()    const { return count_;    }
    int      N()        const { return N_;        }
    int      aggType()  const { return aggType_;  }

private:
    int    N_;
    int    aggType_;
    uint32_t pct_;
    uint64_t count_;

    std::vector<double> sumPow_;                    // Mean: сумма мощностей
    std::vector<double> maxLin_;                    // MaxHold: максимум линейных
    std::vector<std::vector<float> > samples_;     // Percentile: dB, float32
};

#endif