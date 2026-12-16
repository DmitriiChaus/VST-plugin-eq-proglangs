#pragma once

#include "library.h"
#include "public.sdk/source/vst/vstparameters.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace DwskrtwEQ {
using namespace Steinberg;
using namespace Steinberg::Vst;

// порядок закреплён за id хоста: частота, усиление и добротность каждой полосы
enum Control : ParamID { Frequency, Gain, Quality, ControlsPerBand };
constexpr ParamID bypassId = STEREO_EQ_BAND_COUNT * ControlsPerBand;
constexpr ParamID parameterCount = bypassId + 1;
using Settings = std::array<StereoEqBandSettings, STEREO_EQ_BAND_COUNT>;
constexpr Settings defaults = {{{120.0, 0.0, 0.71}, {1000.0, 0.0, 1.0}, {7500.0, 0.0, 0.71}}};

struct Scale {
    double low, high;
    bool logarithmic;

    // хост передаёт числа от 0 до 1. на логарифмической шкале одинаковый
    // поворот ручки меняет частоту в одно и то же число раз
    double plain(double v) const
    {
        v = std::clamp(v, 0.0, 1.0);
        return logarithmic ? low * std::pow(high / low, v) : low + v * (high - low);
    }

    double normalized(double v) const
    {
        v = std::clamp(v, low, high);
        return logarithmic ? std::log(v / low) / std::log(high / low) : (v - low) / (high - low);
    }
};

constexpr Scale scales[] = {{20.0, 20000.0, true}, {-12.0, 12.0, false}, {0.2, 8.0, true}};
constexpr double StereoEqBandSettings::* fields[] = {
    &StereoEqBandSettings::frequency, &StereoEqBandSettings::gain_db, &StereoEqBandSettings::q
};

class EqParameter final : public RangeParameter {
public:
    EqParameter(ParamID id, const TChar* title, const TChar* unit)
        : RangeParameter(title, id, unit, scales[id % ControlsPerBand].low,
                         scales[id % ControlsPerBand].high),
          scale(scales[id % ControlsPerBand])
    {
        const auto control = id % ControlsPerBand;
        const double initial = defaults[id / ControlsPerBand].*fields[control];
        getInfo().defaultNormalizedValue = toNormalized(initial);
        setNormalized(getInfo().defaultNormalizedValue);
        setPrecision(control == Frequency ? 0 : control == Gain ? 1 : 2);
    }

    ParamValue toPlain(ParamValue v) const override { return scale.plain(v); }
    ParamValue toNormalized(ParamValue v) const override { return scale.normalized(v); }

private:
    Scale scale;
};
} // namespace DwskrtwEQ
