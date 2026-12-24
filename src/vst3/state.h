#pragma once

#include "parameters.h"
#include "base/source/fstreamer.h"

#include <atomic>
#include <cstdint>

namespace DwskrtwEQ {

// в проекте сохраняются положения ручек, а не коэффициенты, зависящие от частоты проекта
using Values = std::array<double, parameterCount>;

inline Values initialValues()
{
    Values result{};
    for (ParamID id = 0; id < bypassId; ++id) {
        const auto control = id % ControlsPerBand;
        result[id] = scales[control].normalized(defaults[id / ControlsPerBand].*fields[control]);
    }
    return result;
}

constexpr int32 stateTag = 0x51455744; // четыре байта DWEQ
constexpr int32 stateVersion = 2;

inline bool writeState(IBStream* stream, const Values& values)
{
    if (!stream) return false;
    IBStreamer writer(stream, kLittleEndian);
    return writer.writeInt32(stateTag) && writer.writeInt32(stateVersion) &&
           writer.writeDoubleArray(values.data(), parameterCount);
}

inline bool readState(IBStream* stream, Values& values)
{
    if (!stream) return false;
    IBStreamer reader(stream, kLittleEndian);
    int32 tag = 0, version = 0;
    Values next{};
    if (!reader.readInt32(tag) || tag != stateTag ||
        !reader.readInt32(version) || (version != 1 && version != stateVersion) ||
        !reader.readDoubleArray(next.data(), version == 1 ? bypassId : parameterCount)) {
        return false;
    }
    for (double value : next) {
        if (!std::isfinite(value) || value < 0.0 || value > 1.0) return false;
    }
    // применяем только целый набор, чтобы ошибка чтения не изменила часть ручек
    values = next;
    return true;
}

struct Snapshot {
    Values values = initialValues();
    std::uint64_t revision = 0;
};

// один поток пишет, другой читает. у каждого свой буфер, третий служит для обмена.
// если за один блок пришло несколько наборов, достаточно самого свежего.
class StateTransfer {
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    static constexpr unsigned ready = 4;
    std::array<Snapshot, 3> slots{};
    unsigned writer = 0;
    unsigned reader = 1;
    std::atomic<unsigned> middle{2};

public:
    void send(const Snapshot& snapshot)
    {
        slots[writer] = snapshot;
        writer = middle.exchange(writer | ready, std::memory_order_acq_rel) & ~ready;
    }

    bool receive(Snapshot& snapshot)
    {
        if (!(middle.load(std::memory_order_acquire) & ready)) return false;
        reader = middle.exchange(reader, std::memory_order_acq_rel) & ~ready;
        snapshot = slots[reader];
        return true;
    }
};
} // namespace DwskrtwEQ
