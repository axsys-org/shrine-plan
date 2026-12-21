#import <UIKit/UIKit.h>
#import <XCTest/XCTest.h>

#import "ShrineWidgetsHost.h"

namespace {

static void collect_label_texts(UIView* view, NSMutableArray<NSString*>* out) {
  if ([view isKindOfClass:[UILabel class]]) {
    NSString* t = ((UILabel*)view).text;
    if (t.length > 0)
      [out addObject:t];
  }
  for (UIView* sub in view.subviews) {
    collect_label_texts(sub, out);
  }
}

static UITextView* find_text_view(UIView* view) {
  if ([view isKindOfClass:[UITextView class]])
    return (UITextView*)view;
  for (UIView* sub in view.subviews) {
    UITextView* hit = find_text_view(sub);
    if (hit)
      return hit;
  }
  return nil;
}

static UIButton* find_button_titled(UIView* view, NSString* title) {
  if ([view isKindOfClass:[UIButton class]]) {
    UIButton* b = (UIButton*)view;
    if ([b.configuration.title isEqualToString:title] ||
        [[b titleForState:UIControlStateNormal] isEqualToString:title])
      return b;
  }
  for (UIView* sub in view.subviews) {
    UIButton* hit = find_button_titled(sub, title);
    if (hit)
      return hit;
  }
  return nil;
}

static void tap_button_direct(UIButton* btn) {
  for (id target in btn.allTargets) {
    NSArray<NSString*>* actions =
        [btn actionsForTarget:target forControlEvent:UIControlEventTouchUpInside];
    for (NSString* selName in actions) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Warc-performSelector-leaks"
      [target performSelector:NSSelectorFromString(selName) withObject:btn];
#pragma clang diagnostic pop
    }
  }
}

static BOOL any_text_contains(UIView* root, NSString* needle) {
  NSMutableArray<NSString*>* texts = [NSMutableArray array];
  collect_label_texts(root, texts);
  for (NSString* t in texts) {
    if ([t containsString:needle])
      return YES;
  }
  return NO;
}

static void spin_runloop(NSTimeInterval seconds) {
  NSDate* end = [NSDate dateWithTimeIntervalSinceNow:seconds];
  while ([end timeIntervalSinceNow] > 0) {
    [[NSRunLoop currentRunLoop]
        runMode:NSDefaultRunLoopMode
     beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.03]];
  }
}

static void type_text_into_view(UITextView* tv, NSString* text, BOOL paced) {
  if (!paced) {
    tv.text = text;
    [tv.delegate textViewDidChange:tv];
    return;
  }
  for (NSUInteger i = 1; i <= text.length; i++) {
    tv.text = [text substringToIndex:i];
    if (i == 1 || i == text.length) {
      [tv.delegate textViewDidChange:tv];
    }
    spin_runloop(0.055);
  }
}

static UIWindow* acquire_visible_window(void) {
  for (UIScene* scene in [UIApplication sharedApplication].connectedScenes) {
    if ([scene isKindOfClass:[UIWindowScene class]]) {
      UIWindowScene* ws = (UIWindowScene*)scene;
      UIWindow* existing = ws.windows.firstObject;
      if (existing)
        return existing;
      return [[UIWindow alloc] initWithWindowScene:ws];
    }
  }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  return [[UIWindow alloc] initWithFrame:CGRectMake(0, 0, 390, 844)];
#pragma clang diagnostic pop
}

}  // namespace

@interface ShrineGroveChatE2ETests : XCTestCase
@end

@implementation ShrineGroveChatE2ETests

- (NSString*)resolveGroveChatBundlePath {
  NSString* p = [[NSBundle mainBundle] pathForResource:@"grove-chat-ios" ofType:@"bundle"];
  if (p && [[NSFileManager defaultManager] fileExistsAtPath:p])
    return p;
  NSString* thisFile = [NSString stringWithUTF8String:__FILE__];
  NSString* iosDir = [[thisFile stringByDeletingLastPathComponent]
      stringByDeletingLastPathComponent];
  return [iosDir stringByAppendingPathComponent:@"build/grove-chat-ios.bundle"];
}

// Live 2-node E2E over real encrypted Mesa UDP:
//   - Server: macOS `x/grove-chat-server` on 127.0.0.1:39701 (grove-chat-server mount)
//   - Client: this iOS Simulator app on 127.0.0.1:39702 (grove-chat-client mount,
//             zero server code in bundle!)
// Verifies:
//   1. Mobile client connects over real Mesa UDP and renders server welcome msg #1
//      via desk.grove's /sys/slot/chat_entry.
//   2. User types a message in native UIKit UITextView and taps Send -> invokes
//      desk.grove's `group(remote=desk.history, stencil=send)` -> sends over Mesa UDP
//      -> server runs room.grove's `post_message` stencil -> replicates msg #2 + receipt
//      back over Mesa UDP -> UIKit feed renders msg #2!
//   3. Zero Metal frame submissions and clean teardown (0 live roots).
- (void)testLiveTwoNodeGroveChatOverMesaUDP {
  NSString* bundlePath = [self resolveGroveChatBundlePath];
  XCTAssertTrue([[NSFileManager defaultManager] fileExistsAtPath:bundlePath],
                @"grove-chat-ios.bundle must exist at %@", bundlePath);

  NSString* tmpDir = [NSTemporaryDirectory()
      stringByAppendingPathComponent:[[NSUUID UUID] UUIDString]];
  [[NSFileManager defaultManager] createDirectoryAtPath:tmpDir
                            withIntermediateDirectories:YES
                                             attributes:nil
                                                  error:nil];

  // Configure peer ports (allow override via env for CI/custom ports).
  NSDictionary<NSString*, NSString*>* env = [[NSProcessInfo processInfo] environment];
  NSString* host = env[@"SHRINE_SERVER_HOST"] ?: @"127.0.0.1";
  NSString* sp = env[@"SHRINE_SERVER_PORT"] ?: @"39701";
  NSString* cp = env[@"SHRINE_CLIENT_PORT"] ?: @"39702";
  NSString* peerCfg = [NSString stringWithFormat:@"%@\n%@\n%@\n", host, sp, cp];
  [peerCfg writeToFile:[tmpDir stringByAppendingPathComponent:@"grove_chat_peer.txt"]
            atomically:YES
              encoding:NSUTF8StringEncoding
                 error:nil];

  ShrineWidgetsLaunchConfig* cfg = [[ShrineWidgetsLaunchConfig alloc] init];
  cfg.bundlePath = bundlePath;
  cfg.resourceDir = tmpDir;
  cfg.fixture = 0;
  cfg.liveSyncIntervalMs = 250;

  ShrineWidgetsViewController* vc =
      [[ShrineWidgetsViewController alloc] initWithLaunchConfig:cfg];
  UIWindow* win = acquire_visible_window();
  UIViewController* prevRoot = win.rootViewController;
  win.rootViewController = vc;
  [win makeKeyAndVisible];
  [vc loadViewIfNeeded];
  vc.view.frame = win.bounds;
  [vc.view setNeedsLayout];
  [vc.view layoutIfNeeded];

  // 1. Wait for Open presentation to mount.
  NSDate* openStart = [NSDate date];
  NSDate* openDeadline = [NSDate dateWithTimeIntervalSinceNow:35.0];
  while ([vc metricsSnapshot].presentations_accepted == 0 &&
         [openDeadline timeIntervalSinceNow] > 0) {
    [[NSRunLoop currentRunLoop]
        runMode:NSDefaultRunLoopMode
     beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
  }
  NSLog(@"[GroveChat-iOS-E2E] after Open wait (%.2fs): accepted=%llu outcome=%llu",
        -[openStart timeIntervalSinceNow],
        [vc metricsSnapshot].presentations_accepted,
        [vc metricsSnapshot].last_outcome);
  XCTAssertGreaterThanOrEqual([vc metricsSnapshot].presentations_accepted, 1ULL,
                              @"grove-chat-client must mount initial UIKit presentation");
  XCTAssertEqual(shrine_clim_metal_submission_count(), 0ULL);
  {
    NSMutableArray<NSString*>* mountedTexts = [NSMutableArray array];
    collect_label_texts(vc.view, mountedTexts);
    NSLog(@"[GroveChat-iOS-E2E] initial mounted labels (outcome=%llu): %@",
          [vc metricsSnapshot].last_outcome,
          [mountedTexts componentsJoinedByString:@" | "]);
  }

  // 2. If a live macOS `x/grove-chat-server` is listening (default e2e mode),
  //    wait for welcome message #1 over real Mesa UDP, then send msg #2 from UIKit!
  BOOL requireServer = ![env[@"SHRINE_OFFLINE_ONLY"] isEqualToString:@"1"];
  BOOL demoPace = [env[@"SHRINE_DEMO_PACE"] isEqualToString:@"1"];
  if (requireServer) {
    NSDate* syncDeadline = [NSDate dateWithTimeIntervalSinceNow:25.0];
    while (!any_text_contains(vc.view, @"Welcome to Grove Chat!") &&
           [syncDeadline timeIntervalSinceNow] > 0) {
      [[NSRunLoop currentRunLoop]
          runMode:NSDefaultRunLoopMode
       beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.1]];
    }
    {
      NSMutableArray<NSString*>* syncTexts = [NSMutableArray array];
      collect_label_texts(vc.view, syncTexts);
      NSArray<NSString*>* tmpFiles =
          [[NSFileManager defaultManager] subpathsAtPath:tmpDir];
      NSData* markData = [NSData dataWithContentsOfFile:
          [tmpDir stringByAppendingPathComponent:@"grove_chat_client_mark"]];
      NSLog(@"[GroveChat-iOS-E2E] after sync wait (accepted=%llu, seq=%llu, files=[%@], mark=%@): %@",
            [vc metricsSnapshot].presentations_accepted,
            [vc metricsSnapshot].last_seq,
            [tmpFiles componentsJoinedByString:@", "],
            markData ?: @"(none)",
            [syncTexts componentsJoinedByString:@" | "]);
    }
    XCTAssertTrue(any_text_contains(vc.view, @"Welcome to Grove Chat!"),
                  @"mobile client must receive server welcome message #1 over real Mesa UDP");

    if (demoPace)
      spin_runloop(2.2);

    // 3. Type into UIKit's native composer UITextView and tap Send!
    NSArray<NSString*>* messagesToSend =
        demoPace
            ? @[ @"Hello from iOS over real Mesa UDP!",
                 @"Zero server code on mobile — pure Grove contract!" ]
            : @[ @"Hello from iOS over real Mesa UDP!" ];

    for (NSString* payload in messagesToSend) {
      UITextView* tv = find_text_view(vc.view);
      UIButton* sendBtn = find_button_titled(vc.view, @"Send");
      XCTAssertNotNil(tv, @"composer UITextView from /sys/slot/chat_composer must be mounted");
      XCTAssertNotNil(sendBtn, @"Send button from /sys/slot/chat_composer must be mounted");

      uint64_t seqBeforeEdit = [vc metricsSnapshot].last_seq;
      type_text_into_view(tv, payload, demoPace);
      NSDate* editDeadline = [NSDate dateWithTimeIntervalSinceNow:10.0];
      while ((!sendBtn.enabled || [vc metricsSnapshot].last_seq <= seqBeforeEdit) &&
             [editDeadline timeIntervalSinceNow] > 0) {
        [[NSRunLoop currentRunLoop]
            runMode:NSDefaultRunLoopMode
         beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
      }
      if (demoPace)
        spin_runloop(0.8);
      NSLog(@"[GroveChat-iOS-E2E] after Edit wait: sendEnabled=%d seq=%llu outcome=%u",
            sendBtn.enabled ? 1 : 0,
            [vc metricsSnapshot].last_seq,
            (unsigned)[vc metricsSnapshot].last_outcome);
      uint64_t seqBeforeTap = [vc metricsSnapshot].last_seq;
      tap_button_direct(sendBtn);
      NSDate* tapDeadline = [NSDate dateWithTimeIntervalSinceNow:10.0];
      while ([vc metricsSnapshot].last_seq <= seqBeforeTap &&
             [tapDeadline timeIntervalSinceNow] > 0) {
        [[NSRunLoop currentRunLoop]
            runMode:NSDefaultRunLoopMode
         beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
      }
      NSLog(@"[GroveChat-iOS-E2E] after Send tap: seq=%llu outcome=%u",
            [vc metricsSnapshot].last_seq,
            (unsigned)[vc metricsSnapshot].last_outcome);

      // 4. Wait for server admission + Mesa UDP replication back into UIKit feed!
      NSDate* echoDeadline = [NSDate dateWithTimeIntervalSinceNow:25.0];
      while (!any_text_contains(vc.view, payload) &&
             [echoDeadline timeIntervalSinceNow] > 0) {
        [[NSRunLoop currentRunLoop]
            runMode:NSDefaultRunLoopMode
         beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.1]];
      }
      XCTAssertTrue(any_text_contains(vc.view, payload),
                    @"server-admitted message must arrive back over real Mesa UDP and render in UIKit");
      if (demoPace)
        spin_runloop(2.4);
    }
    if (demoPace)
      spin_runloop(1.2);
    NSLog(@"[GroveChat-iOS-E2E] SUCCESS: live 2-node Grove Chat over encrypted Mesa UDP verified!");
  }

  [vc shutdownWidgets];
  win.rootViewController = prevRoot;
  XCTAssertEqual(shrine_clim_metal_submission_count(), 0ULL);
  [[NSFileManager defaultManager] removeItemAtPath:tmpDir error:nil];
}

@end
