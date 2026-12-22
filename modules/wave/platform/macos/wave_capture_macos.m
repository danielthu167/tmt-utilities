// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
/*
 * Wave capture on macOS 14.2+: a private, unmuted global stereo process tap
 * inside a private aggregate device; the IOProc block reduces each buffer to
 * bins (no allocation, locks or ObjC) and pushes them to an SPSC ring.
 * Setup/teardown run on one serial queue; a default-output change rebuilds
 * everything after a short debounce.
 */
#import <CoreAudio/CoreAudio.h>
#import <CoreAudio/AudioHardwareTapping.h>
#import <CoreAudio/CATapDescription.h>
#import <Foundation/Foundation.h>
#import <os/log.h>

#include <math.h>
#include <unistd.h>

#include "wave_capture.h"
#include "wave_ring.h"
#include "wave_sample_ring.h"

enum { kHopFrames = 512, kBufferFrames = 1024, kScratchBins = 64 };

/*
 * Threads: the main thread never waits on g_queue (a rebuild may sit in
 * AudioDeviceStart while macOS shows the permission prompt). It only
 * dispatch_async's lifecycle work, reads g_state atomically and pops the ring.
 * The HAL listener runs on its own queue so removing it never waits on itself.
 */
static dispatch_queue_t g_queue;                /* lifecycle (build/teardown), serial */
static dispatch_queue_t g_listen_queue;         /* HAL property listener, serial */
static AudioObjectID g_tap = kAudioObjectUnknown;         /* on g_queue */
static AudioObjectID g_aggregate = kAudioObjectUnknown;   /* on g_queue */
static AudioDeviceIOProcID g_proc;                        /* on g_queue */
static _Atomic int g_state = WAVE_CAPTURE_STOPPED;        /* written on g_queue (and reset to
                                                              STOPPED by wave_capture_start on main,
                                                              before it queues a rebuild), read anywhere */
static _Atomic int g_wanted;                    /* written on main, read on g_queue */
static _Atomic unsigned g_generation;           /* debounce token */
static AudioObjectPropertyListenerBlock g_listener;       /* main thread */
/* Audio callbacks so far: bumped at the top of the IOProc (relaxed, no lock). */
static _Atomic uint64_t g_io_count;
/* Bumped on g_queue by every rebuild once the old producer has stopped; the main
 * thread (the rings' only consumer) then discards what is queued. */
static _Atomic unsigned g_reset_epoch;
static unsigned g_seen_epoch;                   /* main thread */

/* The ring lives for the process: the IOProc is its only producer (one at a
 * time: teardown's synchronous AudioDeviceStop ends the old one before the next
 * build), the main thread its only consumer. Never re-initialised after setup;
 * each rebuild makes the consumer skip whatever is queued (g_reset_epoch). */
static WaveRing g_ring;
/* Same process-lifetime, never-reinitialised as g_ring above. */
static WaveSampleRing g_sample_ring;
/* Touched only by the IOProc, and by build() before the device starts. */
static WaveReducer g_reducer;
/* Written on g_queue by build() (0 when unknown/not built yet), read on the main thread
 * by wave_capture_sample_rate() (e.g. once per visualizer tick): different threads, hence atomic. */
static _Atomic double g_sample_rate;
static WaveBin g_scratch[kScratchBins];
/* Mono-mixes into a small file-scope static scratch buffer (not on the audio thread's stack).
 * kSampleScratch matches the largest observed buffer size, but a buffer larger than that is not
 * truncated: it is processed in kSampleScratch-sized chunks through the same fixed-size scratch
 * buffer, so every frame reaches the sample ring regardless of callback buffer size — the
 * reducer/bin path above is unaffected either way. */
enum { kSampleScratch = 2048 };
static float g_sample_scratch[kSampleScratch];

static const AudioObjectPropertyAddress kDefaultOutput = {
    kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain
};

/* Diagnostics only (state changes, never per callback); no user data. */
static os_log_t wave_log(void)
{
    static os_log_t log;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSString *subsystem = NSBundle.mainBundle.bundleIdentifier ?: @"wave";
        log = os_log_create(subsystem.UTF8String, "wave.capture");
    });
    return log;
}

static dispatch_queue_t queue(void)
{
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        wave_ring_init(&g_ring);
        wave_sample_ring_init(&g_sample_ring);
        g_queue = dispatch_queue_create("com.tmt.utilities.wave.capture", DISPATCH_QUEUE_SERIAL);
        g_listen_queue = dispatch_queue_create("com.tmt.utilities.wave.listen", DISPATCH_QUEUE_SERIAL);
    });
    return g_queue;
}

static AudioObjectID default_output(void)
{
    AudioObjectID dev = kAudioObjectUnknown;
    UInt32 size = sizeof dev;
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &kDefaultOutput, 0, NULL, &size, &dev) != noErr)
        return kAudioObjectUnknown;
    return dev;
}

int wave_capture_output_name(char *buf, size_t cap)
{
    if (!buf || !cap)
        return -1;
    buf[0] = '\0';
    AudioObjectID dev = default_output();
    AudioObjectPropertyAddress a = { kAudioObjectPropertyName, kAudioObjectPropertyScopeGlobal,
                                     kAudioObjectPropertyElementMain };
    CFStringRef name = NULL;
    UInt32 size = sizeof name;
    if (dev == kAudioObjectUnknown || AudioObjectGetPropertyData(dev, &a, 0, NULL, &size, &name) != noErr || !name)
        return -1;
    Boolean ok = CFStringGetCString(name, buf, (CFIndex)cap, kCFStringEncodingUTF8);
    if (!ok) {
        /* Too long for buf: keep a truncated copy on a character boundary. */
        NSString *s = (__bridge NSString *)name;
        NSUInteger used = 0;
        [s getBytes:buf maxLength:cap - 1 usedLength:&used encoding:NSUTF8StringEncoding
            options:0 range:NSMakeRange(0, s.length) remainingRange:NULL];
        buf[used] = '\0';
    }
    CFRelease(name);
    return 0;
}

static NSString *device_uid(AudioObjectID dev)
{
    AudioObjectPropertyAddress a = { kAudioDevicePropertyDeviceUID, kAudioObjectPropertyScopeGlobal,
                                     kAudioObjectPropertyElementMain };
    CFStringRef uid = NULL;
    UInt32 size = sizeof uid;
    if (dev == kAudioObjectUnknown || AudioObjectGetPropertyData(dev, &a, 0, NULL, &size, &uid) != noErr || !uid)
        return nil;
    return (__bridge_transfer NSString *)uid;
}

static NSDictionary *aggregate_desc(NSString *tapUID, NSString *outputUID);
static void stop_aggregate(void);
static int start_aggregate(NSDictionary *dict, unsigned channels);

/* On g_queue. Order matters: stop → destroy IOProc → aggregate → tap. */
static void teardown(void)
{
    stop_aggregate();
    if (g_tap != kAudioObjectUnknown) {
        if (@available(macOS 14.2, *))
            AudioHardwareDestroyProcessTap(g_tap);
        g_tap = kAudioObjectUnknown;
    }
    g_sample_rate = 0.0;
}

/* On g_queue. 0 ok. */
static int build(void) API_AVAILABLE(macos(14.2))
{
    CATapDescription *desc = [[CATapDescription alloc] initStereoGlobalTapButExcludeProcesses:@[]];
    desc.privateTap = YES;
    desc.muteBehavior = CATapUnmuted;   /* default would silence the speakers */
    desc.name = @"TMT Wave";
    OSStatus err = AudioHardwareCreateProcessTap(desc, &g_tap);
    if (err != noErr) {
        os_log_error(wave_log(), "create process tap failed: %d", (int)err);
        g_tap = kAudioObjectUnknown;
        return -1;
    }

    AudioObjectPropertyAddress fmtAddr = { kAudioTapPropertyFormat, kAudioObjectPropertyScopeGlobal,
                                           kAudioObjectPropertyElementMain };
    AudioStreamBasicDescription fmt = { 0 };
    UInt32 size = sizeof fmt;
    if (AudioObjectGetPropertyData(g_tap, &fmtAddr, 0, NULL, &size, &fmt) != noErr
        || fmt.mFormatID != kAudioFormatLinearPCM || !(fmt.mFormatFlags & kAudioFormatFlagIsFloat)
        || fmt.mBitsPerChannel != 32 || fmt.mChannelsPerFrame < 1) {
        os_log_error(wave_log(), "unsupported tap format");
        return -1;
    }
    const BOOL interleaved = !(fmt.mFormatFlags & kAudioFormatFlagIsNonInterleaved);
    const unsigned channels = interleaved ? fmt.mChannelsPerFrame : 1;

    /* Tap-only first: with the output device as main sub-device the IOProc is
     * paced by that device, so a Bluetooth output (~170 ms) makes the visuals
     * trail the pre-device mix that Rec records. Fall back to the output-clocked
     * aggregate if the system refuses a tap-only one. */
    NSString *tapUID = desc.UUID.UUIDString;
    if (start_aggregate(aggregate_desc(tapUID, nil), channels) != 0) {
        stop_aggregate();
        NSString *outputUID = device_uid(default_output());
        if (!outputUID || start_aggregate(aggregate_desc(tapUID, outputUID), channels) != 0)
            return -1;
        os_log(wave_log(), "capture running (output-clocked aggregate)");
    } else {
        os_log(wave_log(), "capture running (tap-only aggregate)");
    }
    return 0;
}

/* On g_queue. outputUID nil builds a tap-only aggregate. */
static NSDictionary *aggregate_desc(NSString *tapUID, NSString *outputUID)
{
    NSMutableDictionary *dict = [@{
        @kAudioAggregateDeviceNameKey: @"TMT Wave",
        @kAudioAggregateDeviceUIDKey: NSUUID.UUID.UUIDString,
        @kAudioAggregateDeviceIsPrivateKey: @YES,
        @kAudioAggregateDeviceTapAutoStartKey: @YES,
        @kAudioAggregateDeviceTapListKey: @[ @{
            @kAudioSubTapUIDKey: tapUID,
            @kAudioSubTapDriftCompensationKey: @YES,
        } ],
    } mutableCopy];
    if (outputUID) {
        dict[@kAudioAggregateDeviceMainSubDeviceKey] = outputUID;
        dict[@kAudioAggregateDeviceSubDeviceListKey] = @[ @{ @kAudioSubDeviceUIDKey: outputUID } ];
    }
    return dict;
}

/* On g_queue. Stops and destroys the aggregate (not the tap). */
static void stop_aggregate(void)
{
    if (g_aggregate == kAudioObjectUnknown)
        return;
    if (g_proc) {
        AudioDeviceStop(g_aggregate, g_proc);
        AudioDeviceDestroyIOProcID(g_aggregate, g_proc);
        g_proc = NULL;
    }
    AudioHardwareDestroyAggregateDevice(g_aggregate);
    g_aggregate = kAudioObjectUnknown;
}

/* On g_queue. 0 ok. */
static int start_aggregate(NSDictionary *dict, unsigned channels)
{
    OSStatus created = AudioHardwareCreateAggregateDevice((__bridge CFDictionaryRef)dict, &g_aggregate);
    if (created != noErr) {
        os_log_error(wave_log(), "create aggregate failed: %d", (int)created);
        g_aggregate = kAudioObjectUnknown;
        return -1;
    }

    AudioObjectPropertyAddress bufAddr = { kAudioDevicePropertyBufferFrameSize, kAudioObjectPropertyScopeGlobal,
                                           kAudioObjectPropertyElementMain };
    UInt32 frames = kBufferFrames;
    AudioObjectSetPropertyData(g_aggregate, &bufAddr, 0, NULL, sizeof frames, &frames);   /* best effort */

    AudioObjectPropertyAddress rateAddr = { kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal,
                                            kAudioObjectPropertyElementMain };
    Float64 rate = 0.0;
    UInt32 rateSize = sizeof rate;
    if (AudioObjectGetPropertyData(g_aggregate, &rateAddr, 0, NULL, &rateSize, &rate) != noErr)
        rate = 0.0;   /* the core falls back to 48000 */
    /* Known v1 limitation: this is read once, at build() time. If the user
     * changes the nominal sample rate on the same physical output device
     * afterward (e.g. in Audio MIDI Setup) while capture keeps running, the
     * crossover coefficients set below go stale until the device is unplugged and
     * replugged, or the default output changes and the kDefaultOutput
     * listener below triggers a rebuild. Not worth a dedicated listener on
     * kAudioDevicePropertyNominalSampleRate for our own aggregate: it would
     * need its own add/remove wired into start_aggregate()/stop_aggregate() (aggregate
     * lifetime, not process lifetime, unlike g_listener) for a rare, user-
     * initiated edge case. */
    wave_reducer_init(&g_reducer, kHopFrames, rate);
    g_sample_rate = rate;
    OSStatus err = AudioDeviceCreateIOProcIDWithBlock(&g_proc, g_aggregate, NULL,
        ^(const AudioTimeStamp *now, const AudioBufferList *input, const AudioTimeStamp *inputTime,
          AudioBufferList *output, const AudioTimeStamp *outputTime) {
            (void)now; (void)inputTime; (void)output; (void)outputTime;
            atomic_fetch_add_explicit(&g_io_count, 1, memory_order_relaxed);
            if (!input || input->mNumberBuffers < 1)
                return;
            /* Only the first buffer (left channel, for a non-interleaved format) is
             * reduced; a second buffer, if any, is ignored. Accepted for v1: the
             * global stereo tap is interleaved in practice (research). */
            const AudioBuffer *b = &input->mBuffers[0];
            if (!b->mData)
                return;
            size_t count = b->mDataByteSize / (sizeof(float) * channels);
            size_t bins = wave_reducer_push(&g_reducer, (const float *)b->mData, count, channels,
                                            g_scratch, kScratchBins);
            wave_ring_push(&g_ring, g_scratch, bins);
            /* Mirrors the same downmix into the raw-sample ring for the spectrum
             * visualizer; never affects the reducer/bin path above.
             * Duplicated rather than extending wave_reducer_push so the reducer's
             * tested contract and hot path stay unchanged. */
            const float *src = (const float *)b->mData;
            for (size_t off = 0; off < count; off += kSampleScratch) {
                size_t n = count - off < kSampleScratch ? count - off : kSampleScratch;
                for (size_t f = 0; f < n; f++) {
                    float v = 0.0f;
                    for (unsigned c = 0; c < channels; c++)
                        v += src[(off + f) * channels + c];
                    v /= (float)channels;
                    if (!isfinite(v))
                        v = 0.0f;
                    g_sample_scratch[f] = v;
                }
                wave_sample_ring_push(&g_sample_ring, g_sample_scratch, n);
            }
        });
    if (err != noErr) {
        os_log_error(wave_log(), "create IOProc failed: %d", (int)err);
        g_proc = NULL;
        return -1;
    }
    /* First start of a tapped device is where macOS asks for audio capture permission. */
    OSStatus started = AudioDeviceStart(g_aggregate, g_proc);
    if (started != noErr) {
        os_log_error(wave_log(), "device start failed: %d", (int)started);
        return -1;
    }
    os_log(wave_log(), "device started, sample rate %.0f", rate);
    return 0;
}

/* On g_queue. */
static void rebuild(void)
{
    teardown();
    /* The old producer is stopped (AudioDeviceStop above): the reader may now drop
     * whatever it left in the rings, so every rebuild starts from clean data. */
    atomic_fetch_add(&g_reset_epoch, 1);
    if (!g_wanted) {
        g_state = WAVE_CAPTURE_STOPPED;
        return;
    }
    if (@available(macOS 14.2, *)) {
        if (build() == 0) {
            g_state = WAVE_CAPTURE_RUNNING;
            return;
        }
        teardown();
    }
    os_log_error(wave_log(), "capture build failed");
    g_state = WAVE_CAPTURE_FAILED;
}

/* Main thread. */
static void add_listener(void)
{
    if (g_listener)
        return;
    g_listener = ^(UInt32 count, const AudioObjectPropertyAddress *addresses) {
        (void)count; (void)addresses;
        /* On g_listen_queue. Bursts collapse into one rebuild on g_queue. */
        unsigned generation = ++g_generation;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 250 * NSEC_PER_MSEC), g_queue, ^{
            if (generation == g_generation && g_wanted) {
                os_log(wave_log(), "default output changed: rebuild");
                rebuild();
            }
        });
    };
    AudioObjectAddPropertyListenerBlock(kAudioObjectSystemObject, &kDefaultOutput, g_listen_queue, g_listener);
}

/* Main thread; g_listen_queue is never the caller, so the HAL can drain it. */
static void remove_listener(void)
{
    if (!g_listener)
        return;
    AudioObjectRemovePropertyListenerBlock(kAudioObjectSystemObject, &kDefaultOutput, g_listen_queue, g_listener);
    g_listener = nil;
    g_generation++;   /* cancels a pending debounced rebuild; a later wave_capture_start
                       * queues its own rebuild independently, so nothing is lost */
}

int wave_capture_supported(void)
{
    if (@available(macOS 14.2, *))
        return 1;
    return 0;
}

int wave_capture_start(void)
{
    if (!wave_capture_supported())
        return -1;
    dispatch_queue_t q = queue();
    if (g_wanted)
        return 0;
    g_wanted = 1;
    g_state = WAVE_CAPTURE_STOPPED;   /* drop a stale FAILED until this start finishes */
    add_listener();
    /* Asynchronous: the first start may block in the permission prompt.
     * Callers watch wave_capture_state() for RUNNING / FAILED. */
    dispatch_async(q, ^{ rebuild(); });
    return 0;
}

void wave_capture_stop(void)
{
    if (!g_queue || !g_wanted)
        return;
    g_wanted = 0;
    remove_listener();
    dispatch_async(g_queue, ^{ rebuild(); });   /* g_wanted == 0: teardown → STOPPED */
}

void wave_capture_restart(void)
{
    if (!g_queue || !g_wanted)
        return;
    g_generation++;   /* a pending debounced listener rebuild would tear the fresh build down */
    os_log(wave_log(), "restart: io %llu, ring head %zu tail %zu dropped %lu, samples dropped %lu",
           (unsigned long long)g_io_count, wave_ring_head(&g_ring), wave_ring_tail(&g_ring),
           wave_ring_dropped(&g_ring), wave_sample_ring_dropped(&g_sample_ring));
    dispatch_async(g_queue, ^{
        g_state = WAVE_CAPTURE_STOPPED;
        rebuild();   /* teardown, drop queued data, build again if still wanted */
    });
}

uint64_t wave_capture_io_count(void)
{
    return atomic_load_explicit(&g_io_count, memory_order_relaxed);
}

/* Main thread (the rings' consumer): after a restart, skip what the old
 * producer left behind, also repairing indices that went out of range. */
static int skip_after_reset(void)
{
    unsigned epoch = atomic_load(&g_reset_epoch);
    if (epoch == g_seen_epoch)
        return 0;
    g_seen_epoch = epoch;
    wave_ring_skip(&g_ring);
    wave_sample_ring_skip(&g_sample_ring);
    return 1;
}

WaveCaptureState wave_capture_state(void)
{
    if (!wave_capture_supported())
        return WAVE_CAPTURE_UNSUPPORTED;
    return (WaveCaptureState)g_state;
}

size_t wave_capture_read(WaveBin *out, size_t cap)
{
    if (!g_queue || skip_after_reset())
        return 0;
    return wave_ring_pop(&g_ring, out, cap);   /* lock-free */
}

size_t wave_capture_read_samples(float *out, size_t cap)
{
    if (!g_queue || skip_after_reset())
        return 0;
    return wave_sample_ring_pop(&g_sample_ring, out, cap);   /* lock-free */
}

double wave_capture_sample_rate(void)
{
    return g_sample_rate;   /* atomic read; 0 if not built yet or unknown */
}

/* Main thread; the caller throttles calls to about once every 2 s, on the
 * silence path only. When build() falls back to the output-clocked aggregate
 * (default output as main sub-device), that device's
 * kAudioDevicePropertyDeviceIsRunningSomewhere stays true for as long as
 * capture runs, so checking the default output device directly cannot tell
 * "nothing is playing" from "we are the only thing running". Instead, enumerate every
 * process object known to the HAL and ask each one directly whether it is
 * producing output, ignoring this process itself. */
int wave_capture_output_running(void)
{
    if (@available(macOS 14.2, *)) {
        enum { kMaxProcesses = 256 };
        AudioObjectID processes[kMaxProcesses];
        AudioObjectPropertyAddress listAddr = { kAudioHardwarePropertyProcessObjectList,
                                                 kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
        UInt32 size = sizeof processes;
        if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &listAddr, 0, NULL, &size, processes) != noErr)
            return 0;
        size_t count = size / sizeof(AudioObjectID);
        if (count > kMaxProcesses)
            count = kMaxProcesses;

        const pid_t self = getpid();
        AudioObjectPropertyAddress pidAddr = { kAudioProcessPropertyPID, kAudioObjectPropertyScopeGlobal,
                                               kAudioObjectPropertyElementMain };
        AudioObjectPropertyAddress runAddr = { kAudioProcessPropertyIsRunningOutput,
                                               kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
        for (size_t i = 0; i < count; i++) {
            pid_t pid = 0;
            UInt32 pidSize = sizeof pid;
            if (AudioObjectGetPropertyData(processes[i], &pidAddr, 0, NULL, &pidSize, &pid) != noErr || pid == self)
                continue;
            UInt32 running = 0;
            UInt32 runSize = sizeof running;
            if (AudioObjectGetPropertyData(processes[i], &runAddr, 0, NULL, &runSize, &running) == noErr
                && running != 0)
                return 1;
        }
    }
    return 0;
}
