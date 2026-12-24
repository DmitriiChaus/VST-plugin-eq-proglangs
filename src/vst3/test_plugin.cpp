#include "library.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"

#include "public.sdk/source/common/memorystream.h"

#include <algorithm>
#include <cstring>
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

static constexpr double plain[] = {180, 4, 0.8, 1500, -6, 1.4, 8200, 3, 0.65};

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

using Factory = VST3::Hosting::PluginFactory;
using Samples = std::array<float, 128>;

static IPtr<IComponent> openEffect(const Factory& factory, const VST3::UID& id)
{
    auto component = factory.createInstance<IComponent>(id);
    check(component && component->initialize(nullptr) == kResultOk, "не найден компонент");
    return component;
}

static IPtr<IEditController> openController(const Factory& factory, IComponent& component)
{
    TUID cid{};
    check(component.getControllerClassId(cid) == kResultOk, "нет id контроллера");
    auto controller = factory.createInstance<IEditController>(VST3::UID(cid));
    check(controller && controller->initialize(nullptr) == kResultOk, "не найден контроллер");
    check(controller->getParameterCount() == 10, "ожидалось десять параметров");
    return controller;
}

static void startAudio(IComponent& component, IAudioProcessor& processor)
{
    ProcessSetup setup{kRealtime, kSample32, 128, 48000.0};
    check(processor.setupProcessing(setup) == kResultOk &&
          component.setActive(true) == kResultOk && processor.setProcessing(true) == kResultOk,
          "ошибка запуска обработки");
}

static void stopAudio(IComponent& component, IAudioProcessor& processor)
{
    processor.setProcessing(false);
    component.setActive(false);
    component.terminate();
}

static void processBlock(IAudioProcessor& processor, float* left, float* right,
                         int32 frames, ParameterChanges* changes = nullptr)
{
    float* channels[] = {left, right};
    AudioBusBuffers bus;
    bus.numChannels = 2;
    bus.channelBuffers32 = channels;
    ProcessData data;
    data.inputs = data.outputs = &bus;
    data.numInputs = data.numOutputs = 1;
    data.numSamples = frames;
    data.inputParameterChanges = changes;
    check(processor.process(data) == kResultOk, "ошибка обработки блока с автоматизацией");
}

static void addGain(ParameterChanges& changes, ParamID id, int32 offset, double db)
{
    int32 index = 0;
    auto* queue = changes.addParameterData(id, index);
    check(queue && queue->addPoint(offset, (db + 12.0) / 24.0, index) == kResultOk,
          "не удалось добавить точку автоматизации");
}

static Samples renderCurve(const Factory& factory, const VST3::UID& id, bool split)
{
    auto component = openEffect(factory, id);
    FUnknownPtr<IAudioProcessor> processor(component.get());
    check(processor != nullptr, "не найден аудиопроцессор");
    startAudio(*component, *processor);
    Samples left{}, right{};
    left.fill(0.25f);

    ParameterChanges changes(2);
    addGain(changes, 4, 31, 0);
    addGain(changes, 4, 32, 6);
    addGain(changes, 1, 63, 0);
    if (split) {
        // на границе добавляем точку той же прямой от +6 до -6 дб
        addGain(changes, 4, 63, 6.0 - 12.0 * 31 / 64);
        processBlock(*processor, left.data(), right.data(), 64, &changes);
        changes.clearQueue();
    }
    const int base = split ? 64 : 0;
    addGain(changes, 1, 64 - base, -4);
    addGain(changes, 4, 96 - base, -6);
    addGain(changes, 4, 127 - base, 3);
    processBlock(*processor, left.data() + base, right.data() + base, 128 - base, &changes);
    check(right == Samples{}, "сигнал попал в правый канал");

    MemoryStream state;
    check(component->getState(&state) == kResultOk, "не удалось сохранить автоматизацию");
    auto controller = openController(factory, *component);
    state.seek(0, IBStream::kIBSeekSet, nullptr);
    check(controller->setComponentState(&state) == kResultOk &&
          std::abs(controller->getParamNormalized(4) - 0.625) < 1e-12 &&
          std::abs(controller->getParamNormalized(1) - 1.0 / 3.0) < 1e-12,
          "не сохранились последние значения автоматизации");
    controller->terminate();
    stopAudio(*component, *processor);
    return left;
}

static void testAutomation(const Factory& factory, const VST3::UID& id)
{
    const Samples whole = renderCurve(factory, id, false);
    const Samples split = renderCurve(factory, id, true);
    StereoEq eq{};
    StereoEqBandSettings settings[] = {{120, 0, 0.71}, {1000, 0, 1}, {7500, 0, 0.71}};
    check(stereo_eq_init(&eq, 48000, settings), "не удалось создать эталон");
    for (int i = 0; i < 128; ++i) {
        if (i == 64) {
            settings[0].gain_db = -4;
            check(stereo_eq_set_band(&eq, 0, settings[0], 0), "ошибка настройки низких частот");
        }
        if (i >= 32) {
            settings[1].gain_db = i <= 96 ? 6.0 - 12.0 * (i - 32) / 64
                                         : -6.0 + 9.0 * (i - 96) / 31;
            check(stereo_eq_set_band(&eq, 1, settings[1], 0), "ошибка настройки peak");
        }
        float l = 0.25f, r = 0;
        stereo_eq_process_scalar(&eq, &l, &r, &l, &r, 1);
        check(std::abs(whole[i] - l) < 2e-5 && std::abs(split[i] - l) < 2e-5,
              "автоматизация не совпала с эталоном");
    }
    std::puts("автоматизация совпала с эталоном в одном и двух блоках");
}

static void testRestore(const Factory& factory, const VST3::UID& id, MemoryStream& saved)
{
    auto component = openEffect(factory, id);
    auto controller = openController(factory, *component);
    FUnknownPtr<IAudioProcessor> processor(component.get());
    check(processor != nullptr, "не найден аудиопроцессор");

    saved.seek(0, IBStream::kIBSeekSet, nullptr);
    check(component->setState(&saved) == kResultOk, "не удалось восстановить настройки");
    saved.seek(0, IBStream::kIBSeekSet, nullptr);
    check(controller->setComponentState(&saved) == kResultOk, "контроллер не прочитал настройки");

    // обрываем поток на последней ручке и проверяем, что прежние значения остались
    MemoryStream other;
    check(component->getState(&other) == kResultOk && other.getSize() == 88,
          "ошибка размера сохранённых настроек");
    std::memset(other.getData() + 8, 0, 8);
    MemoryStream shortState(other.getData(), other.getSize() - 1);
    check(component->setState(&shortState) != kResultOk, "приняты неполные настройки");
    shortState.seek(0, IBStream::kIBSeekSet, nullptr);
    check(controller->setComponentState(&shortState) != kResultOk, "контроллер принял неполный набор");
    MemoryStream invalid;
    check(component->getState(&invalid) == kResultOk && invalid.getSize() == saved.getSize() &&
          std::memcmp(invalid.getData(), saved.getData(), saved.getSize()) == 0,
          "настройки потерялись до первого аудиоблока");
    invalid.getData()[4] = 99;
    invalid.seek(0, IBStream::kIBSeekSet, nullptr);
    check(component->setState(&invalid) != kResultOk, "принята неизвестная версия настроек");

    for (ParamID i = 0; i < 9; ++i) {
        const double actual = controller->normalizedParamToPlain(i, controller->getParamNormalized(i));
        check(std::abs(actual - plain[i]) < 1e-6, "не совпало положение ручки");
    }

    // проект сохранялся при 96 кгц, при 48 кгц фильтрам нужны другие коэффициенты
    startAudio(*component, *processor);
    Samples left{}, right{};
    left[0] = 0.5f;
    right[4] = -0.25f;
    Samples refL = left, refR = right;
    StereoEq eq{};
    const StereoEqBandSettings settings[] = {{180, 4, 0.8}, {1500, -6, 1.4}, {8200, 3, 0.65}};
    check(stereo_eq_init(&eq, 48000, settings), "ошибка эталонных настроек");
    stereo_eq_process_scalar(&eq, refL.data(), refR.data(), refL.data(), refR.data(), 128);
    processBlock(*processor, left.data(), right.data(), 128);
    for (int i = 0; i < 128; ++i) {
        check(std::abs(left[i] - refL[i]) < 2e-5 && std::abs(right[i] - refR[i]) < 2e-5,
              "после загрузки проекта изменился отклик");
    }
    ParameterChanges bypass(1);
    int32 index = 0;
    auto* queue = bypass.addParameterData(9, index);
    check(queue && queue->addPoint(64, 1, index) == kResultOk, "ошибка очереди bypass");
    left.fill(0.25f);
    right.fill(-0.15f);
    processBlock(*processor, left.data(), right.data(), 128, &bypass);
    check(left[63] != 0.25f, "bypass включился раньше времени");
    for (int i = 64; i < 128; ++i)
        check(left[i] == 0.25f && right[i] == -0.15f, "bypass изменил сигнал");
    std::puts("bypass переключился на заданном отсчёте");

    // новый проект загружен, пока хост ещё не забрал предыдущую автоматизацию
    ParameterChanges changes(1);
    addGain(changes, 4, 0, 8);
    processBlock(*processor, left.data(), right.data(), 128, &changes);
    saved.seek(0, IBStream::kIBSeekSet, nullptr);
    MemoryStream current;
    check(component->setState(&saved) == kResultOk && component->getState(&current) == kResultOk &&
          current.getSize() == saved.getSize() &&
          std::memcmp(current.getData(), saved.getData(), saved.getSize()) == 0,
          "старая автоматизация перезаписала загруженные настройки");
    left.fill(0.0f);
    right.fill(0.0f);
    left[0] = 0.5f;
    right[4] = -0.25f;
    processBlock(*processor, left.data(), right.data(), 128);
    for (int i = 0; i < 128; ++i) {
        check(std::abs(left[i] - refL[i]) < 2e-5 && std::abs(right[i] - refR[i]) < 2e-5,
              "при смене настроек остался отклик предыдущего блока");
    }
    controller->terminate();
    stopAudio(*component, *processor);
    std::puts("девять параметров восстановлены, звук совпал с эталоном");
}

void testEditor(IEditController& controller, const char* preview);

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

        MemoryStream saved;
        for (double rate : {44100.0, 48000.0, 96000.0}) {
            auto component = openEffect(factory, effect->ID());
            auto controller = openController(factory, *component);
            testAudio(*component, *controller, rate);
            if (rate == 96000.0) {
                check(component->getState(&saved) == kResultOk, "ошибка сохранения проекта");
            }
            controller->terminate();
            component->terminate();
        }
        testAutomation(factory, effect->ID());
        testRestore(factory, effect->ID(), saved);
        auto component = openEffect(factory, effect->ID());
        auto controller = openController(factory, *component);
        testEditor(*controller, argc > 2 ? argv[2] : nullptr);
        controller->terminate();
        component->terminate();
        std::puts("проверки обработки звука в vst3 пройдены");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
