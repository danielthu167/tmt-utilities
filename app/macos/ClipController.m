// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "ClipController.h"

#import <Carbon/Carbon.h>

#import "AppSettings.h"
#import "ClipPaster.h"
#import "ClipPasteboardWatcher.h"
#import "ClipSecretBox.h"
#import "ClipTerminalPaste.h"
#import "HotKeyCenter.h"
#import "TMTPermissionGate.h"
#import "TMTPrivacy.h"
#import "TMTTheme.h"

#include "clip_hash.h"
#include "clip_history.h"
#include "clip_kind.h"
#include "clip_paste.h"
#include "clip_platform.h"
#include "clip_store.h"
#include "clip_terminal.h"
#include "clip_text.h"

#include <stdlib.h>
#include <time.h>

static NSString *const kEnabled = @"clip.enabled";
static NSString *const kPaused = @"clip.paused";
static NSString *const kShortcut = @"clip.shortcut";
static NSString *const kCapturePasswords = @"clip.capturePasswords";

typedef struct {
    UInt32 modifiers;
    const char *label;
} ClipShortcut;

static const ClipShortcut kShortcuts[] = {
    { cmdKey | shiftKey, "⌘⇧V" },
    { optionKey | cmdKey, "⌥⌘V" },
    { controlKey | cmdKey, "⌃⌘V" },
};
static const NSInteger kShortcutCount = (NSInteger)(sizeof(kShortcuts) / sizeof(kShortcuts[0]));

static const NSInteger kShortcutTagBase = 200;

@implementation ClipController {
    NSUserDefaults *_defaults;
    ClipHistory *_history;           // heap: ~750 KB
    ClipStore *_store;               // heap: ~730 KB
    ClipPlatformFiles *_files;
    ClipHistory *_snapshot;          // heap: reused buffer for -save, never touched off _io
    dispatch_queue_t _io;
    BOOL _loaded;
    BOOL _savePending;
    NSMutableDictionary<NSNumber *, NSString *> *_notes;   // item id -> note
    ClipSecretBox *_secrets;         // Password payload encryption + keyed hash

    ClipPasteboardWatcher *_watcher;
    ClipPickerPanel *_panel;
    NSRunningApplication *_previousApp;
    NSTimer *_expiryTimer;
    UInt32 _hotKeyToken;
    TMTPermissionGate *_gate;        // Accessibility + Full Disk Access before anything runs
    BOOL _running;                   // enable ran and disable has not

    NSStackView *_sectionView;
    NSButton *_openButton, *_pauseBox, *_enableBox, *_passwordsBox;
    NSPopUpButton *_shortcutPopup;
}

static void remove_blob_async(const ClipItem *item, void *ctx)
{
    ClipController *self = (__bridge ClipController *)ctx;
    ClipItem copy = *item;
    ClipStore *store = self->_store;
    [self->_notes removeObjectForKey:@(item->id)];
    dispatch_async(self->_io, ^{
        clip_store_remove_blob(store, &copy);
    });
}

- (instancetype)initWithDefaults:(NSUserDefaults *)defaults
{
    if ((self = [super init])) {
        _defaults = defaults;
        [_defaults registerDefaults:@{ kEnabled: @YES, kPaused: @NO, kShortcut: @0, kCapturePasswords: @YES }];
        _io = dispatch_queue_create("com.tmt.utilities.clip.io", DISPATCH_QUEUE_SERIAL);
        _secrets = [[ClipSecretBox alloc] initWithBundleID:NSBundle.mainBundle.bundleIdentifier ?: @"com.tmt.utilities"];
    }
    return self;
}

- (void)dealloc
{
    [_expiryTimer invalidate];
    if (_hotKeyToken)
        [HotKeyCenter.shared unregisterToken:_hotKeyToken];
    // Let any in-flight blob I/O (which reads _history/_store/_files through
    // captured pointers) finish before freeing the buffers it touches.
    dispatch_sync(_io, ^{});
    free(_history);
    free(_store);
    free(_files);
    free(_snapshot);
}

#pragma mark - Lifecycle

- (NSString *)storeDirectory
{
    NSURL *support = [NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory
                                                           inDomains:NSUserDomainMask].firstObject;
    NSString *bundleID = NSBundle.mainBundle.bundleIdentifier ?: @"com.tmt.utilities";
    return [[support.path stringByAppendingPathComponent:bundleID] stringByAppendingPathComponent:@"Clip"];
}

- (BOOL)loadIfNeeded
{
    if (_loaded)
        return YES;
    if (!_history)
        _history = calloc(1, sizeof(*_history));
    if (!_store)
        _store = calloc(1, sizeof(*_store));
    if (!_files)
        _files = calloc(1, sizeof(*_files));
    if (!_snapshot)
        _snapshot = calloc(1, sizeof(*_snapshot));
    if (!_history || !_store || !_files || !_snapshot ||
        clip_platform_files_init(_files, self.storeDirectory.fileSystemRepresentation) != 0) {
        free(_history);
        free(_store);
        free(_files);
        free(_snapshot);
        _history = NULL;
        _store = NULL;
        _files = NULL;
        _snapshot = NULL;
        return NO;
    }
    clip_store_init(_store, &_files->ops);
    int64_t now = (int64_t)time(NULL);
    // Unreadable right now: stay unloaded (a later call retries), or the next save would
    // replace the real history with an empty one.
    if (clip_store_load(_store, _history, now) == CLIP_LOAD_ERROR)
        return NO;
    clip_store_remove_orphans(_store, _history, now - CLIP_MAX_AGE_SEC);
    [self loadNotes];
    // Older versions only merged a copy with the newest item: collapse any
    // duplicates they left (and delete their blobs) once, on load. Those
    // versions had no notes, so no note is lost here.
    if (clip_history_merge_duplicates(_history, remove_blob_async, (__bridge void *)self) > 0)
        [self save];
    _loaded = YES;
    [self expire];
    return YES;
}

- (void)start
{
    if ([_defaults boolForKey:kEnabled])
        [self enableWhenPermitted];
    [self refreshSection];
}

/// Clip starts once Accessibility and Full Disk Access are granted, and stops if one is lost.
- (void)enableWhenPermitted
{
    if (!_gate) {
        __weak ClipController *weakSelf = self;
        NSArray<TMTPermissionRequirement *> *requirements = @[
            [TMTPermissionRequirement requirementWithTitle:NSLocalizedString(@"permissions.accessibility", nil)
                                                      pane:TMTPrivacyPaneAccessibility
                                                     check:^BOOL { return AXIsProcessTrusted(); }],
            [TMTPermissionRequirement requirementWithTitle:NSLocalizedString(@"permissions.fullDiskAccess", nil)
                                                      pane:TMTPrivacyPaneAllFiles
                                                     check:^BOOL { return [ClipPasteboardWatcher hasFullDiskAccess]; }],
        ];
        _gate = [[TMTPermissionGate alloc] initWithRequirements:requirements
                                                        onReady:^{ [weakSelf enable]; }
                                                         onLost:^{ [weakSelf disable]; }];
    }
    [_gate start];
}

- (void)enable
{
    if (_running)
        return;
    if (![self loadIfNeeded]) {
        // The history could not be read right now (another program holds the index): the
        // permission gate will not call again, so try again shortly.
        __weak ClipController *weakSelf = self;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{
            ClipController *s = weakSelf;
            if (s && !s->_running && [s->_defaults boolForKey:kEnabled] && AXIsProcessTrusted()
                && [ClipPasteboardWatcher hasFullDiskAccess])
                [s enable];
        });
        return;
    }
    _running = YES;
    if (!_watcher) {
        __weak ClipController *weakSelf = self;
        _watcher = [[ClipPasteboardWatcher alloc] initWithHandler:^(ClipCapture *capture) {
            [weakSelf handleCapture:capture];
        }];
    }
    _watcher.paused = [_defaults boolForKey:kPaused];
    _watcher.capturePasswords = [_defaults boolForKey:kCapturePasswords];
    _watcher.copiedImageDirectory = [self copiedImageDirectory];
    [_watcher start];
    [self registerHotKey];
    _expiryTimer = [NSTimer scheduledTimerWithTimeInterval:3600 target:self selector:@selector(expiryTick:)
                                                  userInfo:nil repeats:YES];
    _expiryTimer.tolerance = 60;
}

- (void)disable
{
    _running = NO;
    [_watcher stop];
    [_expiryTimer invalidate];
    _expiryTimer = nil;
    if (_hotKeyToken)
        [HotKeyCenter.shared unregisterToken:_hotKeyToken];
    _hotKeyToken = 0;
    [_panel dismiss];
}

- (void)registerHotKey
{
    if (_hotKeyToken)
        [HotKeyCenter.shared unregisterToken:_hotKeyToken];
    NSInteger choice = [self shortcutIndex];
    __weak ClipController *weakSelf = self;
    _hotKeyToken = [HotKeyCenter.shared registerKeyCode:kVK_ANSI_V
                                        carbonModifiers:kShortcuts[choice].modifiers
                                                handler:^{ [weakSelf openPicker]; }];
    if (!_hotKeyToken) {
        // Show asynchronously: this can run during app launch, and a modal
        // alert must not block startup.
        dispatch_async(dispatch_get_main_queue(), ^{
            NSAlert *alert = [[NSAlert alloc] init];
            alert.messageText = NSLocalizedString(@"alert.clip.hotkey.title", nil);
            alert.informativeText = [NSString stringWithFormat:NSLocalizedString(@"alert.clip.hotkey.message", nil),
                                                               @(kShortcuts[choice].label)];
            [alert addButtonWithTitle:NSLocalizedString(@"alert.ok", nil)];
            [NSApp activateIgnoringOtherApps:YES];
            [alert runModal];
        });
    }
}

- (NSInteger)shortcutIndex
{
    NSInteger value = [_defaults integerForKey:kShortcut];
    return value >= 0 && value < kShortcutCount ? value : 0;
}

#pragma mark - Capture / persistence

- (void)handleCapture:(ClipCapture *)capture
{
    if (capture.remoteFileUnreadable)
        [_gate recheck];

    ClipItem item;
    memset(&item, 0, sizeof(item));
    switch (capture.kind) {
    case ClipCaptureKindImage: item.kind = CLIP_KIND_IMAGE; break;
    case ClipCaptureKindLink: item.kind = CLIP_KIND_LINK; break;
    case ClipCaptureKindFile: item.kind = CLIP_KIND_FILE; break;
    case ClipCaptureKindPassword: item.kind = CLIP_KIND_PASSWORD; break;
    case ClipCaptureKindText: default: item.kind = CLIP_KIND_TEXT; break;
    }
    item.created_unix = (int64_t)time(NULL);
    item.char_count = (uint32_t)MIN(capture.charCount, (NSUInteger)UINT32_MAX);
    item.width = (uint32_t)capture.pixelWidth;
    // height doubles as line count for text/link/password (see clip_types.h),
    // pixel height for images, and is unused for files.
    item.height = (item.kind == CLIP_KIND_TEXT || item.kind == CLIP_KIND_LINK || item.kind == CLIP_KIND_PASSWORD)
        ? (uint32_t)MIN(capture.lineCount, (NSUInteger)UINT32_MAX)
        : (uint32_t)capture.pixelHeight;
    NSData *blob = capture.data;
    if (item.kind == CLIP_KIND_PASSWORD) {
        // Nothing plaintext-derived reaches disk: encrypted payload, keyed hash.
        // Either failing drops the copy rather than storing it in the clear.
        blob = [_secrets encrypt:capture.data];
        if (!blob || ![_secrets hash:capture.data into:&item.hash])
            return;
        item.flags = CLIP_ITEM_ENCRYPTED;
    } else {
        item.hash = clip_hash_bytes(capture.data.bytes, capture.data.length);
    }
    item.byte_size = blob.length;
    if (capture.sourceBundleID)
        snprintf(item.source_app, sizeof(item.source_app), "%s", capture.sourceBundleID.UTF8String);

    ClipAddResult addResult = clip_history_add(_history, &item, remove_blob_async, (__bridge void *)self);
    if (addResult == CLIP_ADD_FULL)
        return;   // every slot is pinned: the copy is not kept
    if (addResult == CLIP_ADD_INSERTED) {
        NSData *data = blob;
        NSString *originalPath = capture.originalPath;
        ClipItem copy = item;
        ClipStore *store = _store;
        // Written asynchronously: if this fails or the app crashes before it
        // finishes, the index (saved below) still names this item and the
        // next load drops it for having no blob (clip_store_load contract).
        dispatch_async(_io, ^{
            // A new id has no note: drop a stale ".note" left under this id by
            // a crash before the index that used it was saved.
            clip_store_write_note(store, &copy, NULL, 0);
            clip_store_write_blob(store, &copy, data.bytes, data.length);
            if (originalPath) {
                // Written after the blob, same queue: clip_store_load never
                // requires this sidecar, so ordering here only matters for
                // clip_store_remove_blob (below) to find it once it exists.
                NSData *pathData = [originalPath dataUsingEncoding:NSUTF8StringEncoding];
                clip_store_write_path(store, &copy, pathData.bytes, pathData.length);
            }
        });
    } else if (addResult == CLIP_ADD_DEDUPED && capture.originalPath) {
        // Same image content as an existing item (now moved to the front), but this capture
        // came with a Finder file path: rewrite that item's ".path" sidecar so
        // a later copy of the same image still pastes as the file, not just pixels.
        NSString *originalPath = capture.originalPath;
        ClipItem copy = item;   // clip_history_add overwrote `item` with the existing entry.
        ClipStore *store = _store;
        dispatch_async(_io, ^{
            NSData *pathData = [originalPath dataUsingEncoding:NSUTF8StringEncoding];
            clip_store_write_path(store, &copy, pathData.bytes, pathData.length);
        });
    }
    clip_history_enforce_size(_history, CLIP_MAX_TOTAL_BYTES, remove_blob_async, (__bridge void *)self);
    [self save];
}

- (void)save
{
    if (_savePending)
        return;
    _savePending = YES;
    // Coalesce: one save per main-loop turn, copied on main right before queueing.
    dispatch_async(dispatch_get_main_queue(), ^{
        self->_savePending = NO;
        ClipHistory *snap = self->_snapshot;
        dispatch_sync(self->_io, ^{
            snap->count = self->_history->count;
            snap->next_id = self->_history->next_id;
            memcpy(snap->items, self->_history->items, self->_history->count * sizeof(ClipItem));
            clip_store_save(self->_store, snap);
        });
    });
}

- (void)expire
{
    size_t removed = clip_history_expire(_history, (int64_t)time(NULL), CLIP_MAX_AGE_SEC,
                                         remove_blob_async, (__bridge void *)self);
    removed += clip_history_enforce_size(_history, CLIP_MAX_TOTAL_BYTES, remove_blob_async, (__bridge void *)self);
    if (removed)
        [self save];
}

- (void)expiryTick:(NSTimer *)timer
{
    (void)timer;
    [self expire];
}

- (void)handleWake
{
    // The hourly timer may not have fired during a long sleep.
    if (_loaded)
        [self expire];
}

#pragma mark - Picker

- (void)openPicker
{
    if (![self loadIfNeeded])
        return;
    // A copy made just before the hotkey must be the first card, even when the
    // 0.5 s timer has not fired yet (the panel snapshots the items it shows).
    [_watcher pollNow];
    // Only overwrite _previousApp when another app is actually frontmost: the
    // hotkey/menu path can reopen the picker while our own app (e.g. the
    // panel itself) is frontmost, in which case _previousApp must keep
    // pointing at the last real other-app target from the time this was
    // opened from the menu bar / hotkey.
    NSRunningApplication *front = NSWorkspace.sharedWorkspace.frontmostApplication;
    if (![front.bundleIdentifier isEqualToString:NSBundle.mainBundle.bundleIdentifier])
        _previousApp = front;
    if (!_panel) {
        __weak ClipController *weakSelf = self;
        _panel = [[ClipPickerPanel alloc] initWithDataSource:self
            onPick:^(NSArray<NSNumber *> *itemIDs, BOOL paste) {
                [weakSelf pickItemIDs:itemIDs paste:paste];
            }
            onDelete:^(NSArray<NSNumber *> *itemIDs) {
                [weakSelf deleteItemIDs:itemIDs];
            }];
    }
    NSScreen *screen = NSScreen.mainScreen;
    NSPoint mouse = NSEvent.mouseLocation;
    for (NSScreen *candidate in NSScreen.screens) {
        if (NSMouseInRect(mouse, candidate.frame, NO))
            screen = candidate;
    }
    [_panel presentOnScreen:screen];
}

/// Return (paste=YES) or Cmd+C (paste=NO) on the picker's selection, in
/// selection order. One card keeps the single-item path; several are
/// combined into one clipboard write (-pickItems:paste:).
- (void)pickItemIDs:(NSArray<NSNumber *> *)itemIDs paste:(BOOL)paste
{
    if (itemIDs.count == 1) {
        [self pickItemID:itemIDs.firstObject.unsignedLongLongValue paste:paste];
        return;
    }
    [self pickItems:itemIDs paste:paste];
}

/// Delete in the picker: removes the items (and their blobs) from the history.
- (void)deleteItemIDs:(NSArray<NSNumber *> *)itemIDs
{
    for (NSNumber *itemID in itemIDs)
        clip_history_remove(_history, itemID.unsignedLongLongValue, remove_blob_async, (__bridge void *)self);
    [self save];
}

/// Moves the picked items to the front, first selected one frontmost, and
/// pastes into the previous app when asked.
- (void)finishPickOfItemIDs:(NSArray<NSNumber *> *)itemIDs paste:(BOOL)paste
{
    int64_t now = (int64_t)time(NULL);
    for (NSNumber *itemID in itemIDs.reverseObjectEnumerator)
        clip_history_touch(_history, itemID.unsignedLongLongValue, now);
    [self save];
    if (paste && ![ClipPaster pasteIntoApplication:_previousApp])
        [self showAccessibilityHint];
}

/// Several cards: all Text/Link are joined into one string, one per line;
/// otherwise one pasteboard item per clip (a file clip adds one per file that
/// still exists). File-system checks run off-main, like -pickFileItem:.
/// Several images picked from a terminal app also carry their files as one line of text
/// (ClipTerminalPaste).
- (void)pickItems:(NSArray<NSNumber *> *)itemIDs paste:(BOOL)paste
{
    NSMutableArray<NSNumber *> *pickedIDs = [NSMutableArray arrayWithCapacity:itemIDs.count];
    NSMutableArray<NSNumber *> *kinds = [NSMutableArray arrayWithCapacity:itemIDs.count];
    NSMutableArray<NSData *> *blobs = [NSMutableArray arrayWithCapacity:itemIDs.count];
    BOOL allText = YES;      // Text, Link and Password join into one string
    BOOL anyPassword = NO;   // the write is concealed and never stored back
    NSUInteger imageCount = 0;
    NSUInteger textCount = 0;   // Text, Link and Password
    NSUInteger fileCount = 0;
    // Let a just-captured blob finish writing before reading it back.
    dispatch_sync(_io, ^{});
    for (NSNumber *itemID in itemIDs) {
        const ClipItem *found = clip_history_find(_history, itemID.unsignedLongLongValue);
        if (!found)
            continue;
        ClipItem item = *found;
        NSData *data = [self payloadForItem:&item];
        if (!data)
            continue;   // also a Password whose key is gone
        [pickedIDs addObject:itemID];
        [kinds addObject:@(item.kind)];
        [blobs addObject:data];
        if (item.kind == CLIP_KIND_PASSWORD)
            anyPassword = YES;
        else if (item.kind != CLIP_KIND_TEXT && item.kind != CLIP_KIND_LINK)
            allText = NO;
        if (item.kind == CLIP_KIND_IMAGE)
            imageCount++;
        else if (item.kind == CLIP_KIND_FILE)
            fileCount++;
        else
            textCount++;
    }
    [_panel dismiss];
    if (pickedIDs.count == 0)
        return;

    if (allText) {
        NSMutableArray<NSString *> *texts = [NSMutableArray arrayWithCapacity:blobs.count];
        for (NSData *data in blobs) {
            NSString *text = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
            if (text)   // Undecodable text is skipped, as in the single-item path.
                [texts addObject:text];
        }
        if (texts.count == 0)
            return;
        NSString *joined = [texts componentsJoinedByString:@"\n"];
        [self writeString:joined concealed:anyPassword extraTypes:@[]];
        // The combined text becomes its own item at the front; the source
        // cards keep their places. Over the size cap it is not stored, and
        // the sources move to the front as before. Text holding a password
        // is never stored in the clear.
        ClipCapture *merged = texts.count > 1 && !anyPassword ? [ClipPasteboardWatcher textCaptureFromString:joined] : nil;
        if (merged) {
            merged.sourceBundleID = NSBundle.mainBundle.bundleIdentifier;
            [self handleCapture:merged];
            [self finishPickOfItemIDs:@[] paste:paste];
        } else {
            [self finishPickOfItemIDs:pickedIDs paste:paste];
        }
        return;
    }

    NSMutableArray<NSNumber *> *pickedItemIDs = pickedIDs;
    // Terminal apps paste text only (VS Code's terminal reads nothing else): several images
    // picked from one also list their PNG copies as one line (ClipTerminalPaste).
    // Images mixed with text go out as one item: most apps read the first item only, so a
    // terminal saw only the text and Notes dropped the rest (ClipTerminalPaste).
    BOOL mixed = clip_pick_is_mixed(imageCount, textCount, fileCount);
    BOOL terminalHost = [ClipTerminalPaste isTerminalHost:_previousApp.bundleIdentifier];
    BOOL forTerminal = !mixed && clip_terminal_wants_paths(imageCount, pickedIDs.count - imageCount, terminalHost);
    // Terminals and apps that drop RTFD (Chrome, Electron) take a mixed pick run by run, in
    // pick order; without paste permission the combined item stays on the clipboard.
    BOOL inTurn = mixed && paste && [ClipPaster canSynthesizePaste];
    BOOL richHost = clip_paste_target_reads_rtfd(_previousApp.bundleIdentifier.UTF8String) != 0;
    // One image: a file URL makes Chrome paste a file upload (web pages reject it), while
    // Photos and Finder take only a file. Several images keep their file URLs.
    BOOL imageAsFile = imageCount > 1 || !paste ||
                       clip_paste_target_wants_file(_previousApp.bundleIdentifier.UTF8String);
    ClipItem *itemsCopy = calloc(pickedIDs.count, sizeof(ClipItem));
    if (!itemsCopy)
        return;
    for (NSUInteger i = 0; i < pickedIDs.count; i++)
        itemsCopy[i] = *clip_history_find(_history, pickedIDs[i].unsignedLongLongValue);
    __weak ClipController *weakSelf = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        ClipController *strongSelf = weakSelf;
        NSMutableArray<NSPasteboardItem *> *pbItems = [NSMutableArray array];
        NSString *pasteDir = [strongSelf clipResetPasteDirectory];
        // Pasted copies live until the next multi-item pick resets this folder.
        NSArray<NSPasteboardItem *> *terminalItems = forTerminal && pasteDir
            ? [ClipTerminalPaste itemsForImagePNGs:blobs directory:pasteDir] : nil;
        if (terminalItems)
            [pbItems addObjectsFromArray:terminalItems];
        NSPasteboardItem *mixedItem = nil;
        // pasteDir is nil when the controller is gone: nothing below is written then.
        if (mixed && pasteDir) {
            // Undecodable text is skipped, as in the single-item path; with no text left the
            // two pastes are not built and the combined item holds the images alone.
            NSMutableArray *parts = [NSMutableArray arrayWithCapacity:blobs.count];
            for (NSUInteger i = 0; i < blobs.count; i++) {
                if ((ClipKind)kinds[i].intValue == CLIP_KIND_IMAGE) {
                    [parts addObject:blobs[i]];
                } else {
                    NSString *text = [[NSString alloc] initWithData:blobs[i] encoding:NSUTF8StringEncoding];
                    if (text)
                        [parts addObject:text];
                }
            }
            NSArray *pastes = nil;
            if (inTurn && terminalHost)
                pastes = [ClipTerminalPaste terminalPastesForMixedParts:parts directory:pasteDir];
            else if (inTurn && !richHost)
                pastes = [ClipTerminalPaste pastesForMixedParts:parts directory:pasteDir];
            if (pastes.count > 0) {
                free(itemsCopy);
                // A terminal paste of image paths is turned into an attachment only after the
                // app reads the files, so text pasted 400 ms later lands first: wait longer
                // after an image run. Terminal runs alternate, starting with parts' first kind.
                NSMutableArray<NSNumber *> *delays = [NSMutableArray arrayWithCapacity:pastes.count];
                BOOL image = [parts.firstObject isKindOfClass:NSData.class];
                for (NSUInteger i = 0; i < pastes.count; i++) {
                    BOOL slow = terminalHost && (image ? i % 2 == 0 : i % 2 == 1);
                    [delays addObject:@(slow ? 1500 : 400)];
                }
                dispatch_async(dispatch_get_main_queue(), ^{
                    [weakSelf pasteInTurn:pastes delays:delays concealed:anyPassword itemIDs:pickedItemIDs];
                });
                return;
            }
            mixedItem = [ClipTerminalPaste itemForMixedParts:parts directory:pasteDir];
        }
        if (mixedItem)
            [pbItems addObject:mixedItem];
        for (NSUInteger i = 0; strongSelf && !terminalItems && !mixedItem && i < blobs.count; i++) {
            ClipKind kind = (ClipKind)kinds[i].intValue;
            NSData *data = blobs[i];
            if (kind == CLIP_KIND_FILE) {
                NSString *list = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
                NSUInteger added = 0;
                for (NSString *line in [list componentsSeparatedByString:@"\n"]) {
                    NSURL *url = line.length > 0 ? [NSURL URLWithString:line] : nil;
                    if (!url || ![url checkResourceIsReachableAndReturnError:NULL])
                        continue;
                    NSPasteboardItem *entry = [[NSPasteboardItem alloc] init];
                    [entry setString:url.absoluteString forType:NSPasteboardTypeFileURL];
                    [pbItems addObject:entry];
                    if (++added >= 1000)
                        break;
                }
            } else if (kind == CLIP_KIND_IMAGE) {
                NSPasteboardItem *entry = [[NSPasteboardItem alloc] init];
                [entry setData:data forType:NSPasteboardTypePNG];
                NSString *originalPath = [strongSelf clipOriginalPathForItem:&itemsCopy[i]];
                if (!imageAsFile)
                    originalPath = nil;
                else if (originalPath.length == 0 || ![NSFileManager.defaultManager fileExistsAtPath:originalPath]) {
                    // Chromium/Electron apps read raw image data from the first
                    // item only; a file URL per item lets them take every image.
                    NSString *tempPath = [pasteDir stringByAppendingPathComponent:
                        [NSString stringWithFormat:@"clip-%lu.png", (unsigned long)(i + 1)]];
                    originalPath = (pasteDir && [data writeToFile:tempPath atomically:NO]) ? tempPath : nil;
                }
                if (originalPath)
                    [entry setString:[NSURL fileURLWithPath:originalPath].absoluteString
                             forType:NSPasteboardTypeFileURL];
                [pbItems addObject:entry];
            } else {
                NSString *text = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
                if (!text)
                    continue;
                NSPasteboardItem *entry = [[NSPasteboardItem alloc] init];
                [entry setString:text forType:NSPasteboardTypeString];
                if (kind == CLIP_KIND_PASSWORD)
                    [entry setData:[NSData data] forType:ClipPasteboardWatcher.concealedType];
                [pbItems addObject:entry];
            }
        }
        free(itemsCopy);
        dispatch_async(dispatch_get_main_queue(), ^{
            ClipController *strongSelf = weakSelf;
            if (!strongSelf || pbItems.count == 0)
                return;   // Nothing left to write (e.g. every file is gone).
            // The watcher reads the first item's types: mark it before writing.
            [pbItems.firstObject setData:[NSData data] forType:ClipPasteboardWatcher.ownMarkerType];
            // Clipboard managers read the first item's types too: conceal the
            // whole write when it carries a password.
            if (anyPassword)
                [pbItems.firstObject setData:[NSData data] forType:ClipPasteboardWatcher.concealedType];
            NSPasteboard *board = NSPasteboard.generalPasteboard;
            [board clearContents];
            [board writeObjects:pbItems];
            [strongSelf finishPickOfItemIDs:pickedItemIDs paste:paste];
        });
    });
}

/// Pastes each part (a string or a list of pasteboard items) in turn, 400 ms apart.
- (void)pasteInTurn:(NSArray *)parts concealed:(BOOL)concealed itemIDs:(NSArray<NSNumber *> *)itemIDs
{
    [self pasteInTurn:parts delays:nil concealed:concealed itemIDs:itemIDs];
}

/// `delays[i]` (ms) is the wait after paste i before the next one; nil means 400 ms each.
- (void)pasteInTurn:(NSArray *)parts delays:(NSArray<NSNumber *> *)delays concealed:(BOOL)concealed
            itemIDs:(NSArray<NSNumber *> *)itemIDs
{
    if (parts.count == 0)
        return;
    id part = parts.firstObject;
    if ([part isKindOfClass:NSString.class]) {
        [self writeString:part concealed:concealed extraTypes:@[]];
    } else {
        NSArray<NSPasteboardItem *> *items = part;
        if (items.count == 0)
            return;
        [items.firstObject setData:[NSData data] forType:ClipPasteboardWatcher.ownMarkerType];
        if (concealed)
            [items.firstObject setData:[NSData data] forType:ClipPasteboardWatcher.concealedType];
        NSPasteboard *board = NSPasteboard.generalPasteboard;
        [board clearContents];
        [board writeObjects:items];
    }
    if (itemIDs)
        [self finishPickOfItemIDs:itemIDs paste:YES];
    else if (![ClipPaster pasteIntoApplication:_previousApp])
        return;
    NSArray *rest = [parts subarrayWithRange:NSMakeRange(1, parts.count - 1)];
    int64_t wait = delays.count > 0 ? delays.firstObject.longLongValue : 400;
    NSArray *restDelays = delays.count > 1 ? [delays subarrayWithRange:NSMakeRange(1, delays.count - 1)] : nil;
    __weak ClipController *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, wait * (int64_t)NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        [weakSelf pasteInTurn:rest delays:restDelays concealed:concealed itemIDs:nil];
    });
}

- (void)pickItemID:(uint64_t)itemID paste:(BOOL)paste
{
    const ClipItem *found = clip_history_find(_history, itemID);
    if (!found) {
        [_panel dismiss];
        return;
    }
    ClipItem item = *found;
    // Let a just-captured blob finish writing before reading it back.
    dispatch_sync(_io, ^{});
    NSData *data = [self payloadForItem:&item];
    [_panel dismiss];
    if (!data)
        return;   // also a Password whose key is gone: nothing is pasted

    if (item.kind == CLIP_KIND_FILE) {
        [self pickFileItem:item data:data paste:paste];
        return;
    }

    if (item.kind == CLIP_KIND_IMAGE) {
        [self pickImageItem:item data:data paste:paste];
        return;
    }

    // TEXT, LINK or PASSWORD: UTF-8 text (a Password already decrypted).
    NSString *text = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
    if (!text)
        return;   // Undecodable text: don't put an empty string on the pasteboard.
    [self writeString:text concealed:item.kind == CLIP_KIND_PASSWORD
           extraTypes:item.kind == CLIP_KIND_LINK ? @[ NSPasteboardTypeURL ] : @[]];

    [self finishPickOfItemIDs:@[ @(item.id) ] paste:paste];
}

/// Puts `text` on the general pasteboard as plain text (and as each of
/// `extraTypes`), marked as Clip's own; `concealed` adds the nspasteboard.org
/// ConcealedType so clipboard managers, Clip included, do not record it.
- (void)writeString:(NSString *)text concealed:(BOOL)concealed extraTypes:(NSArray<NSPasteboardType> *)extraTypes
{
    NSPasteboard *pb = NSPasteboard.generalPasteboard;
    NSPasteboardType marker = ClipPasteboardWatcher.ownMarkerType;
    NSMutableArray<NSPasteboardType> *types = [NSMutableArray arrayWithObject:NSPasteboardTypeString];
    [types addObjectsFromArray:extraTypes];
    [types addObject:marker];
    if (concealed)
        [types addObject:ClipPasteboardWatcher.concealedType];
    [pb declareTypes:types owner:nil];
    for (NSPasteboardType type in extraTypes)
        [pb setString:text forType:type];
    [pb setString:text forType:NSPasteboardTypeString];
    [pb setData:[NSData data] forType:marker];
    if (concealed)
        [pb setData:[NSData data] forType:ClipPasteboardWatcher.concealedType];
}

/// The item's payload as stored, a Password decrypted; nil when unreadable.
- (nullable NSData *)payloadForItem:(const ClipItem *)item
{
    NSString *path = [self clipBlobPathForItem:item];
    NSData *data = path ? [NSData dataWithContentsOfFile:path] : nil;
    if (data && (item->flags & CLIP_ITEM_ENCRYPTED))
        return [_secrets decrypt:data];
    return data;
}

/// IMAGE items: resolving the original Finder file (the ".path" sidecar) and
/// checking it still exists both touch the file system (ClipPickerPanel.h:
/// "callers must read this off-main"), so they run off-main, same async
/// pattern as pickFileItem:. The pasteboard write and the paste itself happen
/// back on main once the file's reachability is known.
- (void)pickImageItem:(ClipItem)item data:(NSData *)data paste:(BOOL)paste
{
    // Read on main: _previousApp is main-thread state.
    BOOL wantsFile = paste && clip_paste_target_wants_file(_previousApp.bundleIdentifier.UTF8String);
    __weak ClipController *weakSelf = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        ClipController *strongSelf = weakSelf;
        if (!strongSelf)
            return;
        // A Finder-copied image whose original file still exists writes both
        // the file URL (so Finder/Mail paste the file) and the PNG (so image
        // editors paste pixels); otherwise PNG only, as before — unless the
        // target only takes files.
        NSString *originalPath = [strongSelf clipOriginalPathForItem:&item];
        // Pasting into any other app: PNG only, since Chrome pastes a file URL as a file
        // upload that web pages reject (copy-only picks keep the file for any later paste).
        NSURL *fileURL = (wantsFile || !paste) && originalPath.length > 0 &&
                [NSFileManager.defaultManager fileExistsAtPath:originalPath]
            ? [NSURL fileURLWithPath:originalPath] : nil;
        // Photos ignores image data on the pasteboard and only imports a
        // pasted file: hand it the image as a file in the paste folder.
        if (!fileURL && wantsFile)
            fileURL = [strongSelf pasteFileForImageData:data];

        dispatch_async(dispatch_get_main_queue(), ^{
            ClipController *strongSelf = weakSelf;
            if (!strongSelf)
                return;

            NSPasteboard *pb = NSPasteboard.generalPasteboard;
            NSPasteboardType marker = ClipPasteboardWatcher.ownMarkerType;
            if (fileURL) {
                [pb clearContents];
                [pb writeObjects:@[ fileURL ]];
                // writeObjects: replaces the declared types, so PNG and the
                // marker must be added afterwards (same pattern as pickFileItem:).
                [pb addTypes:@[ NSPasteboardTypePNG, marker ] owner:nil];
                [pb setData:data forType:NSPasteboardTypePNG];
                [pb setData:[NSData data] forType:marker];
            } else {
                [pb declareTypes:@[ NSPasteboardTypePNG, marker ] owner:nil];
                [pb setData:data forType:NSPasteboardTypePNG];
                [pb setData:[NSData data] forType:marker];
            }

            [strongSelf finishPickOfItemIDs:@[ @(item.id) ] paste:paste];
        });
    });
}

/// FILE items: parsing the payload into URLs and checking each one's
/// reachability both touch the file system, so they run off-main (review
/// Important 1), capped at 1000 URLs so a huge payload cannot block the
/// queue for long. The pasteboard write and the paste itself happen back on
/// main once the reachable set is known; if none are reachable, nothing is
/// written to the pasteboard (the "no paste" rule is unchanged).
- (void)pickFileItem:(ClipItem)item data:(NSData *)data paste:(BOOL)paste
{
    NSString *text = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
    if (!text)
        return;   // Undecodable text: don't put anything on the pasteboard.

    NSMutableArray<NSString *> *candidates = [NSMutableArray array];
    for (NSString *line in [text componentsSeparatedByString:@"\n"]) {
        if (line.length == 0)
            continue;
        [candidates addObject:line];
        if (candidates.count >= 1000)
            break;
    }

    __weak ClipController *weakSelf = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSMutableArray<NSURL *> *urls = [NSMutableArray arrayWithCapacity:candidates.count];
        for (NSString *line in candidates) {
            NSURL *url = [NSURL URLWithString:line];
            if (url && [url checkResourceIsReachableAndReturnError:NULL])
                [urls addObject:url];
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            ClipController *strongSelf = weakSelf;
            if (!strongSelf || urls.count == 0)
                return;   // None of the files still exist: nothing to paste.

            NSPasteboard *pb = NSPasteboard.generalPasteboard;
            [pb clearContents];
            [pb writeObjects:urls];
            // writeObjects: replaces the declared types, so the marker must
            // be added afterwards.
            NSPasteboardType marker = ClipPasteboardWatcher.ownMarkerType;
            [pb addTypes:@[ marker ] owner:nil];
            [pb setData:[NSData data] forType:marker];

            [strongSelf finishPickOfItemIDs:@[ @(item.id) ] paste:paste];
        });
    });
}

/// A paste blocked by Accessibility (the item is still copied): macOS's own prompt the first
/// time, then ours with a button to the pane on every blocked paste.
- (void)showAccessibilityHint
{
    if (TMTPrivacyFirstAsk(@"Accessibility")) {
        TMTPrivacyRequestAccessibility();
        return;
    }
    NSString *name = TMTAppDisplayName();
    TMTPrivacyAlert([NSString stringWithFormat:NSLocalizedString(@"alert.clip.accessibility.title", nil), name],
                    [NSString stringWithFormat:NSLocalizedString(@"alert.clip.accessibility.message", nil), name],
                    name, TMTPrivacyPaneAccessibility);
}

#pragma mark - ClipPickerDataSource

- (NSUInteger)clipItemCount
{
    return _history ? _history->count : 0;
}

- (ClipItem)clipItemAtIndex:(NSUInteger)index
{
    return _history->items[index];
}

- (BOOL)clipItemWithID:(uint64_t)itemID item:(ClipItem *)outItem
{
    const ClipItem *found = clip_history_find(_history, itemID);
    if (!found)
        return NO;
    *outItem = *found;
    return YES;
}

- (void)clipSetPinned:(BOOL)pinned itemIDs:(NSArray<NSNumber *> *)itemIDs
{
    BOOL changed = NO;
    int64_t now = (int64_t)time(NULL);
    // Each pin goes on top, so pin the last id first to end with the first on top.
    // An unpinned item counts as copied again: it gets the current time and the
    // top of the unpinned items, like a picked one.
    for (NSNumber *itemID in itemIDs.reverseObjectEnumerator) {
        uint64_t itemID64 = itemID.unsignedLongLongValue;
        if (clip_history_set_pinned(_history, itemID64, pinned ? 1 : 0)) {
            changed = YES;
            if (!pinned)
                clip_history_touch(_history, itemID64, now);
        }
    }
    if (changed)
        [self save];
}

- (BOOL)clipMovePinnedItemID:(uint64_t)itemID beforeItemID:(uint64_t)beforeID
{
    if (!clip_history_move_pinned(_history, itemID, beforeID))
        return NO;
    [self save];
    return YES;
}

/// Reads every item's ".note" sidecar once; edits then go through the cache.
- (void)loadNotes
{
    _notes = [NSMutableDictionary dictionary];
    for (size_t i = 0; i < _history->count; i++) {
        char name[32], path[1100];
        clip_note_blob_name(&_history->items[i], name, sizeof(name));
        if (clip_platform_files_path(_files, name, path, sizeof(path)) != 0)
            continue;
        NSData *data = [NSData dataWithContentsOfFile:[NSString stringWithUTF8String:path]];
        NSString *note = data.length ? [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] : nil;
        if (note.length > 0)
            _notes[@(_history->items[i].id)] = note;
    }
}

- (nullable NSString *)clipNoteForItemID:(uint64_t)itemID
{
    return _notes[@(itemID)];
}

- (void)clipSetNote:(NSString *)note itemID:(uint64_t)itemID
{
    const ClipItem *found = clip_history_find(_history, itemID);
    if (!found)
        return;
    const char *utf8 = note.UTF8String ?: "";
    char buf[CLIP_NOTE_MAX_BYTES];
    size_t len = clip_note_normalize(utf8, strlen(utf8), buf, sizeof(buf));
    NSString *clean = len ? [NSString stringWithUTF8String:buf] : nil;
    if (!clean)
        len = 0;   // also covers bytes that are not valid UTF-8: cache and file agree
    NSString *old = _notes[@(itemID)];
    if ((clean == nil && old == nil) || [clean isEqualToString:old])
        return;
    _notes[@(itemID)] = clean;   // nil removes
    ClipItem copy = *found;
    NSData *bytes = [NSData dataWithBytes:buf length:len];
    ClipStore *store = _store;
    dispatch_async(_io, ^{
        clip_store_write_note(store, &copy, bytes.bytes, bytes.length);
    });
    // Persist the index too, so the note's id is on disk before any crash
    // could let the next launch hand that id to another item.
    [self save];
}

- (nullable NSData *)clipDecryptPassword:(NSData *)cipher
{
    return [_secrets decrypt:cipher];
}

- (NSIndexSet *)clipConvertTargetsForItemID:(uint64_t)itemID
{
    static const ClipKind kinds[] = { CLIP_KIND_TEXT, CLIP_KIND_LINK, CLIP_KIND_PASSWORD };
    NSMutableIndexSet *targets = [NSMutableIndexSet indexSet];
    const ClipItem *found = clip_history_find(_history, itemID);
    if (!found)
        return targets;
    ClipItem item = *found;
    dispatch_sync(_io, ^{});   // a just-captured blob may still be writing
    NSData *plain = [self payloadForItem:&item];
    for (size_t i = 0; plain && i < sizeof(kinds) / sizeof(kinds[0]); i++) {
        if (clip_kind_can_convert(item.kind, kinds[i], plain.bytes, plain.length, item.char_count))
            [targets addIndex:(NSUInteger)kinds[i]];
    }
    return targets;
}

- (BOOL)clipConvertItemID:(uint64_t)itemID toKind:(ClipKind)kind
{
    ClipItem *live = (ClipItem *)clip_history_find(_history, itemID);
    if (!live)
        return NO;
    ClipItem old = *live;
    dispatch_sync(_io, ^{});   // a just-captured blob may still be writing
    NSData *plain = [self payloadForItem:&old];
    if (!plain || !clip_kind_can_convert(old.kind, kind, plain.bytes, plain.length, old.char_count))
        return NO;

    ClipItem next = old;
    next.kind = kind;
    NSData *blob = plain;
    if (kind == CLIP_KIND_PASSWORD) {
        blob = [_secrets encrypt:plain];
        if (!blob || ![_secrets hash:plain into:&next.hash])
            return NO;   // never fall back to storing the secret in the clear
        next.flags |= CLIP_ITEM_ENCRYPTED;
    } else {
        next.hash = clip_hash_bytes(plain.bytes, plain.length);
        next.flags &= ~CLIP_ITEM_ENCRYPTED;
    }
    next.byte_size = blob.length;
    next.height = clip_text_line_count(plain.bytes, plain.length);

    // The new blob is written before the item changes: a failed write leaves
    // the item as it was (never an index naming a missing ".sec" next to an
    // orphaned plaintext ".txt"). The old file goes only once the new one is
    // on disk; the note and path sidecars keep the id, so they stay.
    ClipStore *store = _store;
    __block BOOL written = NO;
    dispatch_sync(_io, ^{
        if (clip_store_write_blob(store, &next, blob.bytes, blob.length) != 0)
            return;
        written = YES;
        char oldName[32], newName[32];
        clip_blob_name(&old, oldName, sizeof(oldName));
        clip_blob_name(&next, newName, sizeof(newName));
        if (strcmp(oldName, newName) != 0)
            store->ops->remove_file(store->ops->ctx, oldName);
    });
    if (!written)
        return NO;
    *live = next;
    [self save];
    return YES;
}

- (nullable NSString *)clipBlobPathForItem:(const ClipItem *)item
{
    char name[32], path[1100];
    clip_blob_name(item, name, sizeof(name));
    if (clip_platform_files_path(_files, name, path, sizeof(path)) != 0)
        return nil;
    return [NSString stringWithUTF8String:path];
}

// Empty per-channel folder for images a multi-item paste writes as files;
// each multi-item paste drops the files of the previous one.
- (nullable NSString *)clipResetPasteDirectory
{
    NSFileManager *fm = NSFileManager.defaultManager;
    NSURL *caches = [fm URLsForDirectory:NSCachesDirectory inDomains:NSUserDomainMask].firstObject;
    NSString *bundleID = NSBundle.mainBundle.bundleIdentifier ?: @"com.tmt.utilities";
    if (!caches)
        return nil;
    NSString *dir = [[caches.path stringByAppendingPathComponent:bundleID]
                         stringByAppendingPathComponent:@"paste"];
    [fm removeItemAtPath:dir error:NULL];
    if (![fm createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:NULL])
        return nil;
    return dir;
}

/// Per-channel folder for the file Clip adds to a copied image (see
/// ClipPasteboardWatcher.copiedImageDirectory).
- (nullable NSString *)copiedImageDirectory
{
    NSURL *caches = [NSFileManager.defaultManager URLsForDirectory:NSCachesDirectory
                                                         inDomains:NSUserDomainMask].firstObject;
    NSString *bundleID = NSBundle.mainBundle.bundleIdentifier ?: @"com.tmt.utilities";
    if (!caches)
        return nil;
    return [[caches.path stringByAppendingPathComponent:bundleID] stringByAppendingPathComponent:@"copied"];
}

/// Writes PNG data to a fresh "Clip Image <date time>.png" in the paste
/// folder, for targets that only take a pasted image as a file. nil on failure.
- (nullable NSURL *)pasteFileForImageData:(NSData *)data
{
    NSString *dir = [self clipResetPasteDirectory];
    if (!dir)
        return nil;
    NSDateFormatter *format = [[NSDateFormatter alloc] init];
    format.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
    format.dateFormat = @"yyyy-MM-dd HH.mm.ss";
    NSString *name = [NSString stringWithFormat:@"Clip Image %@.png", [format stringFromDate:[NSDate date]]];
    NSString *path = [dir stringByAppendingPathComponent:name];
    if (![data writeToFile:path atomically:YES])
        return nil;
    return [NSURL fileURLWithPath:path];
}

- (nullable NSString *)clipOriginalPathForItem:(const ClipItem *)item
{
    char name[32], path[1100];
    clip_path_blob_name(item, name, sizeof(name));
    if (clip_platform_files_path(_files, name, path, sizeof(path)) != 0)
        return nil;
    // Small file (one path per line): a plain NSData read is enough, no
    // NSFileHandle/streaming needed.
    NSData *data = [NSData dataWithContentsOfFile:[NSString stringWithUTF8String:path]];
    if (data.length == 0)
        return nil;
    NSString *text = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
    if (text.length == 0)
        return nil;
    NSRange newline = [text rangeOfString:@"\n"];
    return newline.location == NSNotFound ? text : [text substringToIndex:newline.location];
}

#pragma mark - Settings section

- (NSString *)sectionTitle
{
    return NSLocalizedString(@"window.section.clip", nil);
}

- (NSImage *)sectionIcon
{
    return [NSImage imageWithSystemSymbolName:@"doc.on.clipboard" accessibilityDescription:nil];
}

- (BOOL)sectionFillsWidth
{
    return YES;
}

- (NSView *)sectionView
{
    if (_sectionView)
        return _sectionView;
    NSStackView *stack = TMTSectionStack();
    stack.spacing = 16;
    stack.alignment = NSLayoutAttributeWidth;

    _openButton = [TMTButton primaryButtonWithTitle:NSLocalizedString(@"menu.clip.open", nil)
                                             target:self action:@selector(openFromSettings:)];
    _pauseBox = [NSButton checkboxWithTitle:NSLocalizedString(@"menu.clip.pause", nil)
                                     target:self action:@selector(togglePause:)];
    _shortcutPopup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    for (NSInteger i = 0; i < kShortcutCount; i++) {
        [_shortcutPopup addItemWithTitle:@(kShortcuts[i].label)];
        _shortcutPopup.lastItem.tag = kShortcutTagBase + i;
    }
    _shortcutPopup.target = self;
    _shortcutPopup.action = @selector(selectShortcut:);
    NSButton *clear = [TMTButton ghostButtonWithTitle:NSLocalizedString(@"menu.clip.clear", nil)
                                               target:self action:@selector(clearHistory:)];
    _enableBox = [NSButton checkboxWithTitle:NSLocalizedString(@"menu.clip.enable", nil)
                                      target:self action:@selector(toggleEnabled:)];
    _passwordsBox = [NSButton checkboxWithTitle:NSLocalizedString(@"clip.settings.capturePasswords", nil)
                                         target:self action:@selector(toggleCapturePasswords:)];

    NSStackView *actions = [NSStackView stackViewWithViews:@[ _openButton, clear ]];
    actions.spacing = 8;
    TMTStackAddFullWidth(stack, TMTThemeSectionHeader(@"doc.on.clipboard", NSLocalizedString(@"window.section.clip", nil), nil));
    TMTStackAddFullWidth(stack, TMTThemeCard(@[ _enableBox, _pauseBox, _passwordsBox ]));
    TMTStackAddFullWidth(stack, TMTThemeCard(@[
        TMTThemeRow(NSLocalizedString(@"menu.clip.shortcut", nil), _shortcutPopup), actions,
    ]));

    _sectionView = stack;
    [self refreshSection];
    return _sectionView;
}

- (void)refreshSection
{
    BOOL enabled = [_defaults boolForKey:kEnabled];
    _enableBox.state = enabled ? NSControlStateValueOn : NSControlStateValueOff;
    _pauseBox.state = [_defaults boolForKey:kPaused] ? NSControlStateValueOn : NSControlStateValueOff;
    _pauseBox.enabled = enabled;
    _passwordsBox.state = [_defaults boolForKey:kCapturePasswords] ? NSControlStateValueOn : NSControlStateValueOff;
    _passwordsBox.enabled = enabled;
    _openButton.enabled = enabled;
    _openButton.title = [NSString stringWithFormat:@"%@ (%@)", NSLocalizedString(@"menu.clip.open", nil),
                                                   @(kShortcuts[[self shortcutIndex]].label)];
    _shortcutPopup.enabled = enabled;
    // A shortcut that failed to register (taken by another app) shows no
    // selection; while Clip is disabled the saved choice is shown (dimmed).
    if (_hotKeyToken != 0 || !enabled)
        [_shortcutPopup selectItemWithTag:kShortcutTagBase + [self shortcutIndex]];
    else
        [_shortcutPopup selectItem:nil];
    TMTThemeTint(_enableBox);
    TMTThemeTint(_pauseBox);
    TMTThemeTint(_passwordsBox);
}

- (void)toggleCapturePasswords:(id)sender
{
    (void)sender;
    BOOL on = ![_defaults boolForKey:kCapturePasswords];
    [_defaults setBool:on forKey:kCapturePasswords];
    _watcher.capturePasswords = on;
    [self refreshSection];
}

- (void)openFromSettings:(id)sender
{
    (void)sender;
    [self openPicker];
}

- (void)togglePause:(id)sender
{
    (void)sender;
    BOOL paused = ![_defaults boolForKey:kPaused];
    [_defaults setBool:paused forKey:kPaused];
    _watcher.paused = paused;
    [self refreshSection];
}

- (void)selectShortcut:(NSPopUpButton *)sender
{
    [_defaults setInteger:sender.selectedTag - kShortcutTagBase forKey:kShortcut];
    if ([_defaults boolForKey:kEnabled])
        [self registerHotKey];
    [self refreshSection];
}

- (void)toggleEnabled:(id)sender
{
    (void)sender;
    BOOL enabled = ![_defaults boolForKey:kEnabled];
    [_defaults setBool:enabled forKey:kEnabled];
    if (enabled) {
        [self enableWhenPermitted];
    } else {
        [_gate stop];
        [self disable];
    }
    [self refreshSection];
}

- (void)clearHistory:(id)sender
{
    (void)sender;
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = NSLocalizedString(@"alert.clip.clear.title", nil);
    alert.informativeText = NSLocalizedString(@"alert.clip.clear.message", nil);
    [alert addButtonWithTitle:NSLocalizedString(@"alert.clip.clear.confirm", nil)];
    [alert addButtonWithTitle:NSLocalizedString(@"alert.cancel", nil)];
    [NSApp activateIgnoringOtherApps:YES];
    if ([alert runModal] != NSAlertFirstButtonReturn || ![self loadIfNeeded])
        return;
    clip_history_clear(_history, remove_blob_async, (__bridge void *)self);
    [self save];
    // After the blob removals and the save queued above (same serial queue
    // for the I/O; -save hops through main first, so queue behind it too).
    dispatch_async(dispatch_get_main_queue(), ^{
        [self removeUnlistedFiles];
        [self deleteSecretKeysIfUnused];
    });
}

/// After Clear History: item files no entry names (left by a corrupt index) and the image
/// copies made for pasting. Main waits for _io, so the history cannot change meanwhile.
- (void)removeUnlistedFiles
{
    dispatch_sync(_io, ^{
        clip_store_remove_orphans(self->_store, self->_history, INT64_MAX);
    });
    NSURL *caches = [NSFileManager.defaultManager URLsForDirectory:NSCachesDirectory
                                                         inDomains:NSUserDomainMask].firstObject;
    NSString *bundleID = NSBundle.mainBundle.bundleIdentifier;
    if (!caches || bundleID.length == 0)
        return;
    NSString *dir = [caches.path stringByAppendingPathComponent:bundleID];
    for (NSString *name in @[ @"paste", @"copied" ])
        [NSFileManager.defaultManager removeItemAtPath:[dir stringByAppendingPathComponent:name] error:NULL];
}

/// Drops the password keys once no Password item is left (pinned ones survive
/// Clear History). Checked and queued in one main-thread turn, so a password
/// captured meanwhile keeps its key; captures encrypt on main, after this.
- (void)deleteSecretKeysIfUnused
{
    for (size_t i = 0; i < _history->count; i++) {
        if (_history->items[i].kind == CLIP_KIND_PASSWORD)
            return;
    }
    ClipSecretBox *secrets = _secrets;
    dispatch_sync(_io, ^{
        [secrets deleteKeys];
    });
}

@end
