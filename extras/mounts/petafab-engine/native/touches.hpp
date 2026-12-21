#pragma once
// UIKit tracks physical contacts. Foil decides whether each one captures a
// control, how it moves that control and when its capture becomes invalid.
struct TouchSample {
    std::string_view op;
    std::string device;
    NSUInteger pointer;
    bool primary, ended;
    int x, y;
    unsigned pressure;
    uint64_t time;
};

@interface ContactView : MTKView
- (void)sample:(const TouchSample &)contact;
- (void)cancelTouches;
@end

@implementation ContactView {
    NSMapTable<UITouch *,NSNumber *> *contacts;
    NSUInteger serial, primary;
}
- (void)sample:(const TouchSample &)contact { [self doesNotRecognizeSelector:_cmd]; }
- (void)deliver:(const char *)op touches:(NSSet<UITouch *> *)touches ended:(BOOL)end {
    for(UITouch *touch in touches) {
        NSNumber *number=[contacts objectForKey:touch];
        if(!number) {
            if(strcmp(op,"down") || (!self.multipleTouchEnabled && contacts.count)) continue;
            if(!contacts) contacts=[NSMapTable strongToStrongObjectsMapTable];
            number=@(self.multipleTouchEnabled ? ++serial : 0);
            if(!contacts.count) primary=number.unsignedIntegerValue;
            [contacts setObject:number forKey:touch];
        }
        if(end) [contacts removeObjectForKey:touch];
        CGPoint p=[touch locationInView:self];
        const char *device=touch.type==UITouchTypePencil ? "pen" :
                           touch.type==UITouchTypeIndirectPointer ? "mouse" : "touch";
        unsigned pressure=end ? 0 : touch.maximumPossibleForce>0 ?
            lround(1000*std::clamp(touch.force/touch.maximumPossibleForce,0.0,1.0)) : 500;
        NSUInteger index=number.unsignedIntegerValue;
        [self sample:(TouchSample{op,device,index,index==primary,bool(end),int(floor(p.x)),int(floor(p.y)),
                                 pressure,uint64_t(llround(touch.timestamp*1000))})];
    }
}
- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    [self deliver:"down" touches:touches ended:NO];
}
- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    [self deliver:"move" touches:touches ended:NO];
}
- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    [self deliver:"up" touches:touches ended:YES];
}
- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    [self deliver:"cancel" touches:touches ended:YES];
}
- (void)cancelTouches {
    if(contacts.count) [self deliver:"cancel" touches:[NSSet setWithArray:contacts.keyEnumerator.allObjects] ended:YES];
}
- (void)didMoveToWindow {
    [super didMoveToWindow];
    if(!self.window) [self cancelTouches];
}
@end
