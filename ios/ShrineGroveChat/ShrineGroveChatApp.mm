#import <UIKit/UIKit.h>

#import "ShrineWidgetsHost.h"

// Minimal standalone iOS entry for the 3-way Grove Chat client app.
// Boots directly into the generic UIKit ShrineWidgetsViewController with
// live Mesa UDP replication (zero Metal views, zero server code on mobile).

static NSString* prepare_mesa_sandbox_dir(void) {
  NSArray<NSString*>* docs = NSSearchPathForDirectoriesInDomains(
      NSDocumentDirectory, NSUserDomainMask, YES);
  NSString* base = docs.firstObject ?: NSTemporaryDirectory();
  NSString* dir = [base stringByAppendingPathComponent:@"shrine-grove-chat-mesa"];
  [[NSFileManager defaultManager] createDirectoryAtPath:dir
                            withIntermediateDirectories:YES
                                             attributes:nil
                                                  error:nil];

  NSUserDefaults* defs = [NSUserDefaults standardUserDefaults];
  NSString* srvHost = [defs stringForKey:@"ShrineServerHost"];
  NSString* srvPort = [defs stringForKey:@"ShrineServerPort"];
  NSString* cliPort = [defs stringForKey:@"ShrineClientPort"];
  if (srvHost.length > 0 || srvPort.length > 0 || cliPort.length > 0) {
    NSString* host = (srvHost.length > 0) ? srvHost : @"127.0.0.1";
    NSString* sp = (srvPort.length > 0) ? srvPort : @"39701";
    NSString* cp = (cliPort.length > 0) ? cliPort : @"39702";
    NSString* cfg = [NSString stringWithFormat:@"%@\n%@\n%@\n", host, sp, cp];
    NSString* cfgPath = [dir stringByAppendingPathComponent:@"grove_chat_peer.txt"];
    [cfg writeToFile:cfgPath atomically:YES encoding:NSUTF8StringEncoding error:nil];
  }
  return dir;
}

@interface ShrineGroveChatSceneDelegate : UIResponder <UIWindowSceneDelegate>
@property (nonatomic, strong) UIWindow* window;
@property (nonatomic, strong) ShrineWidgetsViewController* widgetsVC;
@end

@implementation ShrineGroveChatSceneDelegate

- (void)scene:(UIScene*)scene
    willConnectToSession:(UISceneSession*)session
                 options:(UISceneConnectionOptions*)connectionOptions {
  (void)session;
  (void)connectionOptions;
  if (![scene isKindOfClass:[UIWindowScene class]])
    return;

  UIWindowScene* ws = (UIWindowScene*)scene;
  self.window = [[UIWindow alloc] initWithWindowScene:ws];

  if (NSClassFromString(@"XCTestCase") != nil) {
    self.window.rootViewController = [[UIViewController alloc] init];
    [self.window makeKeyAndVisible];
    return;
  }

  NSString* bundlePath =
      [[NSBundle mainBundle] pathForResource:@"grove-chat-ios" ofType:@"bundle"];
  ShrineWidgetsLaunchConfig* cfg = [[ShrineWidgetsLaunchConfig alloc] init];
  cfg.bundlePath = bundlePath ?: @"";
  cfg.resourceDir = prepare_mesa_sandbox_dir();
  cfg.fixture = 0;
  cfg.liveSyncIntervalMs = 250;

  self.widgetsVC = [[ShrineWidgetsViewController alloc] initWithLaunchConfig:cfg];
  self.window.rootViewController = self.widgetsVC;
  [self.window makeKeyAndVisible];
}

- (void)sceneDidDisconnect:(UIScene*)scene {
  (void)scene;
  [self.widgetsVC shutdownWidgets];
}

@end

@interface ShrineGroveChatAppDelegate : UIResponder <UIApplicationDelegate>
@end

@implementation ShrineGroveChatAppDelegate

- (UISceneConfiguration*)application:(UIApplication*)application
    configurationForConnectingSceneSession:(UISceneSession*)connectingSceneSession
                                   options:(UISceneConnectionOptions*)options {
  (void)application;
  (void)options;
  UISceneConfiguration* cfg =
      [[UISceneConfiguration alloc] initWithName:@"Default Configuration"
                                     sessionRole:connectingSceneSession.role];
  cfg.delegateClass = [ShrineGroveChatSceneDelegate class];
  return cfg;
}

@end

int main(int argc, char* argv[]) {
  @autoreleasepool {
    return UIApplicationMain(
        argc, argv, nil,
        NSStringFromClass([ShrineGroveChatAppDelegate class]));
  }
}
