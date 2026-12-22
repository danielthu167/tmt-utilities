// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Cocoa/Cocoa.h>

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, TermSidebarNodeKind) {
    TermSidebarNodeSection,   // "SSH" / "Serial"
    TermSidebarNodeGroup,     // a host group inside SSH
    TermSidebarNodeHost,
    TermSidebarNodePort,
};

@interface TermSidebarNode : NSObject
@property TermSidebarNodeKind kind;
@property (copy) NSString *title;
@property (nullable) NSValue *host;             // TermHost for Host nodes
@property (copy, nullable) NSString *path;      // device path for Port nodes
@property NSMutableArray<TermSidebarNode *> *children;
@end

/// Source-list sidebar: SSH hosts (grouped by TermHost.group) and serial ports. Serial ports are
/// refreshed by the sidebar's own hot-plug watch, started in init; call -stopWatching on quit.
@interface TermSidebar : NSView

/// Children of the SSH section: groups sorted by name (hosts inside sorted by label) followed by
/// hosts with an empty group. Exposed for tests.
+ (NSArray<TermSidebarNode *> *)sshNodesForHosts:(NSArray<NSValue *> *)hosts;
/// "user@host" when the label is empty.
+ (NSString *)titleForHost:(NSValue *)host;

@property (copy, nullable) void (^onExpandSSH)(void);       // SSH expanded while no hosts are loaded
@property (copy, nullable) void (^onOpenHost)(NSValue *host);
@property (copy, nullable) void (^onOpenSFTP)(NSValue *host);   // host context menu › Open SFTP
@property (copy, nullable) void (^onOpenPort)(NSString *path, NSString *name);
@property (copy, nullable) void (^onAddHost)(void);
@property (copy, nullable) void (^onEditHost)(NSValue *host);
@property (copy, nullable) void (^onDuplicateHost)(NSValue *host);
@property (copy, nullable) void (^onDeleteHost)(NSValue *host);

/// nil = vault not unlocked yet (SSH stays collapsible and asks via onExpandSSH).
- (void)setHosts:(nullable NSArray<NSValue *> *)hosts;
- (void)expandSSH;
/// Selects and scrolls to the host, expanding its group.
- (void)selectHostID:(NSString *)hostID;
/// Extra controls shown under the "Add host…" button (settings checkboxes).
- (void)setFooterViews:(NSArray<NSView *> *)views;
- (void)stopWatching;

@end

NS_ASSUME_NONNULL_END
