// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "HotKeyCenter.h"

#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>

static const OSType kSignature = 'TMTU';
static const uint64_t kBurstWindowNs = 60 * NSEC_PER_MSEC;
static const NSTimeInterval kTrackingPollInterval = 0.03;   // key-state poll while our menu tracks
static const NSEventModifierFlags kHotKeyModifierMask =
    NSEventModifierFlagCommand | NSEventModifierFlagShift | NSEventModifierFlagOption | NSEventModifierFlagControl;

@interface HotKeyCenter ()
- (void)fire:(UInt32)token;
- (void)carbonFired:(UInt32)token at:(EventTime)pressTime;
@end

static OSStatus hotkey_handler(EventHandlerCallRef next, EventRef event, void *user_data)
{
    (void)next;
    EventHotKeyID hot_id;
    if (GetEventParameter(event, kEventParamDirectObject, typeEventHotKeyID, NULL,
                          sizeof(hot_id), NULL, &hot_id) != noErr || hot_id.signature != kSignature)
        return eventNotHandledErr;
    [(__bridge HotKeyCenter *)user_data carbonFired:hot_id.id at:GetEventTime(event)];
    return noErr;
}

static NSEventModifierFlags cocoa_modifiers(UInt32 carbon)
{
    NSEventModifierFlags flags = 0;
    if (carbon & cmdKey)
        flags |= NSEventModifierFlagCommand;
    if (carbon & shiftKey)
        flags |= NSEventModifierFlagShift;
    if (carbon & optionKey)
        flags |= NSEventModifierFlagOption;
    if (carbon & controlKey)
        flags |= NSEventModifierFlagControl;
    return flags;
}

@implementation HotKeyCenter {
    NSMutableDictionary<NSNumber *, dispatch_block_t> *_handlers;
    NSMutableDictionary<NSNumber *, NSValue *> *_refs;
    NSMutableDictionary<NSNumber *, NSArray<NSNumber *> *> *_combos;   // token → @[keyCode, cocoa flags]
    NSMutableDictionary<NSNumber *, NSNumber *> *_lastFire;   // token → CLOCK_UPTIME_RAW ns
    NSMutableDictionary<NSNumber *, BOOL (^)(void)> *_keepsMenu;   // token → keep-menu-open predicate
    UInt32 _nextToken;
    BOOL _installed;

    // While a menu of this app tracks, Carbon hotkeys are held until it closes:
    // presses are caught by a local monitor (menus of an active app) and a
    // key-state poll (status menus, whose keys go to the frontmost app). The
    // menu is then closed before the handler runs, unless the token's
    // keep-menu predicate lets it run with the menu open.
    NSMenu *_trackingMenu;          // outermost tracked menu, nil when none
    NSInteger _trackingDepth;       // begin/end pairs, submenus included
    id _trackingMonitor;
    NSTimer *_trackingPoll;         // key-state poll while one of our menus tracks
    NSMutableSet<NSNumber *> *_pollHeld;   // tokens whose combo was down at the last poll
    NSCountedSet<NSNumber *> *_polledFired; // presses handled during the last tracking session, per token
    EventTime _trackingEndedAt;     // GetCurrentEventTime() when that session ended
    NSMutableSet<NSNumber *> *_deferred;   // tokens whose handler is queued
}

+ (instancetype)shared
{
    static HotKeyCenter *center;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ center = [[HotKeyCenter alloc] init]; });
    return center;
}

- (instancetype)init
{
    if ((self = [super init])) {
        _handlers = [NSMutableDictionary dictionary];
        _refs = [NSMutableDictionary dictionary];
        _combos = [NSMutableDictionary dictionary];
        _lastFire = [NSMutableDictionary dictionary];
        _keepsMenu = [NSMutableDictionary dictionary];
        _polledFired = [NSCountedSet set];
        _deferred = [NSMutableSet set];
        _nextToken = 1;
        NSNotificationCenter *nc = NSNotificationCenter.defaultCenter;
        [nc addObserver:self selector:@selector(menuDidBeginTracking:) name:NSMenuDidBeginTrackingNotification object:nil];
        [nc addObserver:self selector:@selector(menuDidEndTracking:) name:NSMenuDidEndTrackingNotification object:nil];
    }
    return self;
}

- (void)dealloc
{
    [NSNotificationCenter.defaultCenter removeObserver:self];
    [self removeTrackingMonitor];
}

- (void)installIfNeeded
{
    if (_installed)
        return;
    EventTypeSpec spec = { kEventClassKeyboard, kEventHotKeyPressed };
    _installed = InstallApplicationEventHandler(hotkey_handler, 1, &spec, (__bridge void *)self, NULL) == noErr;
}

- (UInt32)registerKeyCode:(UInt32)keyCode carbonModifiers:(UInt32)modifiers handler:(dispatch_block_t)handler
{
    [self installIfNeeded];
    if (!_installed)
        return 0;
    UInt32 token = _nextToken++;
    EventHotKeyID hot_id = { kSignature, token };
    EventHotKeyRef ref = NULL;
    // kEventHotKeyExclusive: a combination another app already registered
    // exclusively (or non-exclusively, per Carbon's own semantics) fails
    // here instead of silently sharing the key, so it surfaces as a
    // conflict (token 0) to the caller.
    if (RegisterEventHotKey(keyCode, modifiers, hot_id, GetApplicationEventTarget(),
                             kEventHotKeyExclusive, &ref) != noErr || !ref)
        return 0;
    _handlers[@(token)] = [handler copy];
    _refs[@(token)] = [NSValue valueWithPointer:ref];
    _combos[@(token)] = @[ @(keyCode), @(cocoa_modifiers(modifiers)) ];
    return token;
}

- (void)unregisterToken:(UInt32)token
{
    NSValue *ref = _refs[@(token)];
    if (ref)
        UnregisterEventHotKey((EventHotKeyRef)ref.pointerValue);
    [_refs removeObjectForKey:@(token)];
    [_handlers removeObjectForKey:@(token)];
    [_combos removeObjectForKey:@(token)];
    [_lastFire removeObjectForKey:@(token)];
    [_keepsMenu removeObjectForKey:@(token)];
}

- (void)setKeepsMenuOpen:(BOOL (^)(void))predicate forToken:(UInt32)token
{
    if (!_handlers[@(token)])
        return;
    if (predicate)
        _keepsMenu[@(token)] = [predicate copy];
    else
        [_keepsMenu removeObjectForKey:@(token)];
}

- (void)fire:(UInt32)token
{
    dispatch_block_t handler = _handlers[@(token)];
    if (!handler)
        return;
    // Presses made while a status menu tracked are queued and delivered all at
    // once when it closes: one burst must run the handler once.
    // Queued presses arrive within a few ms; a human repeat is far slower. The
    // window is fixed from the last press that ran, never extended by a dropped one.
    uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    uint64_t last = _lastFire[@(token)].unsignedLongLongValue;
    if (last && now - last < kBurstWindowNs)
        return;
    _lastFire[@(token)] = @(now);
    BOOL (^keepsMenu)(void) = _keepsMenu[@(token)];
    if (!_trackingMenu || (keepsMenu && keepsMenu())) {
        handler();
        return;
    }
    // Close the menu first; run the handler once tracking has unwound. One
    // queued run per token, so a press seen by both the Carbon handler and
    // the monitor still fires once; the handler is looked up again in case
    // the hotkey was unregistered meanwhile.
    [_trackingMenu cancelTracking];
    if ([_deferred containsObject:@(token)])
        return;
    [_deferred addObject:@(token)];
    __weak HotKeyCenter *weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf runDeferred:token]; });
}

/// The Carbon event for a press made while our menu tracked is held until the
/// menu closes. Each press the poll or monitor already handled leaves one
/// count; its late Carbon event (timestamped at the press, before the menu
/// ended) consumes that count instead of firing again. A press made after the
/// menu closed is later than _trackingEndedAt, so a leftover count can never
/// swallow it.
- (void)carbonFired:(UInt32)token at:(EventTime)pressTime
{
    if (pressTime <= _trackingEndedAt && [_polledFired countForObject:@(token)] > 0) {
        [_polledFired removeObject:@(token)];   // NSCountedSet: decrements one
        return;
    }
    [self fire:token];
}

/// Records a press seen while a menu tracks (poll or monitor): one fire, one
/// count for the held Carbon event to consume, and the combo marked held so
/// the other path does not count the same press again.
- (void)handleTrackedPress:(NSNumber *)token
{
    [_pollHeld addObject:token];
    [_polledFired addObject:token];
    [self fire:token.unsignedIntValue];
}

- (NSEventModifierFlags)currentModifierFlags
{
    CGEventFlags state = CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState);
    NSEventModifierFlags flags = 0;
    if (state & kCGEventFlagMaskCommand)
        flags |= NSEventModifierFlagCommand;
    if (state & kCGEventFlagMaskShift)
        flags |= NSEventModifierFlagShift;
    if (state & kCGEventFlagMaskAlternate)
        flags |= NSEventModifierFlagOption;
    if (state & kCGEventFlagMaskControl)
        flags |= NSEventModifierFlagControl;
    return flags;
}

- (BOOL)comboDown:(NSArray<NSNumber *> *)combo flags:(NSEventModifierFlags)flags
{
    return combo[1].unsignedIntegerValue == flags &&
        CGEventSourceKeyState(kCGEventSourceStateCombinedSessionState, (CGKeyCode)combo[0].unsignedShortValue);
}

- (void)runDeferred:(UInt32)token
{
    [_deferred removeObject:@(token)];
    dispatch_block_t handler = _handlers[@(token)];
    if (handler)
        handler();
}

#pragma mark - Menu tracking

- (void)menuDidBeginTracking:(NSNotification *)note
{
    // Submenus post their own begin/end pairs: count them, keep the outermost
    // menu (its cancelTracking also closes every open submenu).
    if (_trackingDepth++ > 0)
        return;
    _trackingMenu = note.object;
    [_polledFired removeAllObjects];   // stale marks from a session whose Carbon event never came
    __weak HotKeyCenter *weakSelf = self;
    _trackingMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown
                                                             handler:^NSEvent *(NSEvent *event) {
        return [weakSelf consumeTrackingKeyDown:event] ? nil : event;
    }];
    // Our status menu tracks while another app is active: key events go to
    // that app and the Carbon hotkey is held until the menu closes, so neither
    // the monitor nor the Carbon handler sees the press. Poll the key state
    // instead, only while the menu is open (common modes include the menu's
    // event-tracking mode).
    // A combo already held when the menu opens is not a new press.
    _pollHeld = [NSMutableSet set];
    NSEventModifierFlags flags = [self currentModifierFlags];
    [_combos enumerateKeysAndObjectsUsingBlock:^(NSNumber *token, NSArray<NSNumber *> *combo, BOOL *stop) {
        (void)stop;
        if ([self comboDown:combo flags:flags])
            [self->_pollHeld addObject:token];
    }];
    _trackingPoll = [NSTimer timerWithTimeInterval:kTrackingPollInterval target:self
                                          selector:@selector(pollTrackingKeys:) userInfo:nil repeats:YES];
    [NSRunLoop.mainRunLoop addTimer:_trackingPoll forMode:NSRunLoopCommonModes];
}

- (void)pollTrackingKeys:(NSTimer *)timer
{
    (void)timer;
    NSEventModifierFlags flags = [self currentModifierFlags];
    // Collected first, fired after: a handler may (un)register hotkeys, and
    // _combos must not change while it is being enumerated.
    NSMutableArray<NSNumber *> *pressed = nil;
    for (NSNumber *token in _combos) {
        BOOL down = [self comboDown:_combos[token] flags:flags];
        // Edge-triggered: one fire per press, however long it is held.
        if (down && ![_pollHeld containsObject:token])
            [(pressed ?: (pressed = [NSMutableArray array])) addObject:token];
        else if (!down)
            [_pollHeld removeObject:token];
    }
    for (NSNumber *token in pressed)
        [self handleTrackedPress:token];
}

- (void)menuDidEndTracking:(NSNotification *)note
{
    (void)note;
    if (_trackingDepth > 0 && --_trackingDepth > 0)
        return;
    _trackingDepth = 0;
    _trackingMenu = nil;
    _trackingEndedAt = GetCurrentEventTime();
    [self removeTrackingMonitor];
}

- (void)removeTrackingMonitor
{
    if (_trackingMonitor)
        [NSEvent removeMonitor:_trackingMonitor];
    _trackingMonitor = nil;
    [_trackingPoll invalidate];
    _trackingPoll = nil;
    _pollHeld = nil;
}

- (BOOL)consumeTrackingKeyDown:(NSEvent *)event
{
    if (event.isARepeat)
        return NO;
    NSEventModifierFlags flags = event.modifierFlags & kHotKeyModifierMask;
    for (NSNumber *token in _combos) {
        NSArray<NSNumber *> *combo = _combos[token];
        if (combo[0].unsignedShortValue == event.keyCode && combo[1].unsignedIntegerValue == flags) {
            if (![_pollHeld containsObject:token])   // the poll already took this press
                [self handleTrackedPress:token];
            return YES;
        }
    }
    return NO;
}

@end
