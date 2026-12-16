#import <Cocoa/Cocoa.h>

#include "editor.h"
#include "parameters.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include <cstring>

namespace {
constexpr int width = 900, height = 626;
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

struct Plot {
    NSPoint dots[3]{};
    double octaves = 0, limit = 12, maxHz = 20000;
    DwskrtwEQ::Settings bands{};
};

void point(NSPoint p, int band, bool selected)
{
    const unsigned rgb = accents[band];
    auto circle = [p](double r) {
        return [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(p.x - r, p.y - r, 2*r, 2*r)];
    };
    [color(rgb, 0.13) setFill];
    [circle(selected ? 22 : 16) fill];
    [color(0x0d111b) setFill];
    [circle(selected ? 15 : 12) fill];
    [color(rgb) setFill];
    [circle(10) fill];
    if (selected) {
        [color(rgb) setStroke];
        NSBezierPath* ring = circle(15);
        ring.lineWidth = 1.5;
        [ring stroke];
    }
    text([NSString stringWithFormat:@"%d", band + 1], p.x, p.y, 12, 0x10131c, 0.5, true);
}

void hint(const Plot& plot, int band)
{
    const auto p = plot.dots[band];
    const auto& b = plot.bands[band];
    const double x = std::clamp<double>(p.x, 100, width - 100);
    const double y = p.y < 140 ? p.y + 43 : p.y - 43;
    auto* box = [NSBezierPath bezierPathWithRoundedRect:NSMakeRect(x-84, y-15, 168, 30)
                                               xRadius:7 yRadius:7];
    [color(0x191e2a, 0.98) setFill];
    [box fill];
    [color(accents[band], 0.55) setStroke];
    [box stroke];
    text([NSString stringWithFormat:@"%.0f Hz", b.frequency], x-7, y, 13, 0xe9edf9, 1);
    text([NSString stringWithFormat:@"%+.1f dB", b.gain_db], x+7, y, 13, accents[band], 0, true);
}

void graph(const StereoEq& eq, Plot& plot)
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
    plot.limit = limit;
    plot.octaves = octaves;
    plot.maxHz = std::min(20000.0, eq.sample_rate * 0.49);
    auto y = [limit](double db) { return center - 132 * db / limit; };
    for (int i = 0; i < 3; ++i) {
        const auto f = plot.bands[i].frequency;
        plot.dots[i] = NSMakePoint(x(f), y(stereo_eq_response_db(&eq, f)));
    }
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
constexpr double presets[][9] = {
    {120,0,.71,1000,0,1,7500,0,.71},
    {135,6.5,.83,1100,-5,1.08,6100,5.5,.81},
    {125,-5,.74,2950,3.8,1.32,9400,4,.72},
    {170,4,.7,790,2,.81,5200,-5,.8}
};
NSArray* namesForMenu() { return @[@"Flat", @"Silk Curve", @"Vocal Air", @"Warm Tape"]; }

void controls(DwskrtwEQ::EditorController* owner, int selected)
{
    NSString* title = @"Custom";
    for (int i = 0; i < 4; ++i) {
        bool match = true;
        for (unsigned j = 0; j < 9; ++j)
            if (std::abs(owner->getParamNormalized(j) -
                         owner->plainParamToNormalized(j, presets[i][j])) > 1e-7) match = false;
        if (match) title = namesForMenu()[i];
    }
    [color(0x12151d) setFill];
    [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(362,15,176,36) xRadius:8 yRadius:8] fill];
    text(title, 444, 33, 14, 0xeff1fa, .5, true);
    text(@"⌄", 518, 30, 17, 0xc3c6d4, .5);
    const bool bypass = owner->getParamNormalized(9) >= .5;
    const unsigned power = bypass ? 0xffb574 : 0x59f4cd;
    text(bypass ? @"BYPASS" : @"ON", 627, 33, 12, power, 1, true);
    auto* arc = [NSBezierPath bezierPath];
    [arc appendBezierPathWithArcWithCenter:NSMakePoint(649,33) radius:10 startAngle:-55 endAngle:235];
    arc.lineWidth = 2;
    [color(power) setStroke];
    [arc stroke];
    line(649,21,649,32,color(power),2);

    gradient(NSMakeRect(0,514,width,112),0x212530,0x151820);
    const auto c = accents[selected];
    NSArray* labels = @[@"частота", @"усиление", @"добротность"];
    for (int i = 0; i < 3; ++i) {
        const double x = 81 + i*300, y = 570;
        const int tag = 3*selected+i;
        const double v = owner->getParamNormalized(tag);
        const double plain = owner->normalizedParamToPlain(tag,v);
        auto pos = [=](double a, double r) {
            const double angle = (a-.5)*1.5*M_PI;
            return NSMakePoint(x+r*std::sin(angle),y-r*std::cos(angle));
        };
        for (int k = 0; k <= 30; ++k) {
            const auto a = pos(k/30.,41), b = pos(k/30., k%5 ? 43 : 46);
            line(a.x,a.y,b.x,b.y,color(0x858ea5));
        }
        for (int pass = 0; pass < 2; ++pass) {
            const double from = pass && i == 1 ? .5 : 0;
            const double to = pass ? v : 1;
            auto* ring = [NSBezierPath bezierPath];
            [ring moveToPoint:pos(from,36)];
            for (int k=1; k<=96; ++k) [ring lineToPoint:pos(from+(to-from)*k/96.,36)];
            ring.lineWidth = 3;
            [color(pass ? c : 0x0b0c13) setStroke];
            [ring stroke];
        }
        auto* face = [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x-30,y-30,60,60)];
        NSGradient* g = [[NSGradient alloc] initWithStartingColor:color(0x565e70)
                                                     endingColor:color(0x222632)];
        [g drawInBezierPath:face angle:90];
        auto a = pos(v,15), b = pos(v,26);
        line(a.x,a.y,b.x,b.y,color(c),3);
        text(labels[i],x+65,555,13,0xb6bed0);
        NSString* value = i == 0 ? [NSString stringWithFormat:@"%.0f Hz",plain] :
                          i == 1 ? [NSString stringWithFormat:@"%+.1f dB",plain] :
                                   [NSString stringWithFormat:@"%.2f",plain];
        text(value,x+65,582,21,0xf4f5ff,0,true);
    }
}
} // namespace

@interface DwskrtwEQPanel : NSView {
    Plot _plot;
    int _selected, _drag, _knob;
    double _start;
    NSPoint _origin;
    StereoEqBandSettings _initial;
    double _limit;
    bool _movedX;
}
- (void)finishDrag;
@property(nonatomic, assign) DwskrtwEQ::EditorController* owner;
@end

@implementation DwskrtwEQPanel
- (instancetype)initWithFrame:(NSRect)frame
{
    self = [super initWithFrame:frame];
    if (self) {
        _selected = 1;
        _knob = -1;
        _drag = -1;
    }
    return self;
}

- (void)finishDrag
{
    if (_knob >= 0) {
        const int tag = _knob;
        _knob = -1;
        if (self.owner) self.owner->endEdit(tag);
    }
    if (_drag < 0) return;
    const int tag = 3 * _drag;
    _drag = -1;
    if (self.owner) {
        self.owner->endEdit(tag + 1);
        self.owner->endEdit(tag);
    }
    self.needsDisplay = YES;
}

- (void)viewWillMoveToWindow:(NSWindow*)window
{
    if (!window) [self finishDrag];
    [super viewWillMoveToWindow:window];
}

- (void)change:(int)tag value:(double)v
{
    auto* c = self.owner;
    if (!c || c->getParamNormalized(tag) == v) return;
    c->beginEdit(tag);
    c->setParamNormalized(tag,v);
    c->performEdit(tag,v);
    c->endEdit(tag);
}

- (void)choose:(NSMenuItem*)item
{
    if (!self.owner || item.tag < 0 || item.tag >= 4) return;
    for (int i = 0; i < 9; ++i)
        [self change:i value:self.owner->plainParamToNormalized(i,presets[item.tag][i])];
}

- (void)mouseDown:(NSEvent*)event
{
    [self finishDrag];
    if (!self.owner || _plot.octaves <= 0) return;
    const auto p = [self convertPoint:event.locationInWindow fromView:nil];
    if (NSPointInRect(p, NSMakeRect(362,15,176,36))) {
        NSMenu* menu = [[NSMenu alloc] initWithTitle:@"Presets"];
        for (NSString* name in namesForMenu()) {
            NSMenuItem* item = [menu addItemWithTitle:name action:@selector(choose:) keyEquivalent:@""];
            item.target = self;
            item.tag = menu.numberOfItems - 1;
        }
        [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(362,52) inView:self];
        return;
    }
    if (NSPointInRect(p, NSMakeRect(572,12,100,42))) {
        [self change:9 value:(self.owner->getParamNormalized(9) < .5 ? 1 : 0)];
        return;
    }
    if (p.y >= 514) {
        const int i = std::clamp(int(p.x/300),0,2);
        if (std::hypot(p.x-81-300*i,p.y-570)>48) return;
        _knob = 3*_selected+i;
        _origin = p;
        _start = self.owner->getParamNormalized(_knob);
        self.owner->beginEdit(_knob);
        return;
    }
    if (p.y >= 404) {
        // нижняя панель позволяет выбрать полосу даже при совпадении точек
        _selected = std::clamp(int(p.x / 300), 0, 2);
        self.needsDisplay = YES;
        return;
    }
    double best = 19;
    for (int i = 0; i < 3; ++i) {
        const auto dot = _plot.dots[i];
        const double distance = std::hypot(p.x - dot.x, p.y - dot.y);
        if (distance < best || (i == _selected && distance == best)) {
            _drag = i;
            best = distance;
        }
    }
    if (_drag < 0) return;
    _selected = _drag;
    _origin = p;
    _movedX = false;
    _initial = _plot.bands[_drag];
    _limit = _plot.limit;
    self.owner->beginEdit(3 * _drag);
    self.owner->beginEdit(3 * _drag + 1);
    self.needsDisplay = YES;
}

- (void)mouseDragged:(NSEvent*)event
{
    auto* controller = self.owner;
    if (!controller) return;
    if (_knob >= 0) {
        const auto cursor = [self convertPoint:event.locationInWindow fromView:nil];
        const double v = std::clamp(_start + (_origin.y - cursor.y)/180.0, 0.0, 1.0);
        controller->setParamNormalized(_knob,v);
        controller->performEdit(_knob,v);
        return;
    }
    if (_drag < 0) return;
    const auto p = [self convertPoint:event.locationInWindow fromView:nil];
    const int tag = 3 * _drag;
    auto send = [controller](unsigned param, double plain) {
        const double v = controller->plainParamToNormalized(param, plain);
        if (std::abs(v - controller->getParamNormalized(param)) < 1e-12) return;
        controller->setParamNormalized(param, v);
        controller->performEdit(param, v);
    };
    // захват за край точки не должен менять настройку до движения мыши
    if (p.x != _origin.x || _movedX) {
        _movedX = true;
        const double f = _initial.frequency * std::exp2((p.x - _origin.x) * _plot.octaves / span);
        send(tag, std::clamp(f, 20.0, _plot.maxHz));
    }
    // в середине перехода полки отклик равен половине её усиления в дб
    const double delta = (_origin.y - p.y) * _limit / 132;
    send(tag + 1, std::clamp(_initial.gain_db + delta * (_drag == 1 ? 1 : 2), -12.0, 12.0));
}

- (void)mouseUp:(NSEvent*)event { [self finishDrag]; }

- (BOOL)isFlipped { return YES; }
- (void)drawRect:(NSRect)dirty
{
    auto* controller = self.owner;
    if (!controller) return;
    const double reported = controller->displayRate();
    const double rate = reported > 0 ? reported : 48000.0;
    auto& bands = _plot.bands;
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
    _plot.octaves = 0;
    if (stereo_eq_init(&eq, rate, bands.data())) graph(eq, _plot);
    footer(bands);
    controls(controller, _selected);
    if (_plot.octaves <= 0) return;
    line(_selected * 300 + 1, 405, _selected * 300 + 299, 405, color(accents[_selected]), 2);
    for (int i = 0; i < 3; ++i) {
        if (i != _selected) point(_plot.dots[i], i, false);
    }
    point(_plot.dots[_selected], _selected, true);
    if (_drag >= 0) hint(_plot, _drag);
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
        [panel finishDrag];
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
