// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <thread>

namespace tmt {

// What one recording captures. Coordinates are virtual-screen pixels (the app is per-monitor
// DPI aware).
struct RecOptions {
    std::wstring path;
    bool hevc = false;            // HEVC when the encoder takes it, else H.264
    int x = 0, y = 0;             // top-left of the recorded rectangle
    int width = 0, height = 0;
    void *window = nullptr;       // HWND: the rectangle follows this window; recording ends when it closes
    unsigned fps = 30;
    bool cursor = true;           // draw the pointer into the frames
    bool system_audio = false;    // what the default output device plays (WASAPI loopback)
    bool microphone = false;      // the default input device
};

// Records a rectangle of the desktop to an H.264 or HEVC MP4, with an optional AAC track
// that mixes system audio and the microphone. One worker thread does everything: reading the
// desktop at the frame rate (DXGI Desktop Duplication when the rectangle lies on one monitor,
// else a GDI BitBlt), polling the two WASAPI capture clients, and feeding the Media Foundation
// sink writer; video and audio share one QueryPerformanceCounter timeline. The worker never
// touches UI; the owner polls Frames() / ErrorCode() / Running() from the UI thread.
class RecRecorder {
public:
    enum Error { kNone = 0, kNoEncoder, kFailed, kTimeout };

    RecRecorder() = default;
    ~RecRecorder() { Stop(); }
    RecRecorder(const RecRecorder &) = delete;
    RecRecorder &operator=(const RecRecorder &) = delete;

    // True when Media Foundation lists an HEVC video encoder (software or hardware).
    static bool HevcAvailable();
    // True when the default microphone can be opened for capture right now (a device exists
    // and Windows privacy settings let desktop apps use it). Needs COM on the calling thread.
    static bool MicrophoneAvailable();
    // The visible frame of a top-level window (without its drop shadow). False when the
    // window is gone.
    static bool WindowFrame(void *window, int *x, int *y, int *width, int *height);

    // Opens options.path and starts capturing. Returns kNone once the encoder is ready,
    // kTimeout when it is not ready within a few seconds (the worker then winds down and
    // removes the file on its own; Start() fails until it has). A missing audio device or AAC
    // encoder does not fail the start: the recording runs without that sound.
    Error Start(const RecOptions &options);
    // Stops capturing and finalizes the file. Idempotent; returns the error, if any, of the run.
    Error Stop();

    uint64_t Frames() const { return frames_.load(std::memory_order_relaxed); }
    Error ErrorCode() const { return static_cast<Error>(error_.load(std::memory_order_acquire)); }
    // True when the last run closed a playable file, even if an error ended it early.
    bool Saved() const { return saved_.load(std::memory_order_acquire); }
    // False once the worker has ended (stopped, ended by an error, or its window closed).
    bool Running() const { return running_.load(std::memory_order_acquire); }
    // Which sounds the current / last run really records (valid once Start() returned kNone).
    bool SystemAudioActive() const { return system_active_.load(std::memory_order_acquire); }
    bool MicrophoneActive() const { return mic_active_.load(std::memory_order_acquire); }
    // The bit rate (video + audio) of the current / last run, for disk space estimates.
    uint32_t BitsPerSecond() const { return bits_per_second_.load(std::memory_order_acquire); }

private:
    void Run(RecOptions options);
    void CloseReady();

    std::thread worker_;
    std::atomic<bool> stop_{ false };
    std::atomic<bool> running_{ false };
    std::atomic<bool> saved_{ false };
    std::atomic<bool> abandoned_{ false };   // Start() timed out: the worker deletes the file
    std::atomic<bool> system_active_{ false };
    std::atomic<bool> mic_active_{ false };
    std::atomic<uint32_t> bits_per_second_{ 0 };
    std::atomic<uint64_t> frames_{ 0 };
    std::atomic<int> error_{ kNone };
    // Start/worker hand-off of the init result (set before ready_ is signalled). The event
    // stays open until the worker is joined, since a timed-out Start() leaves it running.
    void *ready_ = nullptr;   // event HANDLE, kept opaque so the header needs no <windows.h>
    int init_error_ = kNone;
};

} // namespace tmt
