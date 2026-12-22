// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once

#include "wave_bins.h"
#include "wave_watchdog.h"
#include <math.h>

/* Portable monitor policy, shared with the Windows controller's regression test. */
typedef struct {
    size_t bins;
    float peak;
} WaveWindowsLevels;

/* Drains everything pending at tick entry. Bins: at most 256 are counted (the ring's
 * capacity), and the first `cap` of them are copied to `out` when it is not NULL. Samples:
 * discarded unless `read_samples` is NULL (the fullscreen visualizer reads them itself). */
static inline WaveWindowsLevels wave_windows_drain_into(
    size_t (*read_bins)(WaveBin *, size_t), size_t (*read_samples)(float *, size_t),
    WaveBin *out, size_t cap)
{
    WaveWindowsLevels levels = {0, 0.0f};
    WaveBin bins[16];
    float samples[512];
    size_t count, consumed = 0;
    /* Bound work to each ring's capacity: everything pending at tick entry,
     * even at high sample rates, without chasing the producer indefinitely. */
    while (levels.bins < 256 && (count = read_bins(bins, 16)) != 0) {
        for (size_t i = 0; i < count; i++) {
            float peak = fmaxf(fabsf(bins[i].min), fabsf(bins[i].max));
            levels.peak = fmaxf(levels.peak, peak);
            if (out && levels.bins + i < cap)
                out[levels.bins + i] = bins[i];
        }
        levels.bins += count;
    }
    while (read_samples && consumed < 8192 && (count = read_samples(samples, 512)) != 0)
        consumed += count;
    return levels;
}

static inline WaveWindowsLevels wave_windows_drain(
    size_t (*read_bins)(WaveBin *, size_t), size_t (*read_samples)(float *, size_t))
{
    return wave_windows_drain_into(read_bins, read_samples, NULL, 0);
}

static inline WaveWatchdogAction wave_windows_watchdog_tick(
    WaveWatchdog *watchdog, const WaveWatchdogInput *input)
{
    WaveWatchdogInput heartbeat = *input;
    /* WASAPI's idle stream has no packets. A poll heartbeat during silence is
     * delivery progress; retain the shared watchdog's audible-silence rule. */
    if (heartbeat.silent && heartbeat.io_count != watchdog->last_io && !heartbeat.bins)
        heartbeat.bins = 1;
    return wave_watchdog_tick(watchdog, &heartbeat);
}

#ifdef __cplusplus
#include "ModuleController.h"
#include "WaveMeterWindow.h"
#include "WaveVisualizer.h"

extern "C" {
#include "wave_meter.h"
}

#include <cstdint>
#include <string>

namespace tmt {
// TMT Wave on Windows: the floating bass / mid / treble meter and the fullscreen visualizer,
// fed by the WASAPI loopback capture. Capture runs only while Wave is on and something shows
// it (the meter or the visualizer); a watchdog restarts a capture that stopped delivering.
// With TMT Rec installed, R in the fullscreen view records that screen through Rec.
class WaveController final : public ModuleController {
public:
    ~WaveController() override { Shutdown(); }
    bool Create(ModuleHost *host, HWND window) override;
    void Shutdown() override;
    bool Tooltip(wchar_t *out, size_t capacity) override;
    std::vector<MenuEntry> MenuEntries() override;
    void OnCommand(UINT id) override;
    void OnResume() override;
    void OnPeerMessage(int message, const HubWire *wire, HWND sender) override;
private:
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    LRESULT Handle(UINT message, WPARAM wparam, LPARAM lparam);
    void Tick();
    void SetTimerInterval(UINT ms);
    void RefreshTooltip(bool force);

    void LoadSettings();
    void SaveSetting(const wchar_t *name, DWORD value);
    void RegisterHotkeys();
    void UnregisterHotkeys();

    bool WantsCapture() const;
    void UpdateCapture();
    void StartCapture();
    void StopCapture();
    void Fail();
    void ClearFailure();
    void Arm();
    void SetEnabled(bool enabled);
    void ShowMeterIfAllowed();
    void ToggleMeter();
    void ToggleVisualizer();
    void HideVisualizer();
    void CloseVisualizer();
    bool ReadRecState();
    void OnRecordKey();
    void SendRecToggle(HWND rec);
    void RecTick();
    void SetRecPhase(int phase, uint64_t timeout_ns);

    ModuleHost *host_ = nullptr;
    HWND owner_ = nullptr;
    HWND window_ = nullptr;
    UINT timer_ms_ = 0;
    uint64_t last_tick_ns_ = 0;
    uint64_t tooltip_ns_ = 0;
    float tooltip_peak_ = 0.0f;
    std::wstring tooltip_;          // UI thread: the last text built by RefreshTooltip()
    SRWLOCK tip_lock_ = SRWLOCK_INIT;
    wchar_t tip_[128] = {};         // copy of tooltip_ that Tooltip() reads, under tip_lock_

    // Settings (HKCU, per channel).
    bool enabled_ = true;        // Wave is on: something may show and capture may run
    bool meter_hidden_ = false;  // the mini meter was switched off
    bool sparkles_ = true;
    bool hud_hidden_ = false;    // fullscreen readouts hidden with H
    int shortcut_ = 0;           // index of the fullscreen shortcut choice
    bool has_meter_origin_ = false;
    POINT meter_origin_ = {};

    bool capturing_ = false;     // capture was started and not stopped
    bool failed_ = false;        // the watchdog gave up: a menu row or a shortcut retries
    bool start_failed_ = false;  // wave_capture_start() failed: Tick() retries it
    uint64_t retry_ns_ = 0;      // when the start last failed
    bool meter_hotkey_ = false, meter_hotkey_failed_ = false;
    bool visualizer_hotkey_ = false, visualizer_hotkey_failed_ = false;

    // The R key of the fullscreen view: TMT Rec records that screen (see OnRecordKey).
    int rec_phase_ = 0;              // RecPhase: what the link timer waits for
    uint64_t rec_deadline_ns_ = 0;   // when that wait gives up
    bool rec_recording_ = false;     // what Rec last answered (ReadRecState)
    bool rec_state_unread_ = false;  // a REC_STATE arrived while Rec was too busy to be asked
    unsigned rec_watch_ticks_ = 0;   // link timer ticks while a recording is watched
    std::string rec_display_, rec_exclude_;   // the toggle held until a launched Rec is up

    WaveWatchdog watchdog_ = {};
    WaveMeter meter_ = {};
    WaveBin bins_[256] = {};
    WaveMeterWindow meter_window_;
    WaveVisualizer visualizer_;
};
}
#endif
