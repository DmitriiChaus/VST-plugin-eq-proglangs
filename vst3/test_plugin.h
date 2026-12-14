#include "library.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <stdexcept>

using namespace Steinberg;
using namespace Steinberg::Vst;

static void check(bool passed, const char* message)
{
    if (!passed) throw std::runtime_error(message);
}

static void testAudio(IComponent& component, IEditController& controller, double rate)
{
    FUnknownPtr<IAudioProcessor> processor(&component);
    check(processor != nullptr, "не найден аудиопроцессор");
    constexpr int frames = 128;
    ProcessSetup setup{kRealtime, kSample32, frames, rate};
    check(processor->setupProcessing(setup) == kResultOk, "ошибка настройки частоты");
    check(component.setActive(true) == kResultOk, "ошибка активации плагина");
    check(processor->setProcessing(true) == kResultOk, "обработка не запустилась");

    using Buffer = std::array<float, frames>;
    Buffer left{}, right{}, resultL{}, resultR{}, refL{}, refR{};
    float* src[] = {left.data(), right.data()};
    float* dst[] = {resultL.data(), resultR.data()};
    AudioBusBuffers input, output;
    input.numChannels = output.numChannels = 2;
    input.channelBuffers32 = src;
    output.channelBuffers32 = dst;
    ProcessData data;
    data.inputs = &input;
    data.outputs = &output;
    data.numInputs = data.numOutputs = 1;
    data.numSamples = frames;

    left[0] = 0.25f;
    right[1] = -0.5f;
    check(processor->process(data) == kResultOk && resultL == left && resultR == right,
          "при 0 дб сигнал изменился");

    // отправляем девять значений через интерфейс хоста без аудиобуферов
    const double plain[] = {180, 4, 0.8, 1500, -6, 1.4, 8200, 3, 0.65};
    ParameterChanges changes(9);
    for (ParamID id = 0; id < 9; ++id) {
        const double v = controller.plainParamToNormalized(id, plain[id]);
        check(v >= 0 && v <= 1 &&
              std::abs(controller.normalizedParamToPlain(id, v) - plain[id]) < 1e-6,
              "не совпало преобразование параметра");
        int32 index = 0;
        auto* queue = changes.addParameterData(id, index);
        check(queue && queue->addPoint(0, v, index) == kResultOk, "не создана очередь параметра");
    }
    ProcessData flush;
    flush.inputParameterChanges = &changes;
    check(processor->process(flush) == kResultOk, "ошибка при передаче параметров");

    StereoEq reference{};
    const StereoEqBandSettings flat[] = {{120, 0, 0.71}, {1000, 0, 1}, {7500, 0, 0.71}};
    check(stereo_eq_init(&reference, rate, flat), "ошибка настройки эталона");
    for (int band = 0; band < 3; ++band) {
        const double* p = plain + 3 * band;
        const StereoEqBandSettings target{p[0], p[1], p[2]};
        check(stereo_eq_set_band(&reference, band, target, 10), "ошибка настройки полосы");
    }

    // чередуем отдельные выходы и запись поверх входов, последний блок — тишина
    double maxError = 0.0, difference = 0.0;
    for (int block = 0; block <= 16; ++block) {
        for (int i = 0; i < frames; ++i) {
            const int pos = block * frames + i;
            left[i] = block == 16 ? 0.0f : 0.25f * std::sin(0.13 * pos);
            right[i] = block == 16 ? 0.0f : 0.2f * std::cos(1.34 * pos);
        }
        input.silenceFlags = block == 16 ? 3 : 0;
        output.channelBuffers32 = block % 2 ? src : dst;
        stereo_eq_process_scalar(&reference, left.data(), right.data(),
                                 refL.data(), refR.data(), frames);
        for (int i = 0; i < frames; ++i) {
            difference = std::max(difference, std::abs(double(refL[i]) - left[i]));
        }
        check(processor->process(data) == kResultOk, "ошибка обработки блока");
        check(output.silenceFlags == 0, "пропал отклик одной из полос");
        for (int i = 0; i < frames; ++i) {
            const double l = std::abs(double(output.channelBuffers32[0][i]) - refL[i]);
            const double r = std::abs(double(output.channelBuffers32[1][i]) - refR[i]);
            check(l < 2e-5 && r < 2e-5, "сигнал плагина отличается от эталона");
            maxError = std::max({maxError, l, r});
        }
    }
    check(difference > 0.001, "фильтры не изменили сигнал");

    check(processor->setProcessing(false) == kResultOk &&
          processor->setProcessing(true) == kResultOk, "ошибка перезапуска");
    check(processor->process(data) == kResultOk && output.silenceFlags == 3 &&
          resultL == Buffer{} && resultR == Buffer{}, "после перезапуска остался сигнал");
    processor->setProcessing(false);
    component.setActive(false);
    std::printf("при %.0f гц максимальная разница с эталоном %.3g\n", rate, maxError);
}

int main(int argc, char** argv)
{
    try {
        const char* path = argc > 1 ? argv[1] : DWSKRTWEQ_TEST_BUNDLE;
        std::string error;
        auto module = VST3::Hosting::Module::create(path, error);
        if (!module) throw std::runtime_error("не удалось загрузить плагин " + error);
        const auto& factory = module->getFactory();
        const auto entries = factory.classInfos();
        const auto effect = std::find_if(entries.begin(), entries.end(), [](const auto& entry) {
            return entry.category() == kVstAudioEffectClass;
        });
        check(effect != entries.end(), "в плагине нет аудиоэффекта");

        for (double rate : {44100.0, 48000.0, 96000.0}) {
            // каждый запуск начинается с нейтральных настроек
            auto component = factory.createInstance<IComponent>(effect->ID());
            check(component && component->initialize(nullptr) == kResultOk, "не найден компонент");
            TUID cid{};
            check(component->getControllerClassId(cid) == kResultOk, "нет id контроллера");
            auto controller = factory.createInstance<IEditController>(VST3::UID(cid));
            check(controller && controller->initialize(nullptr) == kResultOk, "не найден контроллер");
            check(controller->getParameterCount() == 9, "ожидалось девять параметров");
            testAudio(*component, *controller, rate);
            controller->terminate();
            component->terminate();
        }
        std::puts("проверки обработки звука в vst3 пройдены");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
