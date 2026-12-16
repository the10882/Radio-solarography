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
    , sumPow_((size_t)N, 0.0)
    , maxLin_((size_t)N, -1.0)
{
}

void SpectrumAggregator::reset()
{
    count_ = 0;
    std::fill(sumPow_.begin(), sumPow_.end(), 0.0);
    std::fill(maxLin_.begin(), maxLin_.end(), -1.0);
    samples_.clear();   // память под кадры освободится при следующем push_back
}

void SpectrumAggregator::add(const double* magDb)
{
    switch(aggType_)
    {
    case 0:     //- Mean: накопление мощностей (линейная магнитуда^2)
        for(int i = 0; i < N_; ++i)
            sumPow_[(size_t)i] += pow(10.0, magDb[(size_t)i] / 10.0);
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

    //- Mean: среднее по МОЩНОСТЯМ -> 10*log10; MaxHold: максимум
    //- линейных магнитуд -> 20*log10. Полы соответствуют -160 дБ:
    //- 1e-8 для магнитуды, 1e-16 для мощности
    if(aggType_ == 0)
    {
        const double floorPow = 1e-16;
        const double invCount = 1.0 / (double)count_;
        for(int i = 0; i < N_; ++i)
        {
            double val = sumPow_[(size_t)i] * invCount;
            outDb[(size_t)i] = 10.0 * log10(val > floorPow ? val : floorPow);
        }
        return;
    }

    const double floor_ = 1e-8;
    for(int i = 0; i < N_; ++i)
    {
        double val = maxLin_[(size_t)i];
        outDb[(size_t)i] = 20.0 * log10(val > floor_ ? val : floor_);
    }
}