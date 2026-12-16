/*----------------------------------------------------------------------+
|  filename:   SpectrumAggregator.cpp                                   |
|----------------------------------------------------------------------- |
|  author:     Згода Алексей Викторович (UB3DXV)                         |
|  purpose:    Агрегация спектров магнитуд (дБ) за окно накопления      |
+----------------------------------------------------------------------*/

#include "SpectrumAggregator.h"

#include <algorithm>
#include <cmath>
#include <cstring>

SpectrumAggregator::SpectrumAggregator(int N, int aggType, uint32_t percentile)
    : N_(N)
    , aggType_(aggType)
    , pct_(percentile > 100u ? 100u : percentile)
    , count_(0)
    , sumLin_((size_t)N, 0.0)
    , maxLin_((size_t)N, -1.0)
{
}

void SpectrumAggregator::reset()
{
    count_ = 0;
    std::fill(sumLin_.begin(), sumLin_.end(), 0.0);
    std::fill(maxLin_.begin(), maxLin_.end(), -1.0);
    samples_.clear();   // память под кадры освободится при следующем push_back
}

void SpectrumAggregator::add(const double* magDb)
{
    switch(aggType_)
    {
    case 0:     //- Mean: накопление линейных магнитуд
        for(int i = 0; i < N_; ++i)
            sumLin_[(size_t)i] += pow(10.0, magDb[(size_t)i] / 20.0);
        break;

    case 1:     //- MaxHold: максимум линейных магнитуд
        for(int i = 0; i < N_; ++i)
        {
            double lin = pow(10.0, magDb[(size_t)i] / 20.0);
            if(lin > maxLin_[(size_t)i])
                maxLin_[(size_t)i] = lin;
        }
        break;

    case 2:     //- Percentile: хранение спектров (дБ, float32)
        {
            std::vector<float> row((size_t)N_);
            for(int i = 0; i < N_; ++i)
                row[(size_t)i] = (float)magDb[(size_t)i];
            samples_.push_back(std::move(row));
        }
        break;

    default:
        break;
    }
    ++count_;
}

void SpectrumAggregator::result(double* outDb) const
{
    if(count_ == 0)
        return;

    const double floor_ = 1e-8;    // пол -160 дБ, как в FftAnalyzer

    if(aggType_ == 2)
    {
        //- Квантиль дБ-значений по окну: индекс отсортированного ряда
        size_t n   = samples_.size();
        size_t idx = (size_t)((double)(pct_ / 100.0) * (double)(n - 1));
        if(idx >= n) idx = n - 1;

        std::vector<float> tmp(n);
        for(int i = 0; i < N_; ++i)
        {
            for(size_t k = 0; k < n; ++k)
                tmp[k] = samples_[k][(size_t)i];
            std::nth_element(tmp.begin(), tmp.begin() + (long)idx, tmp.end());
            outDb[(size_t)i] = (double)tmp[idx];
        }
        return;
    }

    //- Mean: линейное среднее; MaxHold: линейный максимум (без деления) -> дБ
    const std::vector<double>& src = (aggType_ == 0) ? sumLin_ : maxLin_;
    const double div = (aggType_ == 0) ? (double)count_ : 1.0;
    for(int i = 0; i < N_; ++i)
    {
        double val = src[(size_t)i] / div;
        outDb[(size_t)i] = 20.0 * log10(val > floor_ ? val : floor_);
    }
}