#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstaudioeffect.h"
#include "public.sdk/source/vst/vsteditcontroller.h"

#include <algorithm>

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

    tresult PLUGIN_API process(ProcessData& data) override
    {
        // хост может передать только параметры, без аудиобуферов
        if (data.numSamples == 0 || data.numInputs == 0 || data.numOutputs == 0) {
            return kResultOk;
        }
        if (data.numSamples < 0 || data.symbolicSampleSize != kSample32 ||
            data.numInputs != 1 || data.numOutputs != 1 || !data.inputs || !data.outputs) {
            return kInvalidArgument;
        }

        const auto& input = data.inputs[0];
        auto& output = data.outputs[0];
        if (input.numChannels != 2 || output.numChannels != 2 ||
            !input.channelBuffers32 || !output.channelBuffers32) {
            return kInvalidArgument;
        }
        for (int32 channel = 0; channel < 2; ++channel) {
            const auto* src = input.channelBuffers32[channel];
            auto* dst = output.channelBuffers32[channel];
            if (!dst || !src) {
                return kInvalidArgument;
            }
            // при обработке на месте хост уже положил сигнал в выходной буфер
            if (src != dst) {
                std::copy_n(src, data.numSamples, dst);
            }
        }
        output.silenceFlags = input.silenceFlags;
        return kResultOk;
    }
};

class Controller final : public EditController {
public:
    static FUnknown* create(void*)
    {
        return static_cast<IEditController*>(new Controller);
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
