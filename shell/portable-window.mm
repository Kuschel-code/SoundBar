#import <AppKit/AppKit.h>
#import <WebKit/WebKit.h>

@interface SoundBarWindow : NSObject <NSApplicationDelegate, WKNavigationDelegate, WKScriptMessageHandler, WKUIDelegate>
@property(nonatomic, strong) NSWindow *window;
@property(nonatomic, strong) WKWebView *view;
@property(nonatomic, strong) NSURL *launchURL;
@end

@implementation SoundBarWindow
- (void)applicationDidFinishLaunching:(NSNotification *)note {
    (void)note;
    WKWebViewConfiguration *config = [WKWebViewConfiguration new];
    config.websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
    [config.userContentController addScriptMessageHandler:self name:@"soundbar"];
    self.view = [[WKWebView alloc] initWithFrame:NSZeroRect configuration:config];
    self.view.navigationDelegate = self;
    self.view.UIDelegate = self;
    self.window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1220, 780)
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
        backing:NSBackingStoreBuffered defer:NO];
    self.window.title = @"SoundBar";
    self.window.minSize = NSMakeSize(660, 460);
    self.window.contentView = self.view;
    [self.window center];
    [self.window setFrameAutosaveName:@"SoundBar mixer"];
    [self.window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    [self.view loadRequest:[NSURLRequest requestWithURL:self.launchURL]];
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)app {
    (void)app;
    return YES;
}
- (BOOL)isLocal:(NSURL *)url {
    return [url.scheme isEqualToString:@"http"] && [url.host isEqualToString:@"127.0.0.1"] && [url.port isEqual:self.launchURL.port];
}
- (void)webView:(WKWebView *)webView decidePolicyForNavigationAction:(WKNavigationAction *)action
    decisionHandler:(void (^)(WKNavigationActionPolicy))handler {
    (void)webView;
    NSURL *url = action.request.URL;
    const BOOL local = [self isLocal:url];
    if (!local && action.navigationType == WKNavigationTypeLinkActivated && [url.scheme isEqualToString:@"https"])
        [NSWorkspace.sharedWorkspace openURL:url];
    handler(local ? WKNavigationActionPolicyAllow : WKNavigationActionPolicyCancel);
}
- (void)webView:(WKWebView *)webView runJavaScriptConfirmPanelWithMessage:(NSString *)message
    initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(BOOL))done {
    (void)webView;
    if (![self isLocal:frame.request.URL]) { done(NO); return; }
    NSAlert *alert = [NSAlert new];
    alert.messageText = message;
    [alert addButtonWithTitle:@"OK"];
    [alert addButtonWithTitle:@"Cancel"];
    [alert beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result) { done(result == NSAlertFirstButtonReturn); }];
}
- (void)userContentController:(WKUserContentController *)controller didReceiveScriptMessage:(WKScriptMessage *)message {
    (void)controller;
    if (!message.frameInfo.mainFrame || ![self isLocal:message.frameInfo.request.URL] || ![message.body isKindOfClass:NSString.class]) return;
    NSString *command = message.body;
    const BOOL folder = [command isEqualToString:@"pick-folder"];
    if (!folder && ![command isEqualToString:@"pick-file"]) return;
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.canChooseDirectories = folder;
    panel.canChooseFiles = !folder;
    panel.allowsMultipleSelection = NO;
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response) {
        NSString *path = response == NSModalResponseOK ? (panel.URL.path ?: @"") : @"";
        NSData *bytes = [NSJSONSerialization dataWithJSONObject:@[folder ? @"folder" : @"file", path] options:0 error:nullptr];
        if (!bytes) return;
        NSString *json = [[NSString alloc] initWithData:bytes encoding:NSUTF8StringEncoding];
        NSString *script = [NSString stringWithFormat:@"window.sbNativeResult?.apply(null, %@)", json];
        [self.view evaluateJavaScript:script completionHandler:nil];
    }];
}
@end

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc != 2) return 2;
        NSString *state = [NSString stringWithUTF8String:argv[1]];
        if ([state isEqualToString:@"--check"]) return 0;
        NSData *data = [NSData dataWithContentsOfFile:[state stringByAppendingPathComponent:@"control.json"]];
        if (!data) return 2;
        id decoded = [NSJSONSerialization JSONObjectWithData:data options:0 error:nullptr];
        if (![decoded isKindOfClass:NSDictionary.class]) return 2;
        NSNumber *port = decoded[@"port"];
        NSString *token = decoded[@"token"];
        if (![port isKindOfClass:NSNumber.class] || port.intValue < 1 || port.intValue > 65535 ||
            ![token isKindOfClass:NSString.class] || token.length != 64) return 2;
        NSURLComponents *url = [NSURLComponents new];
        url.scheme = @"http";
        url.host = @"127.0.0.1";
        url.port = port;
        url.path = @"/";
        url.queryItems = @[[NSURLQueryItem queryItemWithName:@"desktop" value:@"1"], [NSURLQueryItem queryItemWithName:@"welcome" value:@"1"],
                           [NSURLQueryItem queryItemWithName:@"token" value:token]];
        NSApplication *app = NSApplication.sharedApplication;
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        __attribute__((objc_precise_lifetime)) SoundBarWindow *session = [SoundBarWindow new];
        session.launchURL = url.URL;
        app.delegate = session;
        NSMenu *bar = [NSMenu new];
        NSMenuItem *appMenu = [NSMenuItem new];
        [bar addItem:appMenu];
        appMenu.submenu = [[NSMenu alloc] initWithTitle:@"SoundBar"];
        [appMenu.submenu addItemWithTitle:@"Quit SoundBar" action:@selector(terminate:) keyEquivalent:@"q"];
        app.mainMenu = bar;
        [app run];
    }
    return 0;
}
