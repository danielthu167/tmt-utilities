// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import <Foundation/Foundation.h>

/// One Pulse metric = one status item = one panel kind. Values double as
/// status-button tags and array indices, in menu bar order (left → right).
typedef NS_ENUM(NSInteger, PulseMetric) {
    PulseMetricMemory = 0,
    PulseMetricCPU,
    PulseMetricTemperature,
    PulseMetricNetwork,
};

enum { PulseMetricCount = 4 };
