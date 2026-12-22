// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "TermSSHPrompts.h"

#import "TermVault.h"

static const CGFloat kFieldWidth = 280;
static const NSUInteger kLongPrompt = 160;   // longer host-key prompts go in a scroll view

@implementation TermSSHPrompts

+ (void)presentPrompt:(NSString *)prompt
                 kind:(TermAskpassKind)kind
           secretKind:(NSString *)secretKind
               window:(NSWindow *)window
                reply:(void (^)(NSMutableData *, BOOL))reply
{
    NSAlert *alert = [NSAlert new];
    NSTextField *field = nil;
    NSButton *save = nil;

    if (kind == TermAskpassKindHostKey) {
        alert.alertStyle = NSAlertStyleWarning;
        alert.messageText = NSLocalizedString(@"term.ssh.hostkey.title", nil);
        // Reject first: it is the default button, so Return rejects.
        [alert addButtonWithTitle:NSLocalizedString(@"term.ssh.hostkey.reject", nil)];
        [alert addButtonWithTitle:NSLocalizedString(@"term.ssh.hostkey.accept", nil)];
        if (prompt.length > kLongPrompt) {
            NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 0, 460, 180)];
            scroll.hasVerticalScroller = YES;
            scroll.borderType = NSBezelBorder;
            NSTextView *text = [[NSTextView alloc] initWithFrame:scroll.contentView.bounds];
            text.editable = NO;
            text.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
            text.string = prompt;
            text.autoresizingMask = NSViewWidthSizable;
            scroll.documentView = text;
            alert.accessoryView = scroll;
        } else {
            alert.informativeText = prompt;
        }
    } else {
        alert.messageText = NSLocalizedString(@"term.ssh.prompt.title", nil);
        alert.informativeText = prompt;
        if (kind == TermAskpassKindOther)
            alert.alertStyle = NSAlertStyleInformational;
        [alert addButtonWithTitle:NSLocalizedString(@"term.ssh.ok", nil)];
        [alert addButtonWithTitle:NSLocalizedString(@"term.ssh.cancel", nil)];
        if (kind == TermAskpassKindSecret && !secretKind) {
            // Not a prompt of this host (jump host, server text): never offered for saving.
            field = [[NSSecureTextField alloc] initWithFrame:NSMakeRect(0, 0, kFieldWidth, 24)];
            alert.accessoryView = field;
        } else if (kind == TermAskpassKindSecret) {
            field = [[NSSecureTextField alloc] initWithFrame:NSMakeRect(0, 28, kFieldWidth, 24)];
            save = [NSButton checkboxWithTitle:NSLocalizedString(@"term.ssh.saveInKeychain", nil)
                                        target:nil action:NULL];
            save.frame = NSMakeRect(0, 0, kFieldWidth, 20);
            NSView *box = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, kFieldWidth, 52)];
            [box addSubview:field];
            [box addSubview:save];
            alert.accessoryView = box;
        } else {
            field = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, kFieldWidth, 24)];
            alert.accessoryView = field;
        }
        alert.window.initialFirstResponder = field;
    }

    void (^finish)(NSModalResponse) = ^(NSModalResponse response) {
        if (kind == TermAskpassKindHostKey) {
            reply(response == NSAlertSecondButtonReturn ? TermSecretData(@"yes") : nil, NO);
            return;
        }
        if (response != NSAlertFirstButtonReturn) {
            reply(nil, NO);
            return;
        }
        // AppKit keeps its own NSString copy inside the field editor; this is the earliest the
        // answer can move into a wipeable buffer.
        NSMutableData *answer = TermSecretData(field.stringValue ?: @"");
        field.stringValue = @"";
        reply(answer, save.state == NSControlStateValueOn);
    };
    if (window) {
        [alert beginSheetModalForWindow:window completionHandler:finish];
    } else {
        [alert layout];
        [alert.window makeFirstResponder:field];
        finish([alert runModal]);
    }
}

@end
