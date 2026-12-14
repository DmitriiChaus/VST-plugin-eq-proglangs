#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstaudioeffect.h"
#include "public.sdk/source/vst/vsteditcontroller.h"

#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "parameters.h"

namespace DwskrtwEQ {
using namespace Steinberg;
using namespace Steinberg::Vst;

// по этим идентификаторам хост находит плагин в сохранённых проектах
const FUID processorId(0x8879EDBB, 0x922D4A77, 0xAFE8F3DE, 0x8B6B3CD6);
const FUID controllerId(0x725FCE76, 0xD6CE4316, 0xAC87C88D, 0x684C3EF7);

class Processor final : public AudioEffect {
public:
    Processor() { setControllerClass(controllerId); }

    static FUnknown* create(void*)
    {
        return static_cast<IAudioProcessor*>(new Processor);
    }

    tresult PLUGIN_API initialize(FUnknown* context) override
    {
        const auto result = AudioEffect::initialize(context);
        if (result != kResultOk) {
            return result;
        }
        addAudioInput(STR16("Stereo In"), SpeakerArr::kStereo);
        addAudioOutput(STR16("Stereo Out"), SpeakerArr::kStereo);
        return kResultOk;
    }

    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* inputs, int32 inputCount,
                                          SpeakerArrangement* outputs, int32 outputCount) override
    {
        if (inputCount != 1 || outputCount != 1 || !inputs || !outputs ||
            inputs[0] != SpeakerArr::kStereo || outputs[0] != SpeakerArr::kStereo) {
            return kResultFalse;
        }
        return AudioEffect::setBusArrangements(inputs, inputCount, outputs, outputCount);
    }

    tresult PLUGIN_API setupProcessing(ProcessSetup& setup) override
    {
        if (!std::isfinite(setup.sampleRate) || setup.sampleRate <= 0.0 ||
            setup.symbolicSampleSize != kSample32) {
            return kResultFalse;
        }
        Settings initial = settings;
        for (auto& band : initial) {
            band.frequency = limitFrequency(band.frequency, setup.sampleRate);
        }
        if (!stereo_eq_init(&eq, setup.sampleRate, initial.data())) {
            return kResultFalse;
        }
        return AudioEffect::setupProcessing(setup);
    }

    tresult PLUGIN_API setProcessing(TBool state) override
    {
        // при новом запуске убираем остаток прошлого сигнала, сохраняя настройки
        if (state) {
            stereo_eq_reset(&eq);
        }
        return kResultOk;
    }

    tresult PLUGIN_API process(ProcessData& data) override
    {
        if (data.numSamples < 0 || data.numInputs < 0 || data.numOutputs < 0) {
            return kInvalidArgument;
        }
        // хост может передать настройки отдельно, без аудиобуферов
        if (data.inputParameterChanges) {
            readChanges(*data.inputParameterChanges);
        }
        if (data.numSamples == 0 || data.numInputs == 0 || data.numOutputs == 0) {
            return kResultOk;
        }
        if (eq.sample_rate <= 0.0 || data.symbolicSampleSize != kSample32 ||
            data.numInputs != 1 || data.numOutputs != 1 || !data.inputs || !data.outputs) {
            return kInvalidArgument;
        }

        const auto& input = data.inputs[0];
        auto& output = data.outputs[0];
        auto** in = input.channelBuffers32;
        auto** out = output.channelBuffers32;
        if (input.numChannels != 2 || output.numChannels != 2 ||
            !in || !out || !in[0] || !in[1] || !out[0] || !out[1]) {
            return kInvalidArgument;
        }

        // на тихом входе всё ещё может затухать отклик фильтра из прошлого блока
        stereo_eq_process(&eq, in[0], in[1], out[0], out[1], data.numSamples);
        output.silenceFlags = 0;
        for (int channel = 0; channel < 2; ++channel) {
            if (std::all_of(out[channel], out[channel] + data.numSamples,
                            [](float x) { return x == 0.0f; })) {
                output.silenceFlags |= 1u << channel;
            }
        }
        return kResultOk;
    }

private:
    StereoEq eq{};
    Settings settings = defaults;

    static double limitFrequency(double frequency, double rate)
    {
        // оставляем запас до частоты найквиста, исходное значение ручки сохраняем
        return std::min(frequency, 0.49 * rate);
    }

    void readChanges(IParameterChanges& changes)
    {
        bool changed[STEREO_EQ_BAND_COUNT] = {};
        const auto count = changes.getParameterCount();
        for (int32 i = 0; i < count; ++i) {
            auto* queue = changes.getParameterData(i);
            if (!queue) continue;
            const auto id = queue->getParameterId();
            const auto n = queue->getPointCount();
            if (id >= parameterCount || n <= 0) continue;

            // пока на каждый блок берём последнее значение каждой ручки
            int32 offset = 0;
            ParamValue value = 0.0;
            if (queue->getPoint(n - 1, offset, value) != kResultOk || !std::isfinite(value)) {
                continue;
            }
            const auto band = id / ControlsPerBand;
            const auto control = id % ControlsPerBand;
            settings[band].*fields[control] = scales[control].plain(value);
            changed[band] = true;
        }

        if (eq.sample_rate <= 0.0) return;
        // передаём три параметра вместе, чтобы запустить один переход на полосу
        for (size_t band = 0; band < settings.size(); ++band) {
            if (!changed[band]) continue;
            auto next = settings[band];
            next.frequency = limitFrequency(next.frequency, eq.sample_rate);
            stereo_eq_set_band(&eq, band, next, 10.0);
        }
    }
};

class Controller final : public EditController {
public:
    static FUnknown* create(void*)
    {
        return static_cast<IEditController*>(new Controller);
    }

    tresult PLUGIN_API initialize(FUnknown* context) override
    {
        const auto result = EditController::initialize(context);
        if (result != kResultOk) return result;

        const TChar* titles[parameterCount] = {
            STR16("Low Shelf Frequency"), STR16("Low Shelf Gain"), STR16("Low Shelf Q"),
            STR16("Peak Frequency"), STR16("Peak Gain"), STR16("Peak Q"),
            STR16("High Shelf Frequency"), STR16("High Shelf Gain"), STR16("High Shelf Q")
        };
        const TChar* units[] = {STR16("Hz"), STR16("dB"), STR16("")};
        for (ParamID id = 0; id < parameterCount; ++id) {
            parameters.addParameter(new EqParameter(id, titles[id], units[id % ControlsPerBand]));
        }
        return kResultOk;
    }
};
} // namespace DwskrtwEQ

BEGIN_FACTORY_DEF("DmitriiChaus", "https://github.com/DmitriiChaus", "")
    DEF_CLASS2(INLINE_UID_FROM_FUID(DwskrtwEQ::processorId), PClassInfo::kManyInstances,
               kVstAudioEffectClass, "DwskrtwEQ", Vst::kDistributable, Vst::PlugType::kFxEQ,
               DWSKRTWEQ_VERSION, kVstVersionString, DwskrtwEQ::Processor::create)
    DEF_CLASS2(INLINE_UID_FROM_FUID(DwskrtwEQ::controllerId), PClassInfo::kManyInstances,
               kVstComponentControllerClass, "DwskrtwEQ Controller", 0, "",
               DWSKRTWEQ_VERSION, kVstVersionString, DwskrtwEQ::Controller::create)
END_FACTORY
