// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Thu Tran (TMT Electronic)
#import "WaveVisualizerView.h"

#import <simd/simd.h>

#include <math.h>
#include <string.h>

#include "wave_beat.h"
#include "wave_capture.h"
#include "wave_color_effects.h"
#include "wave_fft.h"
#include "wave_level.h"
#include "wave_particles.h"

/* Rows of terrain history kept on screen at once; oldest rows scroll away into the distance.
 * An enum (not `static const unsigned`) so it is a true compile-time integer constant usable
 * as an array bound. */
enum { kTerrainRows = 96 };
/* Radians of camera orbit phase advanced per tick ("slow auto-orbit"; ~0.05 degrees/tick). */
static const float kCameraStepRadians = 0.05f * (float)M_PI / 180.0f;
static const float kTwoPi = 2.0f * (float)M_PI;
/* The orbit angle itself is bounded to a gentle side-to-side sway (+/- this amount) instead
 * of sweeping the full circle: at radius 3.5 a full orbit swings past the terrain's edge, so
 * the strip reads as centered part of the time and jammed against one side of the frame the
 * rest. A bounded sway keeps it balanced left/right at every phase. */
static const float kCameraOrbitAmplitudeRadians = 18.0f * (float)M_PI / 180.0f;
/* Idle look: with no sound the terrain becomes a faint grid that breathes slowly. */
static const float kQuietDb = -55.0f;            /* RMS at or below this counts as silence */
static const float kQuietHoldMs = 600.0f;        /* silence this long before the idle look fades in */
static const float kIdleFadeInPerMs = 1.0f / 800.0f;
static const float kIdleFadeOutPerMs = 1.0f / 250.0f;
static const float kBreathHz = 0.2f;
static const float kBreathBase = 0.04f, kBreathDepth = 0.03f;
/* Synthetic silent windows per tick while capture delivers nothing (drop the rest after a stall). */
enum { kMaxIdleWindowsPerTick = 4 };
static const float kZeroWindow[WAVE_FFT_SIZE];

typedef struct {
    simd_float3 position;
    simd_float4 color;
} TerrainVertex;

/* Each sparkle is a glowing diamond: 4 triangles fanning from a bright centre to dark tips. */
enum { kVertsPerParticle = 12 };

static const char *kShaderSource =
    "#include <metal_stdlib>\n"
    "using namespace metal;\n"
    "\n"
    "struct VertexIn { float3 position [[attribute(0)]]; float4 color [[attribute(1)]]; };\n"
    "struct VertexOut { float4 position [[position]]; float4 color; };\n"
    "\n"
    "vertex VertexOut wave_terrain_vertex(uint vid [[vertex_id]],\n"
    "                                     constant VertexIn *verts [[buffer(0)]],\n"
    "                                     constant float4x4 &mvp [[buffer(1)]]) {\n"
    "    VertexOut out;\n"
    "    out.position = mvp * float4(verts[vid].position, 1.0);\n"
    "    out.color = verts[vid].color;\n"
    "    return out;\n"
    "}\n"
    "\n"
    "fragment float4 wave_terrain_fragment(VertexOut in [[stage_in]]) {\n"
    "    // Additive over-bright emissive glow instead of a separate blur pass (see spec's bloom decision).\n"
    "    return float4(in.color.rgb * in.color.a, 1.0);\n"
    "}\n";

static simd_float4 wave_terrain_color(const WaveColorDrift *drift, float level, float bandFrac)
{
    WaveColor c = wave_color_drift_compute(drift, level, bandFrac);
    return simd_make_float4(c.r, c.g, c.b, c.a);
}

static simd_float4x4 wave_perspective(float fovyRadians, float aspect, float nearZ, float farZ)
{
    float y = 1.0f / tanf(fovyRadians * 0.5f);
    float x = y / aspect;
    float z = farZ / (nearZ - farZ);
    simd_float4x4 m = {{
        { x, 0, 0, 0 },
        { 0, y, 0, 0 },
        { 0, 0, z, -1 },
        { 0, 0, z * nearZ, 0 },
    }};
    return m;
}

static simd_float4x4 wave_look_at(simd_float3 eye, simd_float3 center, simd_float3 up)
{
    simd_float3 z = simd_normalize(eye - center);
    simd_float3 x = simd_normalize(simd_cross(up, z));
    simd_float3 y = simd_cross(z, x);
    simd_float4x4 m = {{
        { x.x, y.x, z.x, 0 },
        { x.y, y.y, z.y, 0 },
        { x.z, y.z, z.z, 0 },
        { -simd_dot(x, eye), -simd_dot(y, eye), -simd_dot(z, eye), 1 },
    }};
    return m;
}

@implementation WaveVisualizerView {
    id<MTLCommandQueue> _queue;
    id<MTLRenderPipelineState> _pipeline;
    id<MTLBuffer> _vertexBuffer;
    BOOL _drawingEnabled;

    TerrainVertex _rows[kTerrainRows][WAVE_SPECTRUM_BANDS];
    unsigned _writeRow;      /* index of the next row to overwrite (oldest) */
    unsigned _rowCount;      /* rows filled so far, saturating at kTerrainRows */
    float _cameraAngle;
    /* Starting effect re-rolled in -prepareForShow so each opening can look different; then the
     * hue drifts with the music and strong beats crossfade to another effect. */
    WaveColorDrift _drift;
    WaveBeat _beat;
    WaveParticles _particles;   /* "magic" sparkles thrown up by loud bands / beats */
    float _pendingBurst;        /* strongest onset since the last row, fed to the next emit */

    WaveSpectrum _spectrum;
    float _sampleCarry[WAVE_FFT_SIZE];
    size_t _sampleCarryCount;
    unsigned _pendingElapsedMs;   /* elapsed time not yet applied to any completed FFT window */
    WaveLevel _level;             /* HUD peak hold / RMS / clip */
    float _idleMs;                /* no-sample time not yet turned into synthetic silent windows */
    float _quietMs;               /* how long RMS has stayed at or below kQuietDb */
    float _idleMix;               /* 0 = live terrain, 1 = full idle breathing grid */
    double _clockMs;              /* breathing time source, advanced every tick */
    BOOL _prefilling;             /* baking idle rows in -prepareForShow: no sparkles */
}

- (instancetype)initWithFrame:(NSRect)frameRect device:(id<MTLDevice>)device
{
    if (!device)
        device = MTLCreateSystemDefaultDevice();
    if ((self = [super initWithFrame:frameRect device:device])) {
        self.colorPixelFormat = MTLPixelFormatBGRA8Unorm;
        self.clearColor = MTLClearColorMake(0, 0, 0, 1);
        self.paused = YES;            /* driven explicitly by -tickWithElapsedMs:, not a display link */
        self.enableSetNeedsDisplay = YES;
        self.depthStencilPixelFormat = MTLPixelFormatDepth32Float;

        wave_fft_init();
        wave_spectrum_init(&_spectrum);
        _sampleCarryCount = 0;
        _rowCount = 0;
        _writeRow = 0;
        _cameraAngle = 0.0f;

        [self buildPipeline];
    }
    return self;
}

- (void)buildPipeline
{
    NSError *error = nil;
    NSString *source = [NSString stringWithUTF8String:kShaderSource];
    id<MTLLibrary> library = [self.device newLibraryWithSource:source options:nil error:&error];
    if (!library) {
        NSLog(@"WaveVisualizerView: shader compile failed, disabling drawing: %@", error);
        _drawingEnabled = NO;
        return;
    }

    MTLRenderPipelineDescriptor *desc = [MTLRenderPipelineDescriptor new];
    desc.vertexFunction = [library newFunctionWithName:@"wave_terrain_vertex"];
    desc.fragmentFunction = [library newFunctionWithName:@"wave_terrain_fragment"];
    desc.colorAttachments[0].pixelFormat = self.colorPixelFormat;
    desc.colorAttachments[0].blendingEnabled = YES;
    desc.colorAttachments[0].rgbBlendOperation = MTLBlendOperationAdd;
    desc.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorOne;
    desc.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOne;
    desc.depthAttachmentPixelFormat = self.depthStencilPixelFormat;

    _pipeline = [self.device newRenderPipelineStateWithDescriptor:desc error:&error];
    if (!_pipeline) {
        NSLog(@"WaveVisualizerView: pipeline creation failed, disabling drawing: %@", error);
        _drawingEnabled = NO;
        return;
    }

    _queue = [self.device newCommandQueue];
    /* Worst case: kTerrainRows rows x WAVE_SPECTRUM_BANDS bands, each rendered as a small
     * triangle strip; generous fixed capacity, rebuilt fully every frame (small, not a hot path). */
    NSUInteger capacity = ((NSUInteger)kTerrainRows * WAVE_SPECTRUM_BANDS * 6
                           + (NSUInteger)WAVE_PARTICLES_MAX * kVertsPerParticle) * sizeof(TerrainVertex);
    _vertexBuffer = [self.device newBufferWithLength:capacity options:MTLResourceStorageModeShared];
    _drawingEnabled = (_queue != nil && _vertexBuffer != nil);
}

#pragma mark - Tick

- (void)prepareForShow
{
    float discard[WAVE_FFT_SIZE];
    size_t n;
    do {
        n = wave_capture_read_samples(discard, WAVE_FFT_SIZE);
    } while (n > 0);

    _sampleCarryCount = 0;
    _pendingElapsedMs = 0;
    wave_spectrum_init(&_spectrum);
    _rowCount = 0;
    wave_color_drift_init(&_drift, wave_color_effect_random());
    wave_beat_init(&_beat);
    wave_particles_init(&_particles, (unsigned)arc4random());
    _pendingBurst = 0.0f;
    _writeRow = 0;
    /* Random point of the sin-based sway: a different position and direction on every
     * opening, always inside the +/-18 degree range that keeps the terrain framed. */
    _cameraAngle = (float)arc4random_uniform(3600) / 3600.0f * kTwoPi;

    /* Open straight into the idle grid (never a blank frame); live audio fades it out. */
    wave_level_init(&_level);
    _idleMs = 0.0f;
    _quietMs = kQuietHoldMs;
    _idleMix = 1.0f;
    _clockMs = 0.0;
    float windowMs = [self windowMs];
    _prefilling = YES;
    for (unsigned r = 0; r < kTerrainRows; r++) {
        _clockMs += windowMs;
        [self pushRow];
    }
    _prefilling = NO;
}

/// Audio time covered by one FFT window (same sample-rate fallback as the FFT).
- (float)windowMs
{
    double sampleRate = wave_capture_sample_rate();
    double rate = (sampleRate >= 16000.0 && sampleRate <= 384000.0) ? sampleRate : 48000.0;
    return (float)(WAVE_FFT_SIZE * 1000.0 / rate);
}

/// One FFT window, real or synthetic silence: level, spectrum, beat, colour, then a new row.
- (void)processWindow:(const float *)window sampleRate:(double)sampleRate
            elapsedMs:(unsigned)elapsedMs windowMs:(float)windowMs
{
    wave_level_push(&_level, window, WAVE_FFT_SIZE);
    wave_spectrum_tick(&_spectrum, window, sampleRate, elapsedMs);
    _pendingElapsedMs = 0;
    int onset = wave_beat_push(&_beat, _spectrum.envelope, windowMs);
    if (onset && wave_beat_strength(&_beat) > _pendingBurst)
        _pendingBurst = wave_beat_strength(&_beat);
    wave_color_drift_step(&_drift, windowMs, wave_beat_energy(&_beat), onset,
                          wave_beat_strength(&_beat));
    [self pushRow];
}

- (void)tickWithElapsedMs:(unsigned)elapsedMs
{
    if (!_drawingEnabled)
        return;

    /* Drain raw samples into the carry-over buffer until there's exactly one full
     * WAVE_FFT_SIZE window, mirroring how WaveController accumulates bins across ticks.
     * Loop the drain: a 40ms tick at typical sample rates produces more raw samples than
     * one WAVE_FFT_SIZE read call returns, so a single read would fall behind. */
    /* Only the first FFT window completed in this tick gets elapsed time (accumulated across
     * every tick since the last completed window, so a tick that completes no window never
     * silently drops its elapsed time); any further window completed within the same tick
     * passes 0 so wave_spectrum_tick's decay term is skipped for it (otherwise the envelope
     * would decay towards silence more than once per real tick). */
    _pendingElapsedMs += elapsedMs;
    _clockMs += elapsedMs;
    unsigned windowElapsedMs = _pendingElapsedMs;
    double sampleRate = wave_capture_sample_rate();   /* 0 if unknown; wave_spectrum_tick falls back to 48000 */
    float windowMs = [self windowMs];   /* audio time of one window, for the beat/colour clocks */
    BOOL receivedSamples = NO;

    float drained[WAVE_FFT_SIZE];
    for (;;) {
        size_t n = wave_capture_read_samples(drained, WAVE_FFT_SIZE);
        if (n == 0)
            break;
        receivedSamples = YES;
        size_t offset = 0;
        while (n > 0) {
            size_t need = WAVE_FFT_SIZE - _sampleCarryCount;
            size_t take = n < need ? n : need;
            memcpy(_sampleCarry + _sampleCarryCount, drained + offset, take * sizeof(float));
            _sampleCarryCount += take;
            offset += take;
            n -= take;

            if (_sampleCarryCount == WAVE_FFT_SIZE) {
                _sampleCarryCount = 0;
                [self processWindow:_sampleCarry sampleRate:sampleRate
                          elapsedMs:windowElapsedMs windowMs:windowMs];
                windowElapsedMs = 0;
            }
        }
    }
    if (receivedSamples) {
        _idleMs = 0.0f;
    } else {
        /* Capture delivered nothing (idle tap): feed silent windows on the audio-window clock
         * so a stopped tap looks exactly like a tap delivering silence (terrain, level, BPM
         * expiry and colours all advance the same way). Stale pre-pause samples are dropped. */
        _idleMs += (float)elapsedMs;
        _pendingElapsedMs = 0;
        unsigned emitted = 0;
        while (_idleMs >= windowMs && emitted < kMaxIdleWindowsPerTick) {
            _sampleCarryCount = 0;
            [self processWindow:kZeroWindow sampleRate:sampleRate
                      elapsedMs:(unsigned)windowMs windowMs:windowMs];
            _idleMs -= windowMs;
            emitted++;
        }
        if (_idleMs >= windowMs)
            _idleMs = 0.0f;   /* after a stall, drop the backlog instead of catching up */
    }

    wave_level_tick(&_level, (float)elapsedMs);
    if (wave_level_rms_db(&_level) <= kQuietDb)
        _quietMs += (float)elapsedMs;
    else
        _quietMs = 0.0f;
    if (_quietMs > kQuietHoldMs)
        _idleMix = fminf(1.0f, _idleMix + kIdleFadeInPerMs * (float)elapsedMs);
    else
        _idleMix = fmaxf(0.0f, _idleMix - kIdleFadeOutPerMs * (float)elapsedMs);

    wave_particles_step(&_particles, (float)elapsedMs);

    _cameraAngle += kCameraStepRadians;
    if (_cameraAngle >= kTwoPi)
        _cameraAngle -= kTwoPi;

    [self setNeedsDisplay:YES];
}

- (void)pushRow
{
    unsigned char heights[WAVE_SPECTRUM_BANDS];
    float levels[WAVE_SPECTRUM_BANDS];
    WaveColor sparkColors[WAVE_SPECTRUM_BANDS];
    wave_spectrum_heights(&_spectrum, 100, heights);

    float breathPhase = 2.0f * (float)M_PI * kBreathHz * (float)(_clockMs / 1000.0);
    for (unsigned b = 0; b < WAVE_SPECTRUM_BANDS; b++) {
        float bandFrac = (float)b / (float)(WAVE_SPECTRUM_BANDS - 1);
        float level = heights[b] / 100.0f;
        /* Idle grid: a faint swell rolling across the bands, baked into rows as they scroll. */
        float breath = kBreathBase + kBreathDepth * sinf(breathPhase + bandFrac * (float)M_PI);
        if (_idleMix * breath > level)
            level = _idleMix * breath;
        float x = -1.0f + 2.0f * ((float)b + 0.5f) / (float)WAVE_SPECTRUM_BANDS;
        float y = level * 1.2f;   /* small world-space height range */
        _rows[_writeRow][b].position = simd_make_float3(x, y, 0.0f);   /* z filled in at draw time */
        _rows[_writeRow][b].color = wave_terrain_color(&_drift, level, bandFrac);
        levels[b] = level;
        /* sparkles take the vivid version of the band's current colour */
        sparkColors[b] = wave_color_drift_compute(&_drift, level > 0.85f ? level : 0.85f, bandFrac);
    }

    if (self.sparklesEnabled && !_prefilling)
        wave_particles_emit(&_particles, levels, sparkColors, _pendingBurst);
    _pendingBurst = 0.0f;

    _writeRow = (_writeRow + 1) % kTerrainRows;
    if (_rowCount < kTerrainRows)
        _rowCount++;
}

- (float)holdDb { return wave_level_hold_db(&_level); }
- (float)rmsDb { return wave_level_rms_db(&_level); }
- (BOOL)clipping { return wave_level_clipping(&_level) != 0; }
- (unsigned)bpm { return wave_beat_bpm(&_beat); }
- (unsigned)beatPhase { return wave_beat_phase(&_beat); }
- (BOOL)beatStable { return wave_beat_stable(&_beat) != 0; }

- (void)getAccentRed:(CGFloat *)r green:(CGFloat *)g blue:(CGFloat *)b
{
    WaveColor c = wave_color_drift_compute(&_drift, 1.0f, 0.5f);
    float m = fmaxf(c.r, fmaxf(c.g, c.b));
    float k = m > 1.0f ? 1.0f / m : 1.0f;   /* colours may be over-bright for the additive glow */
    *r = c.r * k;
    *g = c.g * k;
    *b = c.b * k;
}

#pragma mark - Draw

- (void)drawRect:(NSRect)dirtyRect
{
    (void)dirtyRect;
    if (!_drawingEnabled || (_rowCount == 0 && _particles.count == 0))
        return;

    id<CAMetalDrawable> drawable = self.currentDrawable;
    MTLRenderPassDescriptor *pass = self.currentRenderPassDescriptor;
    if (!drawable || !pass)
        return;

    /* Rebuild the full vertex list from the ring's current order every frame: 96x48
     * vertices is small and this runs on the main-thread UI timer, not the audio IOProc. */
    TerrainVertex *verts = (TerrainVertex *)_vertexBuffer.contents;
    NSUInteger vcount = 0;
    for (unsigned age = 0; age + 1 < _rowCount; age++) {
        unsigned newIdx = (_writeRow + kTerrainRows - 1 - age) % kTerrainRows;
        unsigned oldIdx = (_writeRow + kTerrainRows - 1 - age - 1) % kTerrainRows;
        float zNew = -(float)age * 0.3f;
        float zOld = -(float)(age + 1) * 0.3f;
        for (unsigned b = 0; b + 1 < WAVE_SPECTRUM_BANDS; b++) {
            TerrainVertex v00 = _rows[newIdx][b];
            TerrainVertex v01 = _rows[newIdx][b + 1];
            TerrainVertex v10 = _rows[oldIdx][b];
            TerrainVertex v11 = _rows[oldIdx][b + 1];
            v00.position.z = zNew; v01.position.z = zNew;
            v10.position.z = zOld; v11.position.z = zOld;

            verts[vcount++] = v00;
            verts[vcount++] = v10;
            verts[vcount++] = v01;
            verts[vcount++] = v01;
            verts[vcount++] = v10;
            verts[vcount++] = v11;
        }
    }
    /* Sparkles: in world space at the front row, drawn with the same additive pipeline. */
    for (unsigned i = 0; i < _particles.count; i++) {
        const WaveParticle *p = &_particles.p[i];
        float fade = wave_particle_fade(p);
        simd_float4 core = simd_make_float4(p->color.r, p->color.g, p->color.b, 1.6f * fade);
        simd_float4 edge = simd_make_float4(p->color.r, p->color.g, p->color.b, 0.0f);
        simd_float3 c = simd_make_float3(p->x, p->y, p->z);
        simd_float3 tips[4] = {
            c + simd_make_float3(0, p->size * 1.6f, 0),   /* taller than wide: a sparkle, not a dot */
            c + simd_make_float3(p->size, 0, 0),
            c + simd_make_float3(0, -p->size * 1.6f, 0),
            c + simd_make_float3(-p->size, 0, 0),
        };
        for (unsigned t = 0; t < 4; t++) {
            verts[vcount++] = (TerrainVertex){ c, core };
            verts[vcount++] = (TerrainVertex){ tips[t], edge };
            verts[vcount++] = (TerrainVertex){ tips[(t + 1) % 4], edge };
        }
    }
    if (vcount == 0)
        return;

    /* Camera slowly sways side to side around the terrain's center, always looking at it. */
    float radius = 3.5f;
    float orbitAngle = kCameraOrbitAmplitudeRadians * sinf(_cameraAngle);
    simd_float3 center = simd_make_float3(0.0f, 0.3f, -1.5f);
    simd_float3 eye = simd_make_float3(
        center.x + radius * sinf(orbitAngle),
        center.y + 1.4f,
        center.z + radius * cosf(orbitAngle));
    simd_float4x4 view = wave_look_at(eye, center, simd_make_float3(0, 1, 0));
    float aspect = (float)(self.drawableSize.width / MAX(self.drawableSize.height, 1.0));
    simd_float4x4 proj = wave_perspective(60.0f * (float)M_PI / 180.0f, aspect, 0.1f, 50.0f);
    simd_float4x4 mvp = simd_mul(proj, view);

    id<MTLCommandBuffer> cmd = [_queue commandBuffer];
    id<MTLRenderCommandEncoder> encoder = [cmd renderCommandEncoderWithDescriptor:pass];
    [encoder setRenderPipelineState:_pipeline];
    [encoder setVertexBuffer:_vertexBuffer offset:0 atIndex:0];
    [encoder setVertexBytes:&mvp length:sizeof(mvp) atIndex:1];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:vcount];
    [encoder endEncoding];
    [cmd presentDrawable:drawable];
    [cmd commit];
}

@end
