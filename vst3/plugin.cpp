#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstaudioeffect.h"
#include "editor.h"
#include "pluginterfaces/vst/ivstmessage.h"

#include "automation.h"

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

    tresult PLUGIN_API getState(IBStream* stream) override
    {
        Snapshot latest;
        // после загрузки проекта старый аудиоблок ещё может закончить обработку
        if (toHost.receive(latest) && latest.revision == host.revision) {
            host = latest;
        }
        return writeState(stream, host.values) ? kResultOk : kResultFalse;
    }

    tresult PLUGIN_API setState(IBStream* stream) override
    {
        if (!readState(stream, host.values)) return kResultFalse;
        ++host.revision;
        toAudio.send(host);
        return kResultOk;
    }

    tresult PLUGIN_API setupProcessing(ProcessSetup& setup) override
    {
        if (!std::isfinite(setup.sampleRate) || setup.sampleRate <= 0.0 ||
            setup.symbolicSampleSize != kSample32 || !prepare(setup.sampleRate)) {
            return kResultFalse;
        }
        const auto result = AudioEffect::setupProcessing(setup);
        if (result == kResultOk) sendRate();
        return result;
    }

    tresult PLUGIN_API connect(IConnectionPoint* peer) override
    {
        const auto result = AudioEffect::connect(peer);
        if (result == kResultOk && eq.sample_rate > 0) sendRate();
        return result;
    }

    tresult PLUGIN_API setProcessing(TBool state) override
    {
        if (state) stereo_eq_reset(&eq);
        return kResultOk;
    }

    tresult PLUGIN_API process(ProcessData& data) override
    {
        if (data.numSamples < 0 || data.numInputs < 0 || data.numOutputs < 0) {
            return kInvalidArgument;
        }
        // восстановление настроек выполняется между блоками в потоке обработки
        if (toAudio.receive(audio) && eq.sample_rate > 0.0 && !prepare(eq.sample_rate)) {
            return kResultFalse;
        }
        auto* changes = data.inputParameterChanges;
        if (data.numSamples == 0 || data.numInputs == 0 || data.numOutputs == 0) {
            if (changes) flush(*changes);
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
        if (!changes || changes->getParameterCount() == 0) {
            render(in[0], in[1], out[0], out[1], data.numSamples);
        } else {
            Automation curves(*changes, audio.values, data.numSamples);
            bool updated = false;
            for (int32 frame = 0; frame < data.numSamples;) {
                unsigned changed = 0;
                const int32 stop = curves.next(frame, audio.values, changed);
                if (changed) {
                    // время перехода уже задано кривой хоста, второй переход её задержал бы
                    apply(changed, 0.0);
                    updated = true;
                }
                render(in[0] + frame, in[1] + frame,
                                  out[0] + frame, out[1] + frame, stop - frame);
                frame = stop;
            }
            if (updated) toHost.send(audio);
        }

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
    // хост может подключить контроллер как до, так и после настройки процессора
    void sendRate()
    {
        if (!getPeer()) return;
        auto message = owned(allocateMessage());
        if (!message || !message->getAttributes()) return;
        message->setMessageID("DwskrtwEQ.rate");
        message->getAttributes()->setFloat("hz", eq.sample_rate);
        sendMessage(message.get());
    }

    StereoEq eq{};
    Snapshot host, audio;
    StateTransfer toAudio, toHost;

    StereoEqBandSettings bandAt(size_t band, double rate) const
    {
        const auto* v = audio.values.data() + band * ControlsPerBand;
        // ограничиваем частоту только при расчёте фильтра, положение ручки не меняем
        return {std::min(scales[Frequency].plain(v[Frequency]), 0.49 * rate),
                scales[Gain].plain(v[Gain]), scales[Quality].plain(v[Quality])};
    }

    bool prepare(double rate)
    {
        Settings settings{};
        for (size_t i = 0; i < settings.size(); ++i) settings[i] = bandAt(i, rate);
        return stereo_eq_init(&eq, rate, settings.data());
    }

    void render(const float* l, const float* r, float* outL, float* outR, int32 n)
    {
        if (audio.values[bypassId] < 0.5) {
            stereo_eq_process(&eq, l, r, outL, outR, n);
            return;
        }
        // обновляем историю фильтров и во время обхода
        float tmpL[128], tmpR[128];
        for (int32 pos = 0; pos < n;) {
            const int32 count = std::min<int32>(128, n - pos);
            stereo_eq_process(&eq, l + pos, r + pos, tmpL, tmpR, count);
            pos += count;
        }
        if (l != outL) std::copy_n(l, n, outL);
        if (r != outR) std::copy_n(r, n, outR);
    }

    void apply(unsigned changed, double ms)
    {
        if (eq.sample_rate <= 0.0) return;
        for (size_t band = 0; band < STEREO_EQ_BAND_COUNT; ++band) {
            if (changed & (1u << band)) {
                stereo_eq_set_band(&eq, band, bandAt(band, eq.sample_rate), ms);
            }
        }
    }

    void flush(IParameterChanges& changes)
    {
        // без аудио нет временной шкалы, поэтому сглаживаем итоговые значения за 10 мс
        unsigned changed = 0;
        const auto count = changes.getParameterCount();
        for (int32 i = 0; i < count; ++i) {
            auto* q = changes.getParameterData(i);
            if (!q) continue;
            const auto id = q->getParameterId();
            const auto n = q->getPointCount();
            if (id >= parameterCount || n <= 0) continue;
            int32 offset = 0;
            double v = 0;
            if (q->getPoint(n - 1, offset, v) != kResultOk || !std::isfinite(v)) continue;
            audio.values[id] = std::clamp(v, 0.0, 1.0);
            changed |= 1u << (id / ControlsPerBand);
        }
        if (changed) {
            apply(changed, 10.0);
            toHost.send(audio);
        }
    }
};

class Controller final : public EditorController {
public:
    static FUnknown* create(void*)
    {
        return static_cast<IEditController*>(new Controller);
    }

    tresult PLUGIN_API setComponentState(IBStream* stream) override
    {
        Values values{};
        if (!readState(stream, values)) return kResultFalse;
        for (ParamID id = 0; id < parameterCount; ++id) {
            if (setParamNormalized(id, values[id]) != kResultOk) return kResultFalse;
        }
        return kResultOk;
    }

    tresult PLUGIN_API initialize(FUnknown* context) override
    {
        const auto result = EditController::initialize(context);
        if (result != kResultOk) return result;

        const TChar* titles[bypassId] = {
            STR16("Low Shelf Frequency"), STR16("Low Shelf Gain"), STR16("Low Shelf Q"),
            STR16("Peak Frequency"), STR16("Peak Gain"), STR16("Peak Q"),
            STR16("High Shelf Frequency"), STR16("High Shelf Gain"), STR16("High Shelf Q")
        };
        const TChar* units[] = {STR16("Hz"), STR16("dB"), STR16("")};
        for (ParamID id = 0; id < bypassId; ++id) {
            parameters.addParameter(new EqParameter(id, titles[id], units[id % ControlsPerBand]));
        }
        parameters.addParameter(STR16("Bypass"), nullptr, 1, 0,
            ParameterInfo::kCanAutomate | ParameterInfo::kIsBypass, bypassId);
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
