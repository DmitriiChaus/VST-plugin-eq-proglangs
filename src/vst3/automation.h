#pragma once

#include "state.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"

namespace DwskrtwEQ {

// хост передаёт по одной очереди на параметр. сами точки остаются у хоста.
class Automation {
    struct Curve {
        IParamValueQueue* queue = nullptr;
        int32 index = 0, count = 0;
        int32 start = -1, end = -1;
        double from = 0.0, to = 0.0;

        void advance(int32 frames)
        {
            while (index < count) {
                int32 offset = 0;
                double value = 0.0;
                if (queue->getPoint(index++, offset, value) != kResultOk ||
                    !std::isfinite(value) || offset <= start || offset >= frames) {
                    continue;
                }
                end = offset;
                to = std::clamp(value, 0.0, 1.0);
                return;
            }
            end = -1;
        }

        double at(int32 frame, int32 frames, bool discrete)
        {
            if (frame == end) {
                from = to;
                start = end;
                advance(frames);
                return from;
            }
            if (discrete) return from;
            // до первой точки отсчёт -1 соответствует последнему значению прошлого блока
            const double t = (double(frame) - start) / (double(end) - start);
            return from + (to - from) * t;
        }
    };

    std::array<Curve, parameterCount> curves{};
    int32 frames;

public:
    Automation(IParameterChanges& changes, const Values& values, int32 length) : frames(length)
    {
        const auto count = changes.getParameterCount();
        for (int32 i = 0; i < count; ++i) {
            auto* queue = changes.getParameterData(i);
            if (!queue) continue;
            const auto id = queue->getParameterId();
            if (id >= parameterCount) continue;
            auto& curve = curves[id];
            if (curve.queue) continue;
            curve.queue = queue;
            curve.count = queue->getPointCount();
            curve.from = values[id];
            curve.advance(frames);
        }
    }

    // на линейном участке меняем настройки каждый отсчёт. горизонтальный участок
    // обрабатываем целиком, чтобы ядро могло пройти его одним вызовом neon.
    int32 next(int32 frame, Values& values, unsigned& changed)
    {
        int32 stop = frames;
        changed = 0;
        for (ParamID id = 0; id < parameterCount; ++id) {
            auto& curve = curves[id];
            if (curve.end < 0) continue;
            const double value = curve.at(frame, frames, id == bypassId);
            if (value != values[id]) {
                values[id] = value;
                changed |= 1u << (id / ControlsPerBand);
            }
            if (curve.end >= 0) {
                stop = std::min(stop, (id == bypassId || curve.from == curve.to) ? curve.end : frame + 1);
            }
        }
        return stop;
    }
};
} // namespace DwskrtwEQ
