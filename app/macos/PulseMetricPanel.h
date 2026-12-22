// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <AppKit/AppKit.h>

#import "PulseMetric.h"

#include "monitor_types.h"
#include "net_apps.h"
#include "proc_table.h"
#include "pulse_history.h"
#include "pulse_netinfo.h"
#include "usage_ledger.h"

@class AppSettings;

NS_ASSUME_NONNULL_BEGIN

@class PulseMetricPanel;

/// The panel pulls histories and the latest snapshot from its owner, so it
/// never keeps its own copies between ticks.
@protocol PulseMetricPanelDataSource <NSObject>
/// Primary history for metric; *secondary is set for Network (upload), else NULL.
- (const PulseHistory *)metricPanel:(PulseMetricPanel *)panel
                   historyForMetric:(PulseMetric)metric
                          secondary:(const PulseHistory *_Nullable *_Nonnull)secondary;
/// NO until the first snapshot arrived.
- (BOOL)metricPanel:(PulseMetricPanel *)panel latestSnapshot:(MonitorSnapshot *)snapshot;
/// Network usage history (hourly buckets); NULL when unavailable. Main thread only.
- (nullable const UsageLedger *)usageLedgerForMetricPanel:(PulseMetricPanel *)panel;
@end

/// Borderless non-activating dropdown under a Pulse status item: details,
/// 60 s chart, top processes (CPU/Memory) or interface info (Network). One
/// shared instance.
@interface PulseMetricPanel : NSPanel

@property (nonatomic, readonly) PulseMetric metric;
/// YES from -showMetric:anchorRect:screen: until -dismiss.
@property (nonatomic, readonly, getter=isShown) BOOL shown;
@property (nonatomic, weak, nullable) id<PulseMetricPanelDataSource> dataSource;
/// Passed to the Data Usage view so its range survives restarts.
@property (nonatomic, nullable) AppSettings *settings;
@property (nonatomic, copy, nullable) void (^onClose)(void);
/// YES for a status-item button window: a click there is handled by the
/// status item toggle, not by the outside-click monitor.
@property (nonatomic, copy, nullable) BOOL (^isStatusItemWindow)(NSWindow *window);

- (instancetype)init;

/// anchor: the clicked column in screen coordinates; the panel opens below
/// the menu bar, left-aligned with it and clamped into screen.visibleFrame.
- (void)showMetric:(PulseMetric)metric anchorRect:(NSRect)anchor screen:(nullable NSScreen *)screen;
- (void)dismiss;

/// Re-read the latest snapshot (labels) and histories (chart).
- (void)historyDidChange;
// Memory "% of total" uses the latest snapshot's MemoryStats.total_bytes (monitor_types.h:31),
// passed as totalMemory to PulseProcessListView by PulseStatusController.
- (void)setProcesses:(nullable const PulseProcEntry *)entries count:(size_t)count totalMemory:(uint64_t)totalBytes;
/// info NULL = unavailable. ssid nil hides the Wi-Fi name row.
- (void)setNetInfo:(nullable const PulseNetInfo *)info ssid:(nullable NSString *)ssid;
/// Public IP + location rows; nil hides the row. Kept across panel rebuilds.
- (void)setPublicIP:(nullable NSString *)ip location:(nullable NSString *)location;
/// Top apps by network usage (Network panel only). available NO hides the block.
- (void)setNetApps:(nullable const PulseNetAppEntry *)entries count:(size_t)count available:(BOOL)available;

@end

NS_ASSUME_NONNULL_END
