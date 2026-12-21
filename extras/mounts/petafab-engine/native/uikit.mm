// UIKit delivers points in the safe area. Slug evaluates at drawable resolution.
#import <UIKit/UIKit.h>
#import <MetalKit/MetalKit.h>
// Keep the renderer’s opaque binary16 distinct from ARM NEON’s scalar.
#define float16_t AtlasHalfBits
#include <NoGraphicsAPIUtility/shader_types.h>
#undef float16_t
#include "atlas-metal.hpp"
#include "touches.hpp"

#ifdef GOO_GALLERY_ROOT
#include "gallery-view.hpp"
#else
@interface FoilView : ContactView
@end

@implementation FoilView {
    FoilStage stage;
    Paint paint;
    std::vector<byte> storage;
    std::unique_ptr<Atlas> atlas;
    bool failed;
}
- (instancetype)initWithFrame:(CGRect)frame {
    if (!(self = [super initWithFrame:frame device:MTLCreateSystemDefaultDevice()])) return nil;
    self.paused = YES;
    self.enableSetNeedsDisplay = YES;
    self.colorPixelFormat = MTLPixelFormatBGRA8Unorm;
    try {
        auto dir = NSBundle.mainBundle.resourcePath;
        atlas = std::make_unique<Atlas>(dir);
        self.device = atlas->gpu;
        auto site = [dir stringByAppendingPathComponent:@"site"];
        stage.open(site.fileSystemRepresentation,"/io/render/metal|/io/text/outlines/bundle|"
                                                "/io/input/pointer/single|/io/input/pointer/multi");
        self.multipleTouchEnabled = stage.uses("/io/input/pointer/multi");
        storage.resize(PathStore::storage);
        paint.open({{storage.data(),storage.data(),storage.size()}},site.fileSystemRepresentation);
    } catch (const std::exception &e) { [self fail:e.what()]; }
    return self;
}

- (void)fail:(const char *)message {
    failed = true;
    NSLog(@"Foil stage failed: %s",message);
    auto label = [[UILabel alloc] initWithFrame:self.bounds];
    label.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    label.numberOfLines = 0;
    label.text = [NSString stringWithUTF8String:message];
    label.backgroundColor = UIColor.whiteColor;
    label.textColor = UIColor.blackColor;
    [self addSubview:label];
}

- (void)layoutSubviews {
    [super layoutSubviews];
    if (failed || !atlas || !self.window) return;
    int w = lround(self.bounds.size.width), h = lround(self.bounds.size.height);
    if (!w || !h || (!stage.state.is_null() && w == stage.width && h == stage.height)) return;
    try {
        [self cancelTouches];
        stage.send("resize",w,h);
        [self setNeedsDisplay];
    } catch (const std::exception &e) { [self fail:e.what()]; }
}

- (void)drawRect:(CGRect)rect {
    if (failed || stage.state.is_null()) return;
    try {
        paint.prepare(stage,[&] { atlas->invalidate(); });
        auto drawable = self.currentDrawable;
        if (!drawable) { [self setNeedsDisplay]; return; }
        auto cmd = atlas->encode(paint,drawable.texture,stage.width,stage.height);
        [cmd presentDrawable:drawable];
        [cmd commit];
    } catch (const std::exception &e) { [self fail:e.what()]; }
}

- (void)sample:(const TouchSample &)s {
    if (failed || stage.state.is_null()) return;
    try {
        std::string attrs = (s.primary ? "00000000|" : "00000010|") + s.device + "|" +
            s.device + std::to_string(s.pointer) + "|" + std::to_string(s.pressure) + (s.ended ? "|0" : "|1");
        if (stage.send(std::string(s.op),s.x,s.y,"",attrs)) [self setNeedsDisplay];
    } catch (const std::exception &e) { [self fail:e.what()]; }
}
@end

#endif

@interface MondoScene : UIResponder <UIWindowSceneDelegate>
@property(nonatomic,strong) UIWindow *window;
@end
@implementation MondoScene
- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session options:(UISceneConnectionOptions *)options {
    self.window = [[UIWindow alloc] initWithWindowScene:(UIWindowScene *)scene];
    auto controller = [UIViewController new];
    self.window.rootViewController = controller;
    auto root = controller.view;
    root.backgroundColor = UIColor.whiteColor;
    auto view = [[FoilView alloc] initWithFrame:root.bounds];
    view.translatesAutoresizingMaskIntoConstraints = NO;
    [root addSubview:view];
    auto area = root.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[
        [view.topAnchor constraintEqualToAnchor:area.topAnchor],
        [view.bottomAnchor constraintEqualToAnchor:area.bottomAnchor],
        [view.leadingAnchor constraintEqualToAnchor:area.leadingAnchor],
        [view.trailingAnchor constraintEqualToAnchor:area.trailingAnchor]]];
    [self.window makeKeyAndVisible];
}
@end
@interface MondoApp : UIResponder <UIApplicationDelegate>
@end
@implementation MondoApp
@end
int main(int argc, char **argv) {
    @autoreleasepool { return UIApplicationMain(argc,argv,nil,NSStringFromClass(MondoApp.class)); }
}
