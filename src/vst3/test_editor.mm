#import <Cocoa/Cocoa.h>

#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"

#include <cstring>
#include <cmath>
#include <stdexcept>

using namespace Steinberg;
using namespace Steinberg::Vst;

// рисуем редактор в памяти без открытия окна на рабочем столе
static NSBitmapImageRep* render(NSView* panel)
{
    const NSSize size = panel.bounds.size;
    NSBitmapImageRep* image = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
        pixelsWide:size.width pixelsHigh:size.height bitsPerSample:8 samplesPerPixel:4
        hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext* context = [NSGraphicsContext graphicsContextWithBitmapImageRep:image];
    CGContextTranslateCTM(context.CGContext, 0, size.height);
    CGContextScaleCTM(context.CGContext, 1, -1);
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:context.CGContext
                                                                           flipped:YES];
    [panel drawRect:panel.bounds];
    [NSGraphicsContext restoreGraphicsState];
    return image;
}

static bool samePlot(NSBitmapImageRep* a, NSBitmapImageRep* b)
{
    // исключаем заголовок и нижнюю панель с числовыми значениями
    const auto stride = a.bytesPerRow;
    return std::memcmp(a.bitmapData + 130 * stride, b.bitmapData + 130 * stride, 240 * stride) == 0;
}

// имитируем принимающую сторону хоста и проверяем границы каждого жеста
class EditProbe final : public IComponentHandler {
public:
    EditProbe() { FUNKNOWN_CTOR }
    ~EditProbe() { FUNKNOWN_DTOR }
    DECLARE_FUNKNOWN_METHODS
    int active[10]{}, edits[10]{}, finished[10]{};
    double last[10]{};
    bool valid = true;

    tresult PLUGIN_API beginEdit(ParamID tag) override
    {
        if (tag >= 10 || active[tag]++) valid = false;
        return kResultOk;
    }
    tresult PLUGIN_API performEdit(ParamID tag, ParamValue v) override
    {
        if (tag >= 10 || !active[tag] || !(v >= 0 && v <= 1)) {
            valid = false;
            return kResultFalse;
        }
        ++edits[tag];
        last[tag] = v;
        return kResultOk;
    }
    tresult PLUGIN_API endEdit(ParamID tag) override
    {
        if (tag >= 10 || --active[tag] != 0) valid = false;
        else ++finished[tag];
        return kResultOk;
    }
    tresult PLUGIN_API restartComponent(int32) override { return kResultOk; }
};
IMPLEMENT_FUNKNOWN_METHODS(EditProbe, IComponentHandler, IComponentHandler::iid)

static void mouse(NSView* panel, NSEventType type, double x, double y)
{
    const NSPoint where = [panel convertPoint:NSMakePoint(x, y) toView:nil];
    NSEvent* event = [NSEvent mouseEventWithType:type location:where modifierFlags:0
        timestamp:0 windowNumber:panel.window.windowNumber context:nil eventNumber:1
        clickCount:1 pressure:1];
    if (type == NSEventTypeLeftMouseDown) [panel mouseDown:event];
    else if (type == NSEventTypeLeftMouseDragged) [panel mouseDragged:event];
    else [panel mouseUp:event];
}

static void testDrag(NSView* panel, IEditController& controller, EditProbe& host)
{
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned tag = i * 3;
        const double f = controller.getParamNormalized(tag);
        const double q = controller.getParamNormalized(tag + 2);
        const double x = 56 + 812 * f;
        render(panel);
        mouse(panel, NSEventTypeLeftMouseDown, x, 230);
        mouse(panel, NSEventTypeLeftMouseDragged, x + 40.6, 197);
        render(panel);
        mouse(panel, NSEventTypeLeftMouseUp, x + 40.6, 197);
        const double expected = i == 1 ? 3 : 6;
        if (!host.valid || host.finished[tag] != 1 || host.finished[tag+1] != 1 ||
            host.edits[tag] != 1 || host.edits[tag+1] != 1 || host.edits[tag+2] ||
            std::abs(host.last[tag] - f - 0.05) > 1e-6 ||
            std::abs(controller.normalizedParamToPlain(tag+1, host.last[tag+1]) - expected) > 1e-6 ||
            controller.getParamNormalized(tag+2) != q ||
            controller.getParamNormalized(tag) != host.last[tag] ||
            controller.getParamNormalized(tag+1) != host.last[tag+1])
            throw std::runtime_error("хост получил неверные параметры при перетаскивании");
        controller.setParamNormalized(tag, f);
        controller.setParamNormalized(tag+1, 0.5);
    }
    std::puts("три точки передают частоту и усиление хосту, добротность не меняется");
}

void testEditor(IEditController& controller, const char* preview)
{
    @autoreleasepool {
        [NSApplication sharedApplication];
        auto view = owned(controller.createView(ViewType::kEditor));
        ViewRect rect;
        if (!view || view->getSize(&rect) != kResultOk || rect.getWidth() != 900 ||
            rect.getHeight() != 626 || view->isPlatformTypeSupported(kPlatformTypeNSView) != kResultTrue)
            throw std::runtime_error("не найден редактор macos");
        NSView* parent = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 900, 626)];
        NSWindow* window = [[NSWindow alloc] initWithContentRect:parent.frame
            styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
        window.releasedWhenClosed = NO;
        window.contentView = parent;
        auto host = owned(new EditProbe);
        controller.setComponentHandler(host.get());
        int beforeClose = 0;
        for (int pass = 0; pass < 2; ++pass) {
            if (view->attached((__bridge void*)parent, kPlatformTypeNSView) != kResultOk ||
                parent.subviews.count != 1) throw std::runtime_error("не удалось открыть редактор");
            if (pass == 0) {
                NSView* panel = parent.subviews.firstObject;
                FUnknownPtr<IConnectionPoint> peer(&controller);
                HostMessage message;
                message.setMessageID("DwskrtwEQ.rate");
                message.getAttributes()->setFloat("hz", 48000);
                if (!peer || peer->notify(&message) != kResultOk)
                    throw std::runtime_error("редактор не получил частоту проекта");
                testDrag(panel, controller, *host);
                mouse(panel, NSEventTypeLeftMouseDown, 450, 445);
                for (int k = 0; k < 3; ++k) {
                    const auto old = controller.getParamNormalized(3+k);
                    mouse(panel, NSEventTypeLeftMouseDown, 81+300*k,570);
                    mouse(panel, NSEventTypeLeftMouseDragged, 81+300*k,552);
                    mouse(panel, NSEventTypeLeftMouseUp, 81+300*k,552);
                    if (std::abs(host->last[3+k] - old - .1) > 1e-6)
                        throw std::runtime_error("ошибка поворота ручки");
                    controller.setParamNormalized(3+k,old);
                }
                mouse(panel, NSEventTypeLeftMouseDown, 649,33);
                mouse(panel, NSEventTypeLeftMouseDown, 649,33);
                if (host->finished[9] != 2 || host->last[9] != 0)
                    throw std::runtime_error("ошибка кнопки обхода");
                auto* flat = render(panel);
                panel.needsDisplay = NO;
                NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:@"Silk Curve"
                                                      action:NSSelectorFromString(@"choose:") keyEquivalent:@""];
                item.tag = 1;
                [NSApp sendAction:item.action to:panel from:item];
                if (std::abs(host->last[4] - 7.0/24) > 1e-6)
                    throw std::runtime_error("пресет не отправлен хосту");
                beforeClose = host->finished[6];
                if (!panel.needsDisplay)
                    throw std::runtime_error("не запрошена перерисовка окна");
                auto* curve = render(panel);
                if (samePlot(flat, curve))
                    throw std::runtime_error("график не изменился после настройки полос");
                if (preview) {
                    NSData* png = [curve representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
                    if (![png writeToFile:[NSString stringWithUTF8String:preview] atomically:YES])
                        throw std::runtime_error("не удалось сохранить изображение");
                }
                message.getAttributes()->setFloat("hz", 96000);
                if (peer->notify(&message) != kResultOk || samePlot(curve, render(panel)))
                    throw std::runtime_error("график не учитывает частоту проекта");
            } else {
                // совмещаем точки, выбираем верхнюю полку и закрываем окно прямо во время жеста
                NSView* panel = parent.subviews.firstObject;
                for (unsigned i = 0; i < 3; ++i) {
                    controller.setParamNormalized(i * 3, 0.5);
                    controller.setParamNormalized(i * 3 + 1, 0.5);
                }
                render(panel);
                mouse(panel, NSEventTypeLeftMouseDown, 750, 440);
                mouse(panel, NSEventTypeLeftMouseDown, 462, 230);
                mouse(panel, NSEventTypeLeftMouseDragged, 1000, -50);
                if (host->last[6] != 1 || host->last[7] != 1)
                    throw std::runtime_error("ошибка выбора полосы или ограничения диапазона");
            }
            if (view->removed() != kResultOk || parent.subviews.count)
                throw std::runtime_error("редактор остался в окне хоста");
        }
        controller.setComponentHandler(nullptr);
        if (!host->valid || host->finished[6] != beforeClose+1 || host->finished[7] != beforeClose+1)
            throw std::runtime_error("при закрытии остался незавершённый жест");
        std::puts("редактор открывается повторно, график реагирует на параметры и частоту проекта");
    }
}
