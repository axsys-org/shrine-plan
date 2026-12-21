#include "gallery-paint.hpp"
#include "gesture-input.hpp"

@interface FoilView : ContactView <UITextFieldDelegate>
@end

@implementation FoilView {
    std::unique_ptr<Atlas> atlas;
    std::unique_ptr<GalleryPaint> paint;
    goobase::Scene scene;
    std::string pressed, focus, scroll;
    goobase::Gestures gestures;
    double offset, speed, last, tick;
    bool failed, scrolling;
    CADisplayLink *link;
    UITextField *editor;
}

- (void)fail:(const char *)message {
    failed=true;
    [link invalidate];
    NSLog(@"Goobase error: %s",message);
    auto label=[[UILabel alloc] initWithFrame:self.bounds];
    label.autoresizingMask=UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    label.numberOfLines=0;
    label.text=[NSString stringWithUTF8String:message];
    label.backgroundColor=UIColor.whiteColor;
    label.textColor=UIColor.blackColor;
    [self addSubview:label];
}

- (instancetype)initWithFrame:(CGRect)frame {
    if (!(self=[super initWithFrame:frame device:MTLCreateSystemDefaultDevice()])) return nil;
    self.paused=YES;
    self.framebufferOnly=NO; // Glass snapshots the preceding draw runs.
    self.enableSetNeedsDisplay=YES;
    self.multipleTouchEnabled=YES;
    try {
        auto dir=NSBundle.mainBundle.resourcePath;
        atlas=std::make_unique<Atlas>(dir);
        self.device=atlas->gpu;
        paint=std::make_unique<GalleryPaint>(dir.fileSystemRepresentation);
        scene.prepareProgram=paint->meshes.loader(atlas->gpu,dir);
        scene.open(dir.fileSystemRepresentation);
        gestures.open();
        __weak FoilView *weak=self;
        scene.ready=[weak](std::shared_ptr<goobase::Mesh> model){
            FoilView *view=weak;
            if(!view) return;
            auto &s=view->scene;
            auto slot=s.resources.find(model->binding);
            if(slot==s.resources.end() || slot->second!=model) return;
            if(model->immutable) {
                s.modelStatus(*model);
                [view setNeedsDisplay];
            } else if(s.active==model->binding)
                [view send:(goobase::Json{{"type","ready"},{"id",model->binding},{"value",model->projection}})];
        };
    } catch(const std::exception &e) { [self fail:e.what()]; }
    return self;
}

- (void)wake {
    if (failed || !self.window || link) return;
    link=[CADisplayLink displayLinkWithTarget:self selector:@selector(step:)];
    [link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
}
- (void)didMoveToWindow {
    [super didMoveToWindow];
    if(!self.window) { [link invalidate]; link=nil; [self closeEditor]; speed=0; }
    else if(tick || (paint && paint->animated)) [self wake];
}
- (void)send:(const goobase::Json &)event {
    if (failed) return;
    try {
        auto previous=scene.meta.is_null() ? std::string{} : scene.meta.value("page","");
        scene.send(event);
        if(!previous.empty() && scene.meta.at("page")!=previous) {
            gestures.reset(); pressed.clear(); scroll.clear(); speed=0; scrolling=false;
        }
        tick=0;
        if (scene.meta.value("tick",false) || scene.meta.contains("wakeAfterMs")) {
            tick=CACurrentMediaTime()+scene.meta.value("wakeAfterMs",0)/1000.;
            [self wake];
        }
        [self setNeedsDisplay];
    } catch(const std::exception &e) { [self fail:e.what()]; }
}
- (void)layoutSubviews {
    [super layoutSubviews];
    if(failed || !scene.gallery || !self.window) return;
    int w=lround(self.bounds.size.width),h=lround(self.bounds.size.height);
    if (!w || !h || (w==scene.width && h==scene.height)) return;
    [self cancelTouches];
    scene.width=w; scene.height=h;
    speed=0;
    [self send:(goobase::Json{{"type","viewport"},{"width",w},{"height",h}})];
}
- (void)drawRect:(CGRect)rect {
    if(failed || !scene.width) return;
    try {
        auto drawable=self.currentDrawable;
        if(!drawable) { [self setNeedsDisplay]; return; }
        paint->emit(scene,*atlas,CGSizeMake(drawable.texture.width,drawable.texture.height),pressed,focus);
        auto cmd=atlas->encode(*paint,drawable.texture,scene.width,scene.height,paint->runs);
        [cmd presentDrawable:drawable];
        [cmd commit];
        if(paint->animated) [self wake];
    } catch(const std::exception &e) { [self fail:e.what()]; }
}

- (void)advance:(double)delta {
    for(const auto &pane:scene.panes) if(pane.id==scroll) {
        offset=std::clamp(offset+delta,0.,double(pane.maximum));
        if(offset==0 || offset==pane.maximum) speed=0;
        if(lround(offset)!=pane.offset) [self send:(goobase::Json{{"type","scroll"},{"id",scroll},{"offset",lround(offset)}})];
        return;
    }
    speed=0;
}
- (void)step:(CADisplayLink *)sender {
    double now=CACurrentMediaTime();
    if (!scrolling && speed) {
        double dt=std::clamp(now-last,0.,.05);
        last=now;
        [self advance:speed*dt];
        speed*=exp(-5*dt);
        if(fabs(speed)<20) speed=0;
    }
    if(tick && now>=tick) [self send:(goobase::Json{{"type","tick"}})];
    if(paint->animated) [self setNeedsDisplay];
    else if(!tick && (!speed || scrolling)) { [link invalidate]; link=nil; }
}

- (void)textChanged:(UITextField *)field {
    if(field!=editor || field.markedTextRange) return;
    [self send:(goobase::Json{{"type","input"},{"id",focus},{"value",field.text.UTF8String}})];
}
- (BOOL)textFieldShouldReturn:(UITextField *)field {
    if(field.markedTextRange) return NO;
    [self send:(goobase::Json{{"type","key"},{"id",focus},{"key","Return"}})];
    [self closeEditor];
    return YES;
}
- (void)closeEditor {
    [editor resignFirstResponder];
    [editor removeFromSuperview];
    editor=nil;
    focus.clear();
}
- (void)tap:(const goo_scene::Item &)i {
    if(!i.enabled) return;
    if(i.editable() && !i.read_only && !foil_input::picker(i.kind.c_str())) {
        focus=i.id;
        editor=[[UITextField alloc] initWithFrame:CGRectMake(i.x+2,i.y+2,std::max(1.f,i.w-4),std::max(1.f,i.h-4))];
        editor.borderStyle=UITextBorderStyleRoundedRect;
        editor.delegate=self;
        editor.autocorrectionType=UITextAutocorrectionTypeNo;
        editor.autocapitalizationType=UITextAutocapitalizationTypeNone;
        editor.secureTextEntry=i.masked;
        editor.text=[NSString stringWithUTF8String:i.value.c_str()];
        editor.placeholder=[NSString stringWithUTF8String:i.placeholder.c_str()];
        editor.font=[UIFont systemFontOfSize:i.size];
        [editor addTarget:self action:@selector(textChanged:) forControlEvents:UIControlEventEditingChanged];
        [self addSubview:editor];
        [editor becomeFirstResponder];
        [self send:(goobase::Json{{"type","input-focus"},{"id",focus}})];
        return;
    }
    goobase::Json e={{"id",i.id},{"type","activate"}};
    int op=foil_input::press(i.interaction=="dismiss",foil_input::picker(i.kind.c_str()),i.direct,
                              i.boolean_input(),foil_input::exclusive(i.kind.c_str()),i.value=="true");
    switch(op) {
        case 0: return;
        case 2: e["type"]="combo"; e["action"]="open"; break;
        case 3: case 4: e["type"]="input"; e["value"]=op==3?"true":"false"; break;
        case 5: e["type"]="dismiss"; e["focus"]=focus; break;
    }
    [self send:e];
}
- (void)sample:(const TouchSample &)s {
    if(failed || !scene.gallery || !scene.width) return;
    try {
        bool down=s.op=="down";
        if(down) { [self closeEditor]; speed=0; }
        int index=down || s.op=="up" ? scene.display.pick(s.x,s.y) : -1;
        const auto *hit=index>=0 && scene.items[index].enabled ? &scene.items[index] : nullptr;
        std::string target=hit ? hit->id : "";
        auto role=!hit ? "surface" : hit->maximum>0 ? "slider" : hit->interaction=="drag" ? "drag" : "tap";
        goobase::Gestures::Panes panes;
        // The innermost scrollable ancestor wins separately in each direction.
        if(down) for(auto it=scene.panes.rbegin();it!=scene.panes.rend();++it) {
            if(!it->maximum || (scene.modal&&!it->modal) || !it->rect.contains(s.x,s.y)) continue;
            if(target.empty()) target=it->id;
            auto &forward=it->horizontal ? panes.left : panes.up;
            auto &back=it->horizontal ? panes.right : panes.down;
            if(forward.empty() && it->offset<it->maximum) forward=it->id;
            if(back.empty() && it->offset>0) back=it->id;
        }
        auto reply=gestures.send(s.op,s.pointer,s.device,s.x,s.y,s.pressure,s.time,target,role,panes);
        if(reply.pressed!=pressed) { pressed=reply.pressed; [self setNeedsDisplay]; }
        auto &op=reply.action;
        if(op.empty() || op=="press") return;
        if(op=="tap") { if(hit) [self tap:*hit]; return; }
        if(op=="scroll") {
            for(const auto &pane:scene.panes) if(pane.id==reply.target && (!scene.modal || pane.modal)) {
                if(!scrolling || scroll!=pane.id) speed=0;
                scrolling=true;
                scroll=pane.id; offset=pane.offset;
                double delta=-(reply.horizontal ? reply.dx : reply.dy);
                speed=std::clamp(.4*speed+.6*delta/std::max(.008,reply.elapsed*.001),-3800.,3800.);
                [self advance:delta];
                return;
            }
            return;
        }
        if(op=="stop" || op=="coast") {
            if(scroll!=reply.target) return;
            scrolling=false; last=CACurrentMediaTime();
            if(op=="stop") speed=0;
            else if(speed) [self wake];
            return;
        }
        for(auto &i:scene.items) if(i.id==reply.target) {
            if(op!="cancel" && (!i.enabled || foil_input::scope(scene.modal,i.modal,i.interaction=="dismiss")==0)) return;
            if(op=="slide") {
                auto value=std::to_string(i.slider_position(s.x));
                if(value!=i.value) [self send:(goobase::Json{{"type","input"},{"id",i.id},{"value",value}})];
            } else {
                [self send:(goobase::Json{{"type","drag"},{"id",i.id},{"phase",op},
                    {"x",lround(s.x-i.x)},{"y",lround(s.y-i.y)},{"dx",reply.dx},{"dy",reply.dy},
                    {"device",s.device},{"pointer",s.pointer},{"pressure",reply.pressure},{"timeMs",s.time}})];
            }
            return;
        }
    } catch(const std::exception &e) { [self fail:e.what()]; }
}
@end
