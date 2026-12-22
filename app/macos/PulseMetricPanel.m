// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "PulseMetricPanel.h"

#import "AppSettings.h"
#import "PulseChartView.h"
#import "PulseProcessListView.h"
#import "PulseUsageView.h"

#include "format.h"

#include <string.h>

static const CGFloat kPanelWidth = 340.0;   // fits a full 39-char IPv6 address on one line
static const CGFloat kInset = 14.0;
static const CGFloat kCornerRadius = 10.0;
static const CGFloat kGapBelowMenuBar = 4.0;
static const CGFloat kChartHeight = 64.0;
static const unsigned short kEscapeKeyCode = 53;

static NSTextField *panel_label(NSString *text, NSFont *font, NSColor *color)
{
    NSTextField *label = [NSTextField labelWithString:text];
    label.font = font;
    label.textColor = color;
    label.lineBreakMode = NSLineBreakByTruncatingTail;
    label.translatesAutoresizingMaskIntoConstraints = NO;
    return label;
}

static BOOL set_text(NSTextField *label, NSString *text)
{
    if ([label.stringValue isEqualToString:text])
        return NO;
    label.stringValue = text;
    return YES;
}

@implementation PulseMetricPanel {
    PulseMetric _metric;
    NSVisualEffectView *_background;
    NSStackView *_stack;
    PulseChartView *_chart;
    PulseProcessListView *_procs;
    PulseUsageView *_usage;

    NSTextField *_headerValue;
    NSTextField *_valueA, *_valueB;          // CPU user/system, Memory used/pressure, Network down/up
    NSTextField *_interfaceValue, *_ipv4Value, *_ipv6Value, *_ssidValue;
    NSView *_ipv6Row, *_ssidRow;
    NSTextField *_publicIPValue, *_locationValue;
    NSView *_publicIPRow, *_locationRow;
    NSString *_publicIP, *_location;
    NSTextField *_peakValue;                 // Network: peak down/up over the chart window
    NSTextField *_netAppsCaption;
    BOOL _netAppsHidden;

    PulseNetInfo _net;
    BOOL _netValid;
    NSString *_ssid;

    id _globalMonitor, _localMonitor;
    BOOL _shown;
}

- (instancetype)init
{
    self = [super initWithContentRect:NSMakeRect(0, 0, kPanelWidth, 200)
                            styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                              backing:NSBackingStoreBuffered
                                defer:YES];
    if (!self)
        return nil;
    self.level = NSPopUpMenuWindowLevel;
    self.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary;
    self.opaque = NO;
    self.backgroundColor = NSColor.clearColor;
    self.hasShadow = YES;
    self.hidesOnDeactivate = NO;
    self.releasedWhenClosed = NO;

    _background = [[NSVisualEffectView alloc] init];
    _background.material = NSVisualEffectMaterialPopover;
    _background.blendingMode = NSVisualEffectBlendingModeBehindWindow;
    _background.state = NSVisualEffectStateActive;
    _background.wantsLayer = YES;
    _background.layer.cornerRadius = kCornerRadius;
    _background.layer.masksToBounds = YES;
    self.contentView = _background;

    _stack = [[NSStackView alloc] init];
    _stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    _stack.alignment = NSLayoutAttributeLeading;
    _stack.spacing = 6;
    _stack.edgeInsets = NSEdgeInsetsMake(kInset - 2, kInset, 8, kInset);
    _stack.translatesAutoresizingMaskIntoConstraints = NO;
    [_background addSubview:_stack];
    [NSLayoutConstraint activateConstraints:@[
        [_stack.topAnchor constraintEqualToAnchor:_background.topAnchor],
        [_stack.leadingAnchor constraintEqualToAnchor:_background.leadingAnchor],
        [_stack.widthAnchor constraintEqualToConstant:kPanelWidth],
    ]];

    _chart = [[PulseChartView alloc] initWithFrame:NSMakeRect(0, 0, kPanelWidth - 2 * kInset, kChartHeight)];
    _chart.translatesAutoresizingMaskIntoConstraints = NO;
    [_chart.heightAnchor constraintEqualToConstant:kChartHeight].active = YES;
    [_chart.widthAnchor constraintEqualToConstant:kPanelWidth - 2 * kInset].active = YES;

    _procs = [[PulseProcessListView alloc] initWithFrame:NSZeroRect];
    _procs.translatesAutoresizingMaskIntoConstraints = NO;
    [_procs.widthAnchor constraintEqualToConstant:kPanelWidth - 2 * kInset].active = YES;

    _usage = [[PulseUsageView alloc] initWithFrame:NSZeroRect];
    _usage.translatesAutoresizingMaskIntoConstraints = NO;
    [_usage.widthAnchor constraintEqualToConstant:kPanelWidth - 2 * kInset].active = YES;

    return self;
}

- (BOOL)canBecomeKeyWindow
{
    return YES;
}

- (BOOL)canBecomeMainWindow
{
    return NO;
}

- (PulseMetric)metric
{
    return _metric;
}

#pragma mark - Content

/// Adds a view to the stack stretched to the content width.
- (void)addFullWidth:(NSView *)view
{
    [_stack addArrangedSubview:view];
    // The chart, process list and usage view are reused across rebuilds and
    // got their width constraint once in -init.
    if (view != _chart && view != _procs && view != _usage)
        [view.widthAnchor constraintEqualToConstant:kPanelWidth - 2 * kInset].active = YES;
}

/// "Key ........ value" row; returns the value label, *outRow the row view.
- (NSTextField *)addRowWithKey:(NSString *)key row:(NSView *_Nullable *_Nullable)outRow
{
    return [self addRowWithKey:key row:outRow wraps:NO];
}

/// wraps: long values break onto more lines instead of pushing the key out.
- (NSTextField *)addRowWithKey:(NSString *)key row:(NSView *_Nullable *_Nullable)outRow wraps:(BOOL)wraps
{
    NSTextField *name = panel_label(NSLocalizedString(key, nil), [NSFont systemFontOfSize:12], NSColor.secondaryLabelColor);
    NSTextField *value = panel_label(@"--", [NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightMedium],
                                     NSColor.labelColor);
    value.alignment = NSTextAlignmentRight;
    value.selectable = YES;   // IP addresses can be copied
    [name setContentCompressionResistancePriority:NSLayoutPriorityRequired
                                   forOrientation:NSLayoutConstraintOrientationHorizontal];
    if (wraps) {
        value.lineBreakMode = NSLineBreakByCharWrapping;
        value.usesSingleLineMode = NO;
        value.maximumNumberOfLines = 0;
        value.preferredMaxLayoutWidth = kPanelWidth - 2 * kInset - ceil(name.intrinsicContentSize.width) - 8;
        [value setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow
                                        forOrientation:NSLayoutConstraintOrientationHorizontal];
    } else {
        [value setContentCompressionResistancePriority:NSLayoutPriorityRequired
                                        forOrientation:NSLayoutConstraintOrientationHorizontal];
    }
    NSView *row = [[NSView alloc] init];
    row.translatesAutoresizingMaskIntoConstraints = NO;
    [row addSubview:name];
    [row addSubview:value];
    NSArray<NSLayoutConstraint *> *vertical = wraps ? @[
        [row.heightAnchor constraintGreaterThanOrEqualToConstant:18],
        [value.topAnchor constraintEqualToAnchor:row.topAnchor constant:1],
        [value.bottomAnchor constraintEqualToAnchor:row.bottomAnchor constant:-1],
        [name.firstBaselineAnchor constraintEqualToAnchor:value.firstBaselineAnchor],
    ] : @[
        [row.heightAnchor constraintEqualToConstant:18],
        [name.centerYAnchor constraintEqualToAnchor:row.centerYAnchor],
        [value.centerYAnchor constraintEqualToAnchor:row.centerYAnchor],
    ];
    [NSLayoutConstraint activateConstraints:vertical];
    [NSLayoutConstraint activateConstraints:@[
        [name.leadingAnchor constraintEqualToAnchor:row.leadingAnchor],
        [value.trailingAnchor constraintEqualToAnchor:row.trailingAnchor],
        [value.leadingAnchor constraintGreaterThanOrEqualToAnchor:name.trailingAnchor constant:8],
    ]];
    [self addFullWidth:row];
    if (outRow)
        *outRow = row;
    return value;
}

- (NSTextField *)addCaption:(NSString *)key
{
    NSTextField *caption = panel_label(NSLocalizedString(key, nil), [NSFont systemFontOfSize:11 weight:NSFontWeightMedium],
                                       NSColor.tertiaryLabelColor);
    [self addFullWidth:caption];
    [_stack setCustomSpacing:4 afterView:caption];
    return caption;
}

- (void)addSeparator
{
    NSBox *line = [[NSBox alloc] init];
    line.boxType = NSBoxSeparator;
    line.translatesAutoresizingMaskIntoConstraints = NO;
    [self addFullWidth:line];
}

- (void)buildContent
{
    for (NSView *view in _stack.arrangedSubviews) {
        [_stack removeArrangedSubview:view];
        [view removeFromSuperview];
    }
    _valueA = _valueB = _interfaceValue = _ipv4Value = _ipv6Value = _ssidValue = nil;
    _ipv6Row = _ssidRow = nil;
    _publicIPValue = _locationValue = nil;
    _publicIPRow = _locationRow = nil;
    _peakValue = nil;
    _netAppsCaption = nil;

    NSString *titleKey = nil;
    switch (_metric) {
    case PulseMetricMemory: titleKey = @"panel.memory.title"; break;
    case PulseMetricCPU: titleKey = @"panel.cpu.title"; break;
    case PulseMetricTemperature: titleKey = @"panel.temperature.title"; break;
    case PulseMetricNetwork: titleKey = @"panel.network.title"; break;
    }
    NSTextField *title = panel_label(NSLocalizedString(titleKey, nil), [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold],
                                     NSColor.labelColor);
    _headerValue = panel_label(@"", [NSFont monospacedDigitSystemFontOfSize:20 weight:NSFontWeightSemibold],
                               NSColor.labelColor);
    _headerValue.alignment = NSTextAlignmentRight;
    NSView *header = [[NSView alloc] init];
    header.translatesAutoresizingMaskIntoConstraints = NO;
    [header addSubview:title];
    [header addSubview:_headerValue];
    [NSLayoutConstraint activateConstraints:@[
        [header.heightAnchor constraintEqualToConstant:28],
        [title.leadingAnchor constraintEqualToAnchor:header.leadingAnchor],
        [title.centerYAnchor constraintEqualToAnchor:header.centerYAnchor],
        [_headerValue.trailingAnchor constraintEqualToAnchor:header.trailingAnchor],
        [_headerValue.centerYAnchor constraintEqualToAnchor:header.centerYAnchor],
    ]];
    [self addFullWidth:header];

    switch (_metric) {
    case PulseMetricCPU:
        _valueA = [self addRowWithKey:@"panel.cpu.user" row:NULL];
        _valueB = [self addRowWithKey:@"panel.cpu.system" row:NULL];
        break;
    case PulseMetricMemory:
        _valueA = [self addRowWithKey:@"panel.memory.used" row:NULL];
        _valueB = [self addRowWithKey:@"panel.memory.pressure" row:NULL];
        break;
    case PulseMetricNetwork:
        _valueA = [self addRowWithKey:@"panel.network.download" row:NULL];
        _valueB = [self addRowWithKey:@"panel.network.upload" row:NULL];
        break;
    case PulseMetricTemperature:
        break;
    }

    [_stack setCustomSpacing:10 afterView:_stack.arrangedSubviews.lastObject];
    [self addCaption:@"panel.history"];
    [self addFullWidth:_chart];

    if (_metric == PulseMetricCPU || _metric == PulseMetricMemory) {
        [_stack setCustomSpacing:10 afterView:_chart];
        [self addCaption:@"panel.topProcesses"];
        _procs.hidden = NO;
        _procs.maxRows = 8;
        _procs.emptyText = @"--";
        [self addFullWidth:_procs];
        [_procs setEntries:NULL count:0 valueKind:PULSE_PROC_SORT_CPU totalMemory:0];
    } else if (_metric == PulseMetricNetwork) {
        [_stack setCustomSpacing:4 afterView:_chart];
        _peakValue = panel_label(@"--", [NSFont monospacedDigitSystemFontOfSize:11 weight:NSFontWeightSemibold],
                                 NSColor.labelColor);
        [self addFullWidth:_peakValue];
        [_stack setCustomSpacing:10 afterView:_peakValue];
        [self addCaption:@"panel.network.usage.title"];
        _usage.ledger = [self.dataSource usageLedgerForMetricPanel:self];
        _usage.settings = self.settings;
        [self addFullWidth:_usage];
        [_usage reload];
        [_stack setCustomSpacing:10 afterView:_usage];
        _interfaceValue = [self addRowWithKey:@"panel.network.interface" row:NULL];
        _ipv4Value = [self addRowWithKey:@"panel.network.localIPv4" row:NULL];
        NSView *row = nil;
        _ipv6Value = [self addRowWithKey:@"panel.network.ipv6" row:&row wraps:YES];
        _ipv6Row = row;
        _ssidValue = [self addRowWithKey:@"panel.network.wifiName" row:&row];
        _ssidRow = row;
        [self applyNetInfo];
        _publicIPValue = [self addRowWithKey:@"panel.network.publicIP" row:&row];
        _publicIPRow = row;
        _locationValue = [self addRowWithKey:@"panel.network.location" row:&row wraps:YES];
        _locationRow = row;
        _publicIPRow.hidden = _locationRow.hidden = YES;
        [self applyPublicIP];

        [_stack setCustomSpacing:10 afterView:_stack.arrangedSubviews.lastObject];
        _netAppsCaption = [self addCaption:@"panel.network.apps.title"];
        _procs.hidden = NO;
        _procs.maxRows = 5;
        // Warm-up flash guard: the first net delivery after enabling the job is
        // always baseline-only (empty), which would briefly show the localized
        // empty text while traffic flows. Start with "--" like the CPU/Memory
        // branch; -setNetApps:count:available: switches to the localized text
        // once traffic is actually available.
        _procs.emptyText = @"--";
        [self addFullWidth:_procs];
        [_procs setNetEntries:NULL count:0];
        _netAppsHidden = NO;
    }
}

- (void)applyNetInfo
{
    if (!_interfaceValue)
        return;
    NSString *kind = nil;
    if (_netValid) {
        switch (_net.kind) {
        case PULSE_IF_WIFI: kind = NSLocalizedString(@"panel.network.interface.wifi", nil); break;
        case PULSE_IF_ETHERNET: kind = NSLocalizedString(@"panel.network.interface.ethernet", nil); break;
        case PULSE_IF_OTHER: kind = NSLocalizedString(@"panel.network.interface.other", nil); break;
        case PULSE_IF_NONE: break;
        }
    }
    if (kind && _net.name[0])
        kind = [NSString stringWithFormat:NSLocalizedString(@"panel.network.interface.format", nil), kind, @(_net.name)];
    set_text(_interfaceValue, kind ?: @"--");
    set_text(_ipv4Value, _netValid && _net.ipv4[0] ? @(_net.ipv4) : @"--");
    BOOL hasIPv6 = _netValid && _net.ipv6[0];
    // IPv6 wraps: a text change can change the row height.
    BOOL changed = set_text(_ipv6Value, hasIPv6 ? @(_net.ipv6) : @"");
    set_text(_ssidValue, _ssid ?: @"");
    changed |= _ipv6Row.hidden == hasIPv6 || _ssidRow.hidden == (_ssid != nil);
    _ipv6Row.hidden = !hasIPv6;
    _ssidRow.hidden = _ssid == nil;
    if (changed && _shown)
        [self fitKeepingTop:NSMaxY(self.frame)];
}

#pragma mark - Updates

- (void)historyDidChange
{
    if (!_shown)
        return;
    MonitorSnapshot s;
    memset(&s, 0, sizeof(s));
    BOOL has = [self.dataSource metricPanel:self latestSnapshot:&s];
    char buf[32], buf2[32];
    const PulseHistory *secondary = NULL;
    const PulseHistory *primary = [self.dataSource metricPanel:self historyForMetric:_metric secondary:&secondary];

    switch (_metric) {
    case PulseMetricCPU:
        if (has && s.status.cpu == MONITOR_OK) {
            format_percent(s.cpu.total_usage, buf, sizeof(buf));
            set_text(_headerValue, @(buf));
            format_percent(s.cpu.user_usage, buf, sizeof(buf));
            set_text(_valueA, @(buf));
            format_percent(s.cpu.system_usage, buf, sizeof(buf));
            set_text(_valueB, @(buf));
        } else {
            set_text(_headerValue, @"--%");
            set_text(_valueA, @"--");
            set_text(_valueB, @"--");
        }
        break;
    case PulseMetricMemory:
        if (has && s.status.memory == MONITOR_OK) {
            format_percent(s.memory.usage_percent, buf, sizeof(buf));
            set_text(_headerValue, @(buf));
            format_bytes(s.memory.used_bytes, buf, sizeof(buf));
            format_bytes(s.memory.total_bytes, buf2, sizeof(buf2));
            set_text(_valueA, [NSString stringWithFormat:@"%@ / %@", @(buf), @(buf2)]);
            format_percent(s.memory.pressure_percent, buf, sizeof(buf));
            set_text(_valueB, @(buf));
        } else {
            set_text(_headerValue, @"--%");
            set_text(_valueA, @"--");
            set_text(_valueB, @"--");
        }
        break;
    case PulseMetricTemperature: {
        int available = has && s.status.temperature == MONITOR_OK && s.temperature.available;
        format_temperature(s.temperature.temperature_celsius, available, buf, sizeof(buf));
        set_text(_headerValue, @(buf));
        break;
    }
    case PulseMetricNetwork:
        set_text(_headerValue, @"");
        if (has && s.status.network == MONITOR_OK) {
            format_transfer_rate(s.network.rx_bytes_per_sec, buf, sizeof(buf));
            set_text(_valueA, [@"↓ " stringByAppendingString:@(buf)]);
            format_transfer_rate(s.network.tx_bytes_per_sec, buf, sizeof(buf));
            set_text(_valueB, [@"↑ " stringByAppendingString:@(buf)]);
        } else {
            set_text(_valueA, @"--");
            set_text(_valueB, @"--");
        }
        [_usage reload];
        break;
    }

    if (_peakValue && primary && secondary) {
        if (pulse_history_count(primary) == 0) {
            set_text(_peakValue, @"--");
        } else {
            format_transfer_rate(pulse_history_max(primary), buf, sizeof(buf));
            format_transfer_rate(pulse_history_max(secondary), buf2, sizeof(buf2));
            set_text(_peakValue, [NSString stringWithFormat:NSLocalizedString(@"panel.network.max", nil), @(buf), @(buf2)]);
        }
    }

    if (primary) {
        BOOL percent = _metric == PulseMetricCPU || _metric == PulseMetricMemory;
        [_chart setPrimary:primary secondary:secondary maxValue:percent ? 100.0 : 0.0];
    }
}

- (void)setProcesses:(const PulseProcEntry *)entries count:(size_t)count totalMemory:(uint64_t)totalBytes
{
    if (!_shown || (_metric != PulseMetricCPU && _metric != PulseMetricMemory))
        return;
    PulseProcSort kind = _metric == PulseMetricMemory ? PULSE_PROC_SORT_MEMORY : PULSE_PROC_SORT_CPU;
    [_procs setEntries:entries count:count valueKind:kind totalMemory:totalBytes];
}

- (void)setNetInfo:(const PulseNetInfo *)info ssid:(NSString *)ssid
{
    _netValid = info != NULL;
    if (info)
        _net = *info;
    else
        memset(&_net, 0, sizeof(_net));
    _ssid = ssid.length > 0 ? [ssid copy] : nil;
    [self applyNetInfo];
}

- (void)setPublicIP:(NSString *)ip location:(NSString *)location
{
    _publicIP = [ip copy];
    _location = [location copy];
    [self applyPublicIP];
}

- (void)applyPublicIP
{
    if (!_publicIPValue)
        return;
    set_text(_publicIPValue, _publicIP ?: @"");
    // Location wraps: a text change can change the row height.
    BOOL changed = set_text(_locationValue, _location ?: @"");
    changed |= _publicIPRow.hidden == (_publicIP != nil) || _locationRow.hidden == (_location != nil);
    _publicIPRow.hidden = _publicIP == nil;
    _locationRow.hidden = _location == nil;
    if (changed && _shown)
        [self fitKeepingTop:NSMaxY(self.frame)];
}

- (void)setNetApps:(const PulseNetAppEntry *)entries count:(size_t)count available:(BOOL)available
{
    if (!_shown || _metric != PulseMetricNetwork || !_netAppsCaption)
        return;
    BOOL hide = !available;
    if (hide != _netAppsHidden) {
        _netAppsHidden = hide;
        _netAppsCaption.hidden = hide;
        _procs.hidden = hide;
        [self fitKeepingTop:NSMaxY(self.frame)];
    }
    if (!hide) {
        _procs.emptyText = NSLocalizedString(@"panel.network.apps.empty", nil);
        [_procs setNetEntries:entries count:count];
    }
}

#pragma mark - Show / dismiss

- (void)fitKeepingTop:(CGFloat)top
{
    [_background layoutSubtreeIfNeeded];
    CGFloat height = ceil(_stack.fittingSize.height);
    NSRect frame = self.frame;
    frame.size = NSMakeSize(kPanelWidth, height);
    frame.origin.y = top - height;
    [self setFrame:frame display:_shown];
}

- (void)showMetric:(PulseMetric)metric anchorRect:(NSRect)anchor screen:(NSScreen *)screen
{
    _metric = metric;
    [self buildContent];

    NSRect visible = (screen ?: NSScreen.mainScreen).visibleFrame;
    // Top of the visible frame = bottom of the menu bar.
    CGFloat top = MIN(NSMinY(anchor), NSMaxY(visible)) - kGapBelowMenuBar;
    CGFloat x = NSMinX(anchor);
    x = MIN(x, NSMaxX(visible) - kPanelWidth);
    x = MAX(x, NSMinX(visible));
    [self setFrameOrigin:NSMakePoint(x, top)];

    BOOL wasShown = _shown;
    _shown = YES;
    [self historyDidChange];
    [self fitKeepingTop:top];
    if (!wasShown)
        [self installMonitors];
    [self makeKeyAndOrderFront:nil];
}

- (void)installMonitors
{
    __weak PulseMetricPanel *weakSelf = self;
    NSEventMask mask = NSEventMaskLeftMouseDown | NSEventMaskRightMouseDown;
    // Clicks in other apps (or the desktop, or another app's menu bar item).
    _globalMonitor = [NSEvent addGlobalMonitorForEventsMatchingMask:mask handler:^(NSEvent *event) {
        (void)event;
        [weakSelf dismiss];
    }];
    // Clicks in our own windows other than the panel. Status-item buttons are
    // left to -statusItemClicked: so a click on the same item toggles.
    _localMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:mask handler:^NSEvent *(NSEvent *event) {
        PulseMetricPanel *panel = weakSelf;
        if (!panel)
            return event;
        NSWindow *window = event.window;
        BOOL statusItem = window && panel.isStatusItemWindow && panel.isStatusItemWindow(window);
        // Windows above the panel (e.g. the Snap overlay) must not close it:
        // the panel stays in a screenshot.
        BOOL above = window && window.level > panel.level;
        if (window != panel && !statusItem && !above)
            [panel dismiss];
        return event;
    }];
}

- (void)removeMonitors
{
    if (_globalMonitor)
        [NSEvent removeMonitor:_globalMonitor];
    if (_localMonitor)
        [NSEvent removeMonitor:_localMonitor];
    _globalMonitor = _localMonitor = nil;
}

- (void)dismiss
{
    if (!_shown)
        return;
    _shown = NO;
    [self removeMonitors];
    [self orderOut:nil];
    [_procs clearCache];
    if (self.onClose)
        self.onClose();
}

- (BOOL)isShown
{
    return _shown;
}

- (void)cancelOperation:(id)sender
{
    (void)sender;
    [self dismiss];
}

- (void)keyDown:(NSEvent *)event
{
    if (event.keyCode == kEscapeKeyCode) {
        [self dismiss];
        return;
    }
    [super keyDown:event];
}

@end
