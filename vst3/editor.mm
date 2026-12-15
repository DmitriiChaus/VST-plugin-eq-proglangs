#import <Cocoa/Cocoa.h>

#include "editor.h"
#include "parameters.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include <cstring>

namespace {
constexpr int width = 900, height = 514;
constexpr int left = 56, right = 868, center = 230, span = right - left;
constexpr unsigned accents[] = {0x59f4cd, 0xb59aff, 0xffb574};

NSColor* color(unsigned rgb, double alpha = 1)
{
    return [NSColor colorWithSRGBRed:(rgb >> 16) / 255.0 green:((rgb >> 8) & 255) / 255.0
                               blue:(rgb & 255) / 255.0 alpha:alpha];
}

void text(NSString* s, double x, double y, double size, unsigned rgb,
          double align = 0, bool bold = false)
{
    NSFont* font = [NSFont monospacedDigitSystemFontOfSize:size
                      weight:bold ? NSFontWeightSemibold : NSFontWeightRegular];
    NSDictionary* attrs = @{NSFontAttributeName:font, NSForegroundColorAttributeName:color(rgb)};
    const auto box = [s sizeWithAttributes:attrs];
    [s drawAtPoint:NSMakePoint(x - align * box.width, y - box.height / 2) withAttributes:attrs];
}

void line(double x, double y, double x2, double y2, NSColor* ink, double thickness = 1)
{
    [ink setStroke];
    auto* p = [NSBezierPath bezierPath];
    p.lineWidth = thickness;
    p.lineCapStyle = NSLineCapStyleRound;
    [p moveToPoint:NSMakePoint(x, y)];
    [p lineToPoint:NSMakePoint(x2, y2)];
    [p stroke];
}

void gradient(NSRect rect, unsigned top, unsigned bottom)
{
    NSGradient* g = [[NSGradient alloc] initWithStartingColor:color(top) endingColor:color(bottom)];
    [g drawInRect:rect angle:90];
}

void header(double rate)
{
    gradient(NSMakeRect(0, 0, width, 66), 0x30333e, 0x1b1e26);
    for (int i = 0; i < 4; ++i) {
        const double x = 25 + i * 7;
        const double h = i == 0 || i == 3 ? 6 : 10;
        line(x, 33 + h, x + h * 0.8, 33 - h, color(accents[i < 2 ? 0 : i - 1]), 3.8);
    }
    text(@"DwskrtwEQ", 67, 33, 22, 0xf1f4fc, 0, true);
    line(212, 24, 212, 42, color(0x505664));
    text(@"PARAMETRIC  EQ", 231, 34, 11, 0xa9b1c6, 0, true);
    text(@"STEREO", 740, 34, 11, 0xb5bdd0, 1, true);
    line(758, 25, 758, 41, color(0x505664));
    NSString* label = rate > 0 ? [NSString stringWithFormat:@"%g kHz", rate / 1000] : @"≈ 48 kHz";
    text(label, right, 33, 14, 0xe7ebf7, 1);
}

void graph(const StereoEq& eq)
{
    gradient(NSMakeRect(0, 66, width, 338), 0x0d111b, 0x141724);
    // одинаковая ширина на графике соответствует одинаковому отношению частот
    const double upper = std::min(20000.0, eq.sample_rate * 0.5);
    if (upper <= 20.0) return;
    const double octaves = std::log2(upper / 20.0);
    auto x = [octaves](double f) { return left + span * std::log2(f / 20.0) / octaves; };
    std::array<double, span + 1> response{};
    double peak = 12;
    for (int i = 0; i <= span; ++i) {
        const double f = std::min(upper, 20 * std::exp2(octaves * i / span));
        response[i] = stereo_eq_response_db(&eq, f);
        peak = std::max(peak, std::abs(response[i]));
    }
    // при наложении полос сумма может выйти за пределы одной ручки
    const double limit = std::ceil(peak / 6) * 6;
    auto y = [limit](double db) { return center - 132 * db / limit; };
    for (int base = 10; base <= 10000; base *= 10) {
        for (int k = 1; k < 10; ++k) {
            const int f = k * base;
            if (f < 20 || f > upper) continue;
            const bool major = k == 1 || k == 2 || k == 5;
            const double px = std::floor(x(f)) + 0.5;
            line(px, 98, px, 362, color(0xb7c7e7, major ? 0.15 : 0.055));
            if (major) {
                NSString* tick = f < 1000 ? [NSString stringWithFormat:@"%d", f]
                                           : [NSString stringWithFormat:@"%dk", f / 1000];
                text(tick, px, 382, 12, 0xa7b0c5, 0.5);
            }
        }
    }
    for (int n = -4; n <= 4; ++n) {
        const double db = n * limit / 4;
        const double py = y(db) + 0.5;
        line(left, py, right, py, color(0xbcc9ef, n == 0 ? 0.38 : n % 2 ? 0.06 : 0.14));
        if (n % 2 == 0) {
            text(n ? [NSString stringWithFormat:@"%+.0f", db] : @"0", left - 12, py,
                 12, 0xa7b0c5, 1);
        }
    }
    text(@"dB", 22, 382, 11, 0x828da6, 0.5);
    auto* curve = [NSBezierPath bezierPath];
    [curve moveToPoint:NSMakePoint(left, y(response[0]))];
    for (int i = 1; i <= span; ++i) {
        [curve lineToPoint:NSMakePoint(left + i, y(response[i]))];
    }
    NSBezierPath* fill = [curve copy];
    [fill lineToPoint:NSMakePoint(right, center)];
    [fill lineToPoint:NSMakePoint(left, center)];
    [fill closePath];
    NSGradient* tint = [[NSGradient alloc] initWithColors:@[color(accents[0]), color(accents[0]),
        color(accents[1]), color(accents[1]), color(accents[2]), color(accents[2])]];
    CGContextRef ctx = NSGraphicsContext.currentContext.CGContext;
    CGContextSaveGState(ctx);
    CGContextSetAlpha(ctx, 0.14);
    [tint drawInBezierPath:fill angle:0];
    CGContextRestoreGState(ctx);
    [color(0xb2bfff, 0.4) setStroke];
    CGContextSaveGState(ctx);
    CGContextSetShadowWithColor(ctx, CGSizeZero, 9, color(0xb2bfff, 0.8).CGColor);
    curve.lineWidth = 3;
    [curve stroke];
    CGContextRestoreGState(ctx);
    // ограничиваем градиент узкой областью вдоль самой кривой
    CGContextSaveGState(ctx);
    CGContextBeginPath(ctx);
    CGContextMoveToPoint(ctx, left, y(response[0]));
    for (int i = 1; i <= span; ++i) CGContextAddLineToPoint(ctx, left + i, y(response[i]));
    CGContextSetLineWidth(ctx, 2.4);
    CGContextSetLineJoin(ctx, kCGLineJoinRound);
    CGContextReplacePathWithStrokedPath(ctx);
    CGContextClip(ctx);
    [tint drawFromPoint:NSMakePoint(left, center) toPoint:NSMakePoint(right, center) options:0];
    CGContextRestoreGState(ctx);
}

void footer(const DwskrtwEQ::Settings& bands)
{
    gradient(NSMakeRect(0, 404, width, 110), 0x292d38, 0x1b1e26);
    NSArray* names = @[@"Low Shelf", @"Peak", @"High Shelf"];
    for (int i = 0; i < 3; ++i) {
        const auto& b = bands[i];
        const double x = 300 * i;
        if (i) line(x, 422, x, 496, color(0x444955));
        const auto c = accents[i];
        auto* icon = [NSBezierPath bezierPath];
        double start = i == 0 ? 431 : 443;
        [icon moveToPoint:NSMakePoint(x + 25, start)];
        if (i == 1) {
            [icon curveToPoint:NSMakePoint(x + 53, 443) controlPoint1:NSMakePoint(x + 39, 426)
                 controlPoint2:NSMakePoint(x + 39, 426)];
        } else {
            const double end = i == 0 ? 443 : 431;
            [icon curveToPoint:NSMakePoint(x + 53, end) controlPoint1:NSMakePoint(x + 43, start)
                 controlPoint2:NSMakePoint(x + 35, end)];
        }
        icon.lineWidth = 2;
        [color(c) setStroke];
        [icon stroke];
        text(names[i], x + 65, 437, 15, 0xe8ecf7, 0, true);
        text([NSString stringWithFormat:@"%+.1f dB", b.gain_db], x + 274, 437, 17, c, 1, true);
        NSString* freq = b.frequency < 1000 ? [NSString stringWithFormat:@"%.0f Hz", b.frequency]
                                             : [NSString stringWithFormat:@"%.2f kHz", b.frequency / 1000];
        text(freq, x + 25, 477, 20, 0xe8ecf7);
        text([NSString stringWithFormat:@"Q  %.2f", b.q], x + 274, 477, 14, 0xbac2d7, 1);
    }
}
} // namespace

@interface DwskrtwEQPanel : NSView
@property(nonatomic, assign) DwskrtwEQ::EditorController* owner;
@end

@implementation DwskrtwEQPanel
- (BOOL)isFlipped { return YES; }
- (void)drawRect:(NSRect)dirty
{
    auto* controller = self.owner;
    if (!controller) return;
    const double reported = controller->displayRate();
    const double rate = reported > 0 ? reported : 48000.0;
    DwskrtwEQ::Settings bands{};
    for (unsigned i = 0; i < 3; ++i) {
        const auto read = [controller, i](unsigned index) {
            const unsigned tag = i * 3 + index;
            return controller->normalizedParamToPlain(tag, controller->getParamNormalized(tag));
        };
        bands[i] = {std::min(read(0), rate * 0.49), read(1), read(2)};
    }
    // отдельная копия фильтров для графика не затрагивает историю аудиопотока
    StereoEq eq{};
    header(reported);
    if (stereo_eq_init(&eq, rate, bands.data())) graph(eq);
    footer(bands);
}
@end

namespace DwskrtwEQ {
class MacEditor final : public EditorView {
    DwskrtwEQPanel* panel = nil;
public:
    explicit MacEditor(EditorController* owner) : EditorView(owner)
    {
        setRect(ViewRect(0, 0, width, height));
    }
    ~MacEditor() override { if (panel) removed(); }

    tresult PLUGIN_API isPlatformTypeSupported(FIDString type) override
    {
        return type && !std::strcmp(type, kPlatformTypeNSView) ? kResultTrue : kResultFalse;
    }

    tresult PLUGIN_API attached(void* parent, FIDString type) override
    {
        if (!parent || panel || isPlatformTypeSupported(type) != kResultTrue) return kResultFalse;
        panel = [[DwskrtwEQPanel alloc] initWithFrame:NSMakeRect(0, 0, width, height)];
        panel.owner = static_cast<EditorController*>(getController());
        [(__bridge NSView*)parent addSubview:panel];
        return EditorView::attached(parent, type);
    }

    tresult PLUGIN_API removed() override
    {
        if (!panel) return kResultFalse;
        panel.owner = nullptr;
        [panel removeFromSuperview];
        panel = nil;
        return EditorView::removed();
    }

    void refresh() { panel.needsDisplay = YES; }
};

IPlugView* PLUGIN_API EditorController::createView(FIDString name)
{
    if (!name || std::strcmp(name, ViewType::kEditor)) return nullptr;
    return new MacEditor(this);
}

void EditorController::editorAttached(EditorView* view) { editors.push_back(view); }
void EditorController::editorRemoved(EditorView* view)
{
    editors.erase(std::remove(editors.begin(), editors.end(), view), editors.end());
}
void EditorController::refresh()
{
    for (auto* view : editors) static_cast<MacEditor*>(view)->refresh();
}

tresult PLUGIN_API EditorController::setParamNormalized(ParamID tag, ParamValue value)
{
    const auto result = EditController::setParamNormalized(tag, value);
    if (result == kResultOk) refresh();
    return result;
}

tresult PLUGIN_API EditorController::notify(IMessage* message)
{
    if (message && message->getMessageID() && !std::strcmp(message->getMessageID(), "DwskrtwEQ.rate")) {
        double hz = 0;
        auto* attrs = message->getAttributes();
        if (!attrs || attrs->getFloat("hz", hz) != kResultOk || !std::isfinite(hz) || hz <= 0)
            return kResultFalse;
        rate = hz;
        refresh();
        return kResultOk;
    }
    return EditController::notify(message);
}
} // namespace DwskrtwEQ
