// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "PulseStatusController.h"

#import <CoreWLAN/CoreWLAN.h>
#import <Network/Network.h>

#import "PulseMetricPanel.h"
#import "PulsePublicIP.h"
#import "PulseStatusRenderer.h"
#import "TMTTheme.h"

#include "format.h"
#include "proc_table.h"
#include "pulse_history.h"
#include "pulse_netinfo.h"
#include "pulse_platform.h"
#include "pulse_netapps.h"
#include "pulse_procs.h"
#include "pulse_sampler.h"
#include "usage_ledger.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef NS_ENUM(NSInteger, PulseMemoryModeTag) {
    PulseMemoryModeTagUsed = 100,
    PulseMemoryModeTagPressure,
};

static const unsigned kHistoryWindowSec = 60;
enum { kTopProcesses = 8, kTopNetApps = 5 };
static const size_t kProcTableInitialCapacity = 1024;
static const NSTimeInterval kUsageFlushInterval = 60.0;

typedef struct {
    char memory[16];          /* used % */
    char pressure[16];        /* pressure % */
    char cpu[16];
    char temperature[16];
    char upload[32];
    char download[32];
} PulseTexts;

@interface PulseStatusController () <PulseMetricPanelDataSource>
- (void)applySnapshot:(const MonitorSnapshot *)snapshot;
- (void)applyProcessesByCPU:(const PulseProcEntry *)byCPU count:(size_t)cpuCount
                   byMemory:(const PulseProcEntry *)byMemory count:(size_t)memoryCount
                     result:(MonitorResult)result;
- (void)applyNetApps:(const PulseNetAppEntry *)entries count:(size_t)count result:(MonitorResult)result;
@end

@implementation PulseStatusController {
    AppSettings *_settings;
    NSStatusItem *_items[PulseMetricCount];
    PulseStatusRenderer *_renderers[PulseMetricCount];
    PulseSampler *_sampler;
    PulseTexts _texts;
    BOOL _hasTexts;

    PulseHistory _cpuHistory, _memHistory, _tempHistory, _rxHistory, _txHistory;
    MonitorSnapshot _snapshot;
    BOOL _hasSnapshot;

    PulseMetricPanel *_panel;
    PulseProcTable *_procTable;   // created in -start, kept for app lifetime
    PulseProcEntry _topCPU[kTopProcesses], _topMemory[kTopProcesses];
    size_t _topCPUCount, _topMemoryCount;
    BOOL _hasProcs;
    PulseNetAppTable *_netAppsTable;   // created in -start, kept for app lifetime
    PulseNetAppEntry _topNet[kTopNetApps];
    size_t _topNetCount;
    BOOL _netAppsActive;
    BOOL _netAppsWarm;
    BOOL _hasNetApps;
    BOOL _netAppsAvailable;
    nw_path_monitor_t _pathMonitor;
    BOOL _pathPrimed;             // first path callback (fired on start) already seen
    PulsePublicIP *_publicIP;     // created on first use
    UsageLedger *_usage;          // allocated once in -start, main thread only
    NSString *_usagePath;
    NSTimer *_usageFlushTimer;

    NSStackView *_settingsView;
    NSButton *_showBoxes[PulseMetricCount];
    TMTStatusLED *_showLEDs[PulseMetricCount];
    NSTextField *_summary;
    NSButton *_modeUsed, *_modePressure;
    NSPopUpButton *_intervalPopup;
    NSButton *_publicIPBox;
}

static void on_snapshot(const MonitorSnapshot *snapshot, void *user_data)
{
    PulseStatusController *controller = (__bridge PulseStatusController *)user_data;
    [controller applySnapshot:snapshot];
}

static void on_procs(const PulseProcEntry *by_cpu, size_t cpu_count,
                     const PulseProcEntry *by_memory, size_t memory_count,
                     MonitorResult result, void *user_data)
{
    PulseStatusController *controller = (__bridge PulseStatusController *)user_data;
    [controller applyProcessesByCPU:by_cpu count:cpu_count byMemory:by_memory count:memory_count result:result];
}

static void on_netapps(const PulseNetAppEntry *entries, size_t count, MonitorResult result, void *user_data)
{
    PulseStatusController *controller = (__bridge PulseStatusController *)user_data;
    [controller applyNetApps:entries count:count result:result];
}

- (instancetype)initWithSettings:(AppSettings *)settings
{
    if ((self = [super init])) {
        _settings = settings;
        _menuBarVisible = YES;
        memset(&_texts, 0, sizeof(_texts));
        memset(&_snapshot, 0, sizeof(_snapshot));
        [self resetHistories];
    }
    return self;
}

- (void)dealloc
{
    [NSNotificationCenter.defaultCenter removeObserver:self];
    [self stopPathMonitor];
    pulse_sampler_destroy(_sampler);
    pulse_netapps_stop();
    // The sampler may have had a tick in flight holding the table: free it
    // only after destroy returned (pulse_sampler_set_procs contract).
    proc_table_destroy(_procTable);
    net_apps_destroy(_netAppsTable);
    [_usageFlushTimer invalidate];
    // The panel's usage view points into _usage: drop the panel first.
    _panel = nil;
    free(_usage);
    for (NSInteger m = 0; m < PulseMetricCount; m++) {
        if (_items[m])
            [NSStatusBar.systemStatusBar removeStatusItem:_items[m]];
    }
}

- (void)start
{
    for (NSInteger m = 0; m < PulseMetricCount; m++)
        _renderers[m] = [[PulseStatusRenderer alloc] init];
    [self rebuildStatusItems];

    // Displays added/removed or scale changes: re-rasterize at the new scale.
    [NSNotificationCenter.defaultCenter addObserver:self
                                           selector:@selector(screensChanged:)
                                               name:NSApplicationDidChangeScreenParametersNotification
                                             object:nil];

    [self loadUsage];
    _sampler = pulse_sampler_create(pulse_platform_backend(), on_snapshot, (__bridge void *)self);
    if (_sampler) {
        pulse_sampler_start(_sampler, (unsigned int)_settings.refreshInterval);
        [self startBackgroundJobs];
    }
}

/// Per-process and per-app network sampling run for the app's lifetime so a
/// panel opens with its list already filled.
- (void)startBackgroundJobs
{
    _procTable = proc_table_create(pulse_procs_source(), kProcTableInitialCapacity);
    if (_procTable)
        pulse_sampler_set_procs(_sampler, _procTable, kTopProcesses, on_procs);
    _netAppsTable = net_apps_create(pulse_netapps_source());
    [self startNetApps];
}

/// Also retried on each Network panel open, so a source that was not ready
/// at launch recovers without restarting the app.
- (void)startNetApps
{
    if (_netAppsActive || !_netAppsTable || !_sampler || !pulse_netapps_start())
        return;
    _netAppsWarm = NO;   // the (re-)enabled job's first delivery is baseline-only
    pulse_sampler_set_netapps(_sampler, _netAppsTable, kTopNetApps, on_netapps);
    _netAppsActive = YES;
}

- (void)screensChanged:(NSNotification *)notification
{
    (void)notification;
    for (NSInteger m = 0; m < PulseMetricCount; m++)
        [self renderItem:m];
}

- (void)handleWake
{
    if (_sampler)
        pulse_sampler_reset_deltas(_sampler);
    if (_usage)
        usage_ledger_reset_baseline(_usage);
}

#pragma mark - Usage ledger

- (void)loadUsage
{
    NSURL *support = [NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory
                                                           inDomains:NSUserDomainMask].firstObject;
    NSString *bundleID = NSBundle.mainBundle.bundleIdentifier ?: @"com.tmt.utilities";
    NSString *dir = [[support.path stringByAppendingPathComponent:bundleID] stringByAppendingPathComponent:@"Pulse"];
    [NSFileManager.defaultManager createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:NULL];
    _usagePath = [dir stringByAppendingPathComponent:@"usage.bin"];
    _usage = calloc(1, sizeof(*_usage));
    if (!_usage)
        return;
    usage_ledger_load(_usage, _usagePath.fileSystemRepresentation);   // failure leaves it empty
    __weak PulseStatusController *weakSelf = self;
    _usageFlushTimer = [NSTimer scheduledTimerWithTimeInterval:kUsageFlushInterval repeats:YES block:^(NSTimer *timer) {
        (void)timer;
        [weakSelf flushUsage];
    }];
    _usageFlushTimer.tolerance = 10.0;
}

- (void)flushUsage
{
    if (_usage && _usage->dirty)
        usage_ledger_save(_usage, _usagePath.fileSystemRepresentation);
}

- (void)handleQuit
{
    [_usageFlushTimer invalidate];
    _usageFlushTimer = nil;
    [self flushUsage];
}

- (void)resetHistories
{
    unsigned capacity = pulse_history_capacity_for((unsigned)_settings.refreshInterval, kHistoryWindowSec);
    pulse_history_init(&_cpuHistory, capacity);
    pulse_history_init(&_memHistory, capacity);
    pulse_history_init(&_tempHistory, capacity);
    pulse_history_init(&_rxHistory, capacity);
    pulse_history_init(&_txHistory, capacity);
}

#pragma mark - Status items

- (BOOL)isShown:(PulseMetric)metric
{
    switch (metric) {
    case PulseMetricMemory: return _settings.showMemory;
    case PulseMetricCPU: return _settings.showCPU;
    case PulseMetricTemperature: return _settings.showTemperature;
    case PulseMetricNetwork: return _settings.showNetwork;
    }
    return NO;
}

- (void)setMenuBarVisible:(BOOL)visible
{
    if (visible == _menuBarVisible)
        return;
    _menuBarVisible = visible;
    if (_renderers[0])   // started: apply now; before -start the flag is just remembered
        [self rebuildStatusItems];
}

- (void)rebuildStatusItems
{
    [_panel dismiss];
    for (NSInteger m = 0; m < PulseMetricCount; m++) {
        if (_items[m])
            [NSStatusBar.systemStatusBar removeStatusItem:_items[m]];
        _items[m] = nil;
    }
    if (!_menuBarVisible)
        return;

    BOOL shown[PulseMetricCount];
    BOOL any = NO;
    for (NSInteger m = 0; m < PulseMetricCount; m++) {
        shown[m] = [self isShown:m];
        any |= shown[m];
    }
    if (!any)
        shown[PulseMetricMemory] = YES;   // never zero items; the setting is left as is

    static NSString *const accessibilityKeys[PulseMetricCount] = {
        @"status.accessibility.memory", @"status.accessibility.cpu",
        @"status.accessibility.temperature", @"status.accessibility.network",
    };
    // Stable per metric so ⌘-drag positions survive rebuilds.
    static NSString *const autosaveNames[PulseMetricCount] = {
        @"pulse.memory", @"pulse.cpu", @"pulse.temperature", @"pulse.network",
    };
    // Each new item goes left of the existing ones: create right to left.
    for (NSInteger m = PulseMetricCount - 1; m >= 0; m--) {
        if (!shown[m])
            continue;
        PulseStatusRenderer *renderer = _renderers[m];
        [renderer setShowMemory:m == PulseMetricMemory
                            cpu:m == PulseMetricCPU
                    temperature:m == PulseMetricTemperature
                        network:m == PulseMetricNetwork];
        [self pushTextsToRenderer:m];
        // Fixed length: a variable-length item re-lays out the whole menu bar
        // on every image change.
        NSStatusItem *item = [NSStatusBar.systemStatusBar statusItemWithLength:[renderer width]];
        item.autosaveName = autosaveNames[m];
        NSStatusBarButton *button = item.button;
        button.imagePosition = NSImageOnly;
        button.accessibilityLabel = NSLocalizedString(accessibilityKeys[m], nil);
        button.target = self;
        button.action = @selector(statusItemClicked:);
        button.tag = m;
        _items[m] = item;
        [self renderItem:m];
    }
}

- (void)renderItem:(NSInteger)metric
{
    NSStatusItem *item = _items[metric];
    if (item)
        item.button.image = [_renderers[metric] imageForHeight:NSStatusBar.systemStatusBar.thickness];
}

/// Returns YES when the renderer's text changed.
- (BOOL)pushTextsToRenderer:(NSInteger)metric
{
    if (!_hasTexts)
        return NO;
    const char *memory = _settings.memoryShowsPressure ? _texts.pressure : _texts.memory;
    return [_renderers[metric] setMemory:@(memory)
                                     cpu:@(_texts.cpu)
                             temperature:@(_texts.temperature)
                                  upload:@(_texts.upload)
                                download:@(_texts.download)];
}

- (void)refreshItem:(NSInteger)metric
{
    if ([self pushTextsToRenderer:metric])
        [self renderItem:metric];
}

- (void)setShowMetric:(NSInteger)metric enabled:(BOOL)enabled
{
    switch ((PulseMetric)metric) {
    case PulseMetricMemory: _settings.showMemory = enabled; break;
    case PulseMetricCPU: _settings.showCPU = enabled; break;
    case PulseMetricTemperature: _settings.showTemperature = enabled; break;
    case PulseMetricNetwork: _settings.showNetwork = enabled; break;
    }
    [self rebuildStatusItems];
}

#pragma mark - Snapshot → text

static int copy_if_changed(char *dst, size_t size, const char *src)
{
    if (strcmp(dst, src) == 0)
        return 0;
    strlcpy(dst, src, size);
    return 1;
}

- (void)applySnapshot:(const MonitorSnapshot *)s
{
    char buf[32], rate[24];
    unsigned changed = 0;   // bit per PulseMetric
    const BOOL memoryOK = s->status.memory == MONITOR_OK;
    const BOOL cpuOK = s->status.cpu == MONITOR_OK;
    const BOOL networkOK = s->status.network == MONITOR_OK;
    const BOOL temperatureOK = s->status.temperature == MONITOR_OK && s->temperature.available;

    if (_usage) {
        if (networkOK)
            usage_ledger_feed(_usage, (int64_t)time(NULL), s->network.rx_bytes_total, s->network.tx_bytes_total);
        else
            usage_ledger_reset_baseline(_usage);
    }

    if (memoryOK)
        format_percent(s->memory.usage_percent, buf, sizeof(buf));
    else
        strlcpy(buf, "--%", sizeof(buf));
    if (copy_if_changed(_texts.memory, sizeof(_texts.memory), buf))
        changed |= 1u << PulseMetricMemory;

    if (memoryOK)
        format_percent(s->memory.pressure_percent, buf, sizeof(buf));
    else
        strlcpy(buf, "--%", sizeof(buf));
    if (copy_if_changed(_texts.pressure, sizeof(_texts.pressure), buf))
        changed |= 1u << PulseMetricMemory;

    if (cpuOK)
        format_percent(s->cpu.total_usage, buf, sizeof(buf));
    else
        strlcpy(buf, "--%", sizeof(buf));
    if (copy_if_changed(_texts.cpu, sizeof(_texts.cpu), buf))
        changed |= 1u << PulseMetricCPU;

    format_temperature(s->temperature.temperature_celsius, temperatureOK, buf, sizeof(buf));
    if (copy_if_changed(_texts.temperature, sizeof(_texts.temperature), buf))
        changed |= 1u << PulseMetricTemperature;

    /* Rates only; the view draws the ↑/↓ arrows in a fixed position. */
    int net = 0;
    if (networkOK) {
        format_transfer_rate(s->network.tx_bytes_per_sec, rate, sizeof(rate));
        net |= copy_if_changed(_texts.upload, sizeof(_texts.upload), rate);
        format_transfer_rate(s->network.rx_bytes_per_sec, rate, sizeof(rate));
        net |= copy_if_changed(_texts.download, sizeof(_texts.download), rate);
    } else {
        net |= copy_if_changed(_texts.upload, sizeof(_texts.upload), "--");
        net |= copy_if_changed(_texts.download, sizeof(_texts.download), "--");
    }
    if (net)
        changed |= 1u << PulseMetricNetwork;

    pulse_history_push(&_cpuHistory, cpuOK ? s->cpu.total_usage : NAN);
    pulse_history_push(&_memHistory, memoryOK ? s->memory.usage_percent : NAN);
    pulse_history_push(&_tempHistory, temperatureOK ? s->temperature.temperature_celsius : NAN);
    pulse_history_push(&_rxHistory, networkOK ? s->network.rx_bytes_per_sec : NAN);
    pulse_history_push(&_txHistory, networkOK ? s->network.tx_bytes_per_sec : NAN);
    _snapshot = *s;
    _hasSnapshot = YES;

    BOOL first = !_hasTexts;
    _hasTexts = YES;
    for (NSInteger m = 0; m < PulseMetricCount; m++) {
        if (first || (changed & (1u << m)))
            [self refreshItem:m];
    }

    if (_panel.isShown)
        [_panel historyDidChange];
}

#pragma mark - Panel

- (PulseMetricPanel *)panel
{
    if (_panel)
        return _panel;
    _panel = [[PulseMetricPanel alloc] init];
    _panel.dataSource = self;
    _panel.settings = _settings;
    __weak PulseStatusController *weakSelf = self;
    _panel.onClose = ^{ [weakSelf stopPanelJobs]; };
    _panel.isStatusItemWindow = ^BOOL(NSWindow *window) {
        PulseStatusController *strongSelf = weakSelf;
        if (!strongSelf)
            return NO;
        for (NSInteger m = 0; m < PulseMetricCount; m++) {
            if (strongSelf->_items[m] && strongSelf->_items[m].button.window == window)
                return YES;
        }
        return NO;
    };
    return _panel;
}

- (void)statusItemClicked:(NSStatusBarButton *)sender
{
    PulseMetric metric = (PulseMetric)sender.tag;
    if (_panel.isShown && _panel.metric == metric) {
        [_panel dismiss];
        return;
    }
    NSRect anchor = [sender.window convertRectToScreen:[sender convertRect:sender.bounds toView:nil]];
    PulseMetricPanel *panel = [self panel];
    [self startJobsForMetric:metric];
    [panel showMetric:metric anchorRect:anchor screen:sender.window.screen];
    [self renderProcesses];
    [self renderNetApps];
}

/// Only the network path monitor is tied to an open panel; per-app sampling
/// runs in the background (-startBackgroundJobs).
- (void)startJobsForMetric:(PulseMetric)metric
{
    if (metric == PulseMetricNetwork) {
        [self refreshNetInfo];
        [self refreshPublicIP:NO];
        [self startPathMonitor];
        [self startNetApps];
    } else {
        [self stopPathMonitor];
    }
}

- (void)stopPanelJobs
{
    [self stopPathMonitor];
}

- (void)applyProcessesByCPU:(const PulseProcEntry *)byCPU count:(size_t)cpuCount
                   byMemory:(const PulseProcEntry *)byMemory count:(size_t)memoryCount
                     result:(MonitorResult)result
{
    if (result != MONITOR_OK)
        cpuCount = memoryCount = 0;
    cpuCount = MIN(cpuCount, (size_t)kTopProcesses);
    memoryCount = MIN(memoryCount, (size_t)kTopProcesses);
    memcpy(_topCPU, byCPU, cpuCount * sizeof(PulseProcEntry));
    memcpy(_topMemory, byMemory, memoryCount * sizeof(PulseProcEntry));
    _topCPUCount = cpuCount;
    _topMemoryCount = memoryCount;
    _hasProcs = YES;
    [self renderProcesses];
}

- (void)renderProcesses
{
    if (!_hasProcs || !_panel.isShown)
        return;
    BOOL memory = _panel.metric == PulseMetricMemory;
    if (!memory && _panel.metric != PulseMetricCPU)
        return;
    uint64_t total = _hasSnapshot && _snapshot.status.memory == MONITOR_OK ? _snapshot.memory.total_bytes : 0;
    [_panel setProcesses:memory ? _topMemory : _topCPU
                   count:memory ? _topMemoryCount : _topCPUCount
             totalMemory:total];
}

- (void)applyNetApps:(const PulseNetAppEntry *)entries count:(size_t)count result:(MonitorResult)result
{
    if (result == MONITOR_OK && !_netAppsWarm) {
        // The first delivery after the job starts is baseline-only (no rates):
        // skip it so the list doesn't show "no activity" before real data.
        _netAppsWarm = YES;
        return;
    }
    _netAppsAvailable = result == MONITOR_OK;
    _topNetCount = _netAppsAvailable ? MIN(count, (size_t)kTopNetApps) : 0;
    memcpy(_topNet, entries, _topNetCount * sizeof(PulseNetAppEntry));
    _hasNetApps = YES;
    [self renderNetApps];
}

- (void)renderNetApps
{
    if (!_panel.isShown || _panel.metric != PulseMetricNetwork)
        return;
    if (!_netAppsActive) {
        [_panel setNetApps:NULL count:0 available:NO];
        return;
    }
    if (_hasNetApps)
        [_panel setNetApps:_topNet count:_topNetCount available:_netAppsAvailable];
}

- (void)refreshNetInfo
{
    PulseNetInfo info;
    memset(&info, 0, sizeof(info));
    BOOL ok = pulse_netinfo_get(&info) == MONITOR_OK;
    // No CoreLocation request: without Location permission ssid is nil and the row stays hidden.
    NSString *ssid = ok && info.kind == PULSE_IF_WIFI ? CWWiFiClient.sharedWiFiClient.interface.ssid : nil;
    [[self panel] setNetInfo:ok ? &info : NULL ssid:ssid];
}

static NSString *location_text(PulsePublicIPResult *r)
{
    char flag[16];
    format_country_flag(r.country.UTF8String, flag, sizeof(flag));
    NSMutableArray<NSString *> *place = [NSMutableArray array];
    if (r.city)
        [place addObject:r.city];
    if (r.country)
        [place addObject:r.country];
    NSString *text = [place componentsJoinedByString:@", "];
    if (flag[0])
        text = text.length ? [NSString stringWithFormat:@"%@ %@", @(flag), text] : @(flag);
    if (r.isp)
        text = text.length ? [NSString stringWithFormat:@"%@ · %@", text, r.isp] : r.isp;
    return text.length ? text : nil;
}

/// Public IP + location from the TMT server; never called while the setting is off.
- (void)refreshPublicIP:(BOOL)force
{
    if (!_settings.showPublicIP) {
        [_publicIP invalidate];
        [_panel setPublicIP:nil location:nil];
        return;
    }
    if (!_publicIP)
        _publicIP = [[PulsePublicIP alloc] init];
    if (force)
        [_publicIP invalidate];
    __weak PulseStatusController *weakSelf = self;
    [_publicIP fetch:^(PulsePublicIPResult *result) {
        PulseStatusController *strongSelf = weakSelf;
        if (!strongSelf || !strongSelf->_settings.showPublicIP)
            return;
        [strongSelf->_panel setPublicIP:result.ip location:result ? location_text(result) : nil];
    }];
}

- (void)startPathMonitor
{
    if (_pathMonitor)
        return;
    _pathPrimed = NO;
    _pathMonitor = nw_path_monitor_create();
    nw_path_monitor_set_queue(_pathMonitor, dispatch_get_main_queue());
    __weak PulseStatusController *weakSelf = self;
    nw_path_monitor_set_update_handler(_pathMonitor, ^(nw_path_t path) {
        (void)path;
        PulseStatusController *strongSelf = weakSelf;
        if (strongSelf && strongSelf->_pathMonitor && strongSelf->_panel.isShown) {
            [strongSelf refreshNetInfo];
            // The first callback fires on start; only later ones are real path changes.
            if (strongSelf->_pathPrimed)
                [strongSelf refreshPublicIP:YES];
            strongSelf->_pathPrimed = YES;
        }
    });
    nw_path_monitor_start(_pathMonitor);
}

- (void)stopPathMonitor
{
    if (!_pathMonitor)
        return;
    nw_path_monitor_cancel(_pathMonitor);
    _pathMonitor = nil;
}

#pragma mark - PulseMetricPanelDataSource

- (const PulseHistory *)metricPanel:(PulseMetricPanel *)panel
                   historyForMetric:(PulseMetric)metric
                          secondary:(const PulseHistory **)secondary
{
    (void)panel;
    *secondary = NULL;
    switch (metric) {
    case PulseMetricMemory: return &_memHistory;
    case PulseMetricCPU: return &_cpuHistory;
    case PulseMetricTemperature: return &_tempHistory;
    case PulseMetricNetwork:
        *secondary = &_txHistory;
        return &_rxHistory;
    }
    return &_cpuHistory;
}

- (BOOL)metricPanel:(PulseMetricPanel *)panel latestSnapshot:(MonitorSnapshot *)snapshot
{
    (void)panel;
    if (!_hasSnapshot)
        return NO;
    *snapshot = _snapshot;
    return YES;
}

- (const UsageLedger *)usageLedgerForMetricPanel:(PulseMetricPanel *)panel
{
    (void)panel;
    return _usage;
}

#pragma mark - Settings section

- (NSString *)sectionTitle
{
    return NSLocalizedString(@"window.section.pulse", nil);
}

- (NSImage *)sectionIcon
{
    return [NSImage imageWithSystemSymbolName:@"waveform.path.ecg" accessibilityDescription:nil];
}

- (BOOL)sectionFillsWidth
{
    return YES;
}

- (NSView *)sectionView
{
    return [self pulseSettingsView];
}

- (NSView *)pulseSettingsView
{
    if (_settingsView)
        return _settingsView;
    NSStackView *stack = TMTSectionStack();
    stack.spacing = 16;
    stack.alignment = NSLayoutAttributeWidth;
    _summary = TMTThemeLabel(@"", 12, NSFontWeightMedium, TMTTheme.accent);
    TMTStackAddFullWidth(stack, TMTThemeSectionHeader(@"waveform.path.ecg",
                                                      NSLocalizedString(@"window.section.pulse", nil), _summary));

    // Show: one row per metric, the checkbox plus an LED mirroring its menu-bar state.
    static NSString *const showKeys[PulseMetricCount] = {
        @"menu.show.memory", @"menu.show.cpu", @"menu.show.temperature", @"menu.show.network",
    };
    NSMutableArray<NSView *> *showViews = [NSMutableArray arrayWithObject:
        TMTThemeCardTitle(NSLocalizedString(@"window.pulse.show", nil))];
    for (NSInteger m = 0; m < PulseMetricCount; m++) {
        _showBoxes[m] = [NSButton checkboxWithTitle:NSLocalizedString(showKeys[m], nil)
                                             target:self action:@selector(toggleShow:)];
        _showBoxes[m].tag = m;
        TMTThemeTint(_showBoxes[m]);
        _showLEDs[m] = [[TMTStatusLED alloc] initWithFrame:NSZeroRect];
        NSStackView *row = [NSStackView stackViewWithViews:@[ _showBoxes[m], _showLEDs[m] ]];
        row.alignment = NSLayoutAttributeCenterY;
        row.spacing = 8;
        [showViews addObject:row];
    }
    TMTStackAddFullWidth(stack, TMTThemeCard(showViews));

    _modeUsed = [NSButton radioButtonWithTitle:NSLocalizedString(@"window.pulse.memoryMode.used", nil)
                                        target:self action:@selector(selectMemoryMode:)];
    _modeUsed.tag = PulseMemoryModeTagUsed;
    _modePressure = [NSButton radioButtonWithTitle:NSLocalizedString(@"window.pulse.memoryMode.pressure", nil)
                                            target:self action:@selector(selectMemoryMode:)];
    _modePressure.tag = PulseMemoryModeTagPressure;
    TMTThemeTint(_modeUsed);
    TMTThemeTint(_modePressure);
    TMTStackAddFullWidth(stack, TMTThemeCard(@[
        TMTThemeCardTitle(NSLocalizedString(@"window.pulse.memoryMode", nil)), _modeUsed, _modePressure,
    ]));

    _intervalPopup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    for (NSNumber *seconds in @[ @1, @2, @5 ]) {
        NSString *key = [NSString stringWithFormat:@"menu.interval.%@", seconds];
        [_intervalPopup addItemWithTitle:NSLocalizedString(key, nil)];
        _intervalPopup.lastItem.tag = seconds.integerValue;
    }
    _intervalPopup.target = self;
    _intervalPopup.action = @selector(selectInterval:);
    // Natural width: the card stack would otherwise stretch the popup.
    NSStackView *intervalRow = [NSStackView stackViewWithViews:@[ _intervalPopup ]];
    TMTStackAddFullWidth(stack, TMTThemeCard(@[
        TMTThemeCardTitle(NSLocalizedString(@"window.pulse.refreshRate", nil)), intervalRow,
    ]));

    _publicIPBox = [NSButton checkboxWithTitle:NSLocalizedString(@"window.pulse.showPublicIP", nil)
                                        target:self action:@selector(toggleShowPublicIP:)];
    TMTThemeTint(_publicIPBox);
    TMTStackAddFullWidth(stack, TMTThemeCard(@[
        TMTThemeCardTitle(NSLocalizedString(@"window.pulse.network", nil)), _publicIPBox,
    ]));

    _settingsView = stack;
    [self refreshSection];
    return _settingsView;
}

- (void)refreshSection
{
    unsigned long shown = 0;
    for (NSInteger m = 0; m < PulseMetricCount; m++) {
        BOOL on = [self isShown:m];
        _showBoxes[m].state = on ? NSControlStateValueOn : NSControlStateValueOff;
        _showLEDs[m].on = on;
        shown += on ? 1 : 0;
    }
    _summary.stringValue = [NSString stringWithFormat:NSLocalizedString(@"pulse.summary", nil),
                                                      shown, (unsigned long)PulseMetricCount];
    _modeUsed.state = _settings.memoryShowsPressure ? NSControlStateValueOff : NSControlStateValueOn;
    _modePressure.state = _settings.memoryShowsPressure ? NSControlStateValueOn : NSControlStateValueOff;
    [_intervalPopup selectItemWithTag:_settings.refreshInterval];
    _publicIPBox.state = _settings.showPublicIP ? NSControlStateValueOn : NSControlStateValueOff;
}

#pragma mark - Actions

- (void)toggleShow:(NSButton *)sender
{
    [self setShowMetric:sender.tag enabled:sender.state == NSControlStateValueOn];
    [self refreshSection];
}

- (void)selectInterval:(NSPopUpButton *)sender
{
    NSInteger seconds = sender.selectedTag;
    if (seconds == _settings.refreshInterval)
        return;
    _settings.refreshInterval = seconds;
    [self resetHistories];
    if (_sampler)
        pulse_sampler_set_interval(_sampler, (unsigned int)_settings.refreshInterval);
    if (_panel.isShown)
        [_panel historyDidChange];
    [self refreshSection];
}

- (void)selectMemoryMode:(NSButton *)sender
{
    _settings.memoryShowsPressure = sender.tag == PulseMemoryModeTagPressure;
    [self refreshItem:PulseMetricMemory];
    [self refreshSection];
}

- (void)toggleShowPublicIP:(NSButton *)sender
{
    _settings.showPublicIP = sender.state == NSControlStateValueOn;
    // Off: drops the cache and clears the rows. On: fetch only if Network is open.
    if (!_settings.showPublicIP || (_panel.isShown && _panel.metric == PulseMetricNetwork))
        [self refreshPublicIP:NO];
    [self refreshSection];
}

@end
