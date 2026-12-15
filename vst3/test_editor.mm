#import <Cocoa/Cocoa.h>

#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"

#include <cstring>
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

void testEditor(IEditController& controller, const char* preview)
{
    @autoreleasepool {
        [NSApplication sharedApplication];
        auto view = owned(controller.createView(ViewType::kEditor));
        ViewRect rect;
        if (!view || view->getSize(&rect) != kResultOk || rect.getWidth() != 900 ||
            rect.getHeight() != 514 || view->isPlatformTypeSupported(kPlatformTypeNSView) != kResultTrue)
            throw std::runtime_error("не найден редактор macos");
        NSView* parent = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 900, 514)];
        NSWindow* window = [[NSWindow alloc] initWithContentRect:parent.frame
            styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
        window.releasedWhenClosed = NO;
        window.contentView = parent;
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
                auto* flat = render(panel);
                panel.needsDisplay = NO;
                const double values[] = {135, 6.5, 0.83, 1100, -5, 1.08, 6100, 5.5, 0.81};
                for (ParamID i = 0; i < 9; ++i)
                    controller.setParamNormalized(i, controller.plainParamToNormalized(i, values[i]));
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
            }
            if (view->removed() != kResultOk || parent.subviews.count)
                throw std::runtime_error("редактор остался в окне хоста");
        }
        std::puts("редактор открывается повторно, график реагирует на параметры и частоту проекта");
    }
}
