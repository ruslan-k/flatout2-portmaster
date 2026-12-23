#pragma once
// Optimized native VP3 video decoder replacement for FlatOut 2 ARM64 (RK3326 / Cortex-A35).
// Replaces fo2_video_available / fo2_video_close / fo2_video_decode_frame in fo2.aarch64.
// Uses 2-row x 16-pixel ARM64 NEON YUV420p -> BGR24 (4x less chroma work, vst3q_u8 stores)
// and optional frame-time profiling ([FO2 VPROF]).

#include <arm_neon.h>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>

extern "C" {
extern __thread uint32_t g_cpu[];
extern ptrdiff_t g_mem_base;
}

namespace fo2_video_opt {

struct FFmpegApi {
    void* (*find_decoder_by_name)(const char*);
    void* (*alloc_context3)(const void*);
    int (*open2)(void*, const void*, void**);
    void (*free_context)(void**);
    int (*send_packet)(void*, const void*);
    int (*receive_frame)(void*, void*);
    void* (*packet_alloc)(void);
    void (*packet_free)(void**);
    void* (*frame_alloc)(void);
    void (*frame_free)(void**);
    void (*frame_unref)(void*);
    int (*opt_set)(void*, const char*, const char*, int);
    const void* codec;
};

static FFmpegApi g_ff{};
static int g_ffState = 0;  // 0 not tried, 1 loaded, -1 unavailable

static inline uint32_t& guestR32(uint32_t va) {
    return *reinterpret_cast<uint32_t*>(g_mem_base + static_cast<uintptr_t>(va));
}
static inline uint8_t* guestPtr(uint32_t va) {
    return reinterpret_cast<uint8_t*>(g_mem_base + static_cast<uintptr_t>(va));
}

static int videoAvailable() {
    static const char* const pairs[][2] = {
        {"libavcodec.so.61", "libavutil.so.59"},
        {"libavcodec.so.60", "libavutil.so.58"},
        {"libavcodec.so.59", "libavutil.so.57"},
        {"libavcodec.so.58", "libavutil.so.56"},
    };
    if (g_ffState) return g_ffState > 0;
    g_ffState = -1;
    for (size_t i = 0; i < sizeof(pairs) / sizeof(pairs[0]); ++i) {
        void* util = dlopen(pairs[i][1], RTLD_NOW | RTLD_GLOBAL);
        void* lav = util ? dlopen(pairs[i][0], RTLD_NOW | RTLD_GLOBAL) : nullptr;
        if (!lav) continue;
#define LOAD(lib, field, name) do { *(void**)&g_ff.field = dlsym(lib, name); } while (0); if (!g_ff.field) continue
        LOAD(lav, find_decoder_by_name, "avcodec_find_decoder_by_name");
        LOAD(lav, alloc_context3, "avcodec_alloc_context3");
        LOAD(lav, open2, "avcodec_open2");
        LOAD(lav, free_context, "avcodec_free_context");
        LOAD(lav, send_packet, "avcodec_send_packet");
        LOAD(lav, receive_frame, "avcodec_receive_frame");
        LOAD(lav, packet_alloc, "av_packet_alloc");
        LOAD(lav, packet_free, "av_packet_free");
        LOAD(util, frame_alloc, "av_frame_alloc");
        LOAD(util, frame_free, "av_frame_free");
        LOAD(util, frame_unref, "av_frame_unref");
        LOAD(util, opt_set, "av_opt_set");
#undef LOAD
        g_ff.codec = g_ff.find_decoder_by_name("vp3");
        if (!g_ff.codec) continue;
        g_ffState = 1;
        std::fprintf(stderr, "[FO2 VIDEO OPT] native VP3 decoder: %s\n", pairs[i][0]);
        break;
    }
    if (g_ffState < 0) std::fprintf(stderr, "[FO2 VIDEO OPT] no usable FFmpeg: videos stay off\n");
    return g_ffState > 0;
}

struct VideoSlot {
    uint32_t player;
    void* ctx;
    void* frame;
    void* packet;
    int width, height;
};
static VideoSlot g_slots[4]{};

static void syncActiveVideoSize() {
    int w = 0, h = 0;
    for (int i = 0; i < 4; ++i) {
        if (g_slots[i].ctx && g_slots[i].width > 0 && g_slots[i].height > 0) {
            w = g_slots[i].width;
            h = g_slots[i].height;
        }
    }
    d3d9_gles::g_activeVideoWidth.store(w, std::memory_order_relaxed);
    d3d9_gles::g_activeVideoHeight.store(h, std::memory_order_relaxed);
}

static void slotClose(VideoSlot* s) {
    if (s->ctx) g_ff.free_context(&s->ctx);
    if (s->frame) g_ff.frame_free(&s->frame);
    if (s->packet) g_ff.packet_free(&s->packet);
    std::memset(s, 0, sizeof(*s));
    syncActiveVideoSize();
}

static void videoClose(uint32_t player) {
    for (int i = 0; i < 4; ++i) {
        if (g_slots[i].player == player) slotClose(&g_slots[i]);
    }
}

static VideoSlot* slotFor(uint32_t player, int width, int height, uint32_t tag) {
    VideoSlot* s = nullptr;
    for (int i = 0; i < 4 && !s; ++i) if (g_slots[i].player == player) s = &g_slots[i];
    if (s && (s->width != width || s->height != height)) slotClose(s);
    if (s && s->ctx) return s;
    if (!s) for (int i = 0; i < 4 && !s; ++i) if (!g_slots[i].ctx) s = &g_slots[i];
    if (!s) { slotClose(&g_slots[0]); s = &g_slots[0]; }
    char size[32];
    std::snprintf(size, sizeof(size), "%dx%d", width, height);
    s->ctx = g_ff.alloc_context3(g_ff.codec);
    s->frame = g_ff.frame_alloc();
    s->packet = g_ff.packet_alloc();
    if (!s->ctx || !s->frame || !s->packet) goto fail;
    *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(s->ctx) + 28) = tag;
    {
        const char* e = std::getenv("FO2_VIDEO_THREADS");
        int rc = (e && e[0]) ? g_ff.opt_set(s->ctx, "threads", e, 0) : -999;
        const char* f = std::getenv("FO2_VIDEO_FAST");
        int rcFast = (f && f[0] == '1') ? g_ff.opt_set(s->ctx, "skip_loop_filter", "all", 0) : -999;
        std::fprintf(stderr, "[FO2 VIDEO OPT] %dx%d threads=%s(rc=%d) fast=%s(rc=%d)\n",
                     width, height, e ? e : "def", rc, f ? f : "0", rcFast);
    }
    if (g_ff.opt_set(s->ctx, "video_size", size, 0) < 0 || g_ff.open2(s->ctx, g_ff.codec, nullptr) < 0) goto fail;
    s->player = player;
    s->width = width;
    s->height = height;
    syncActiveVideoSize();
    std::fprintf(stderr, "[FO2 VIDEO] %dx%d stream opened (fourcc %08x)\n", width, height, tag);
    return s;
fail:
    std::fprintf(stderr, "[FO2 VIDEO] could not open the %dx%d decoder\n", width, height);
    slotClose(s);
    return nullptr;
}

static inline uint8_t clamp8(int v) {
    return v < 0 ? 0 : (v > 255 ? 255 : static_cast<uint8_t>(v));
}

// 2-row x 16-pixel ARM64 NEON YUV420p -> 24-bit BGR converter.
// Shares chroma loads/unpacks/multiplies across 2x2 pixel blocks (4x fewer chroma ops).
static void yuvToBgrFast(const uint8_t* const* plane, const int* pitch, int w, int h,
                         uint8_t* out, int outPitch, int rows, int fullRange) {
    static int swapRB = -1, flipEnv = -1;
    if (swapRB < 0) {
        const char* e = std::getenv("FO2_VIDEO_RGB");
        swapRB = e && e[0] == '1';
        e = std::getenv("FO2_VIDEO_FLIP");
        flipEnv = e && e[0] == '1';
    }
    const int r = swapRB ? 0 : 2, b = swapRB ? 2 : 0;
    const int ys = fullRange ? 256 : 298, yo = fullRange ? 0 : 16;
    if (h > rows) h = rows;

    const int16x8_t yScale = vdupq_n_s16(fullRange ? 64 : 74);
    const int16x8_t yOffset = vdupq_n_s16(static_cast<int16_t>(yo));
    const int16x8_t mid = vdupq_n_s16(128);

    int y = 0;
    for (; y + 1 < h; y += 2) {
        const int row0 = flipEnv ? y : (rows - 1 - y);
        const int row1 = flipEnv ? (y + 1) : (rows - 2 - y);
        uint8_t* d0 = out + static_cast<size_t>(row0) * outPitch;
        uint8_t* d1 = out + static_cast<size_t>(row1) * outPitch;
        const uint8_t* py0 = plane[0] + static_cast<ptrdiff_t>(y) * pitch[0];
        const uint8_t* py1 = py0 + pitch[0];
        const uint8_t* pu = plane[1] + static_cast<ptrdiff_t>(y >> 1) * pitch[1];
        const uint8_t* pv = plane[2] + static_cast<ptrdiff_t>(y >> 1) * pitch[2];
        int x = 0;
        for (; x + 16 <= w; x += 16, d0 += 48, d1 += 48) {
            const uint8x8_t u8 = vld1_u8(pu + (x >> 1));
            const uint8x8_t v8 = vld1_u8(pv + (x >> 1));

            const int16x8_t uLo = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(vzip1_u8(u8, u8))), mid);
            const int16x8_t vLo = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(vzip1_u8(v8, v8))), mid);
            const int16x8_t uHi = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(vzip2_u8(u8, u8))), mid);
            const int16x8_t vHi = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(vzip2_u8(v8, v8))), mid);

            const int16x8_t crRLo = vmulq_n_s16(vLo, 102);
            const int16x8_t crGLo = vaddq_s16(vmulq_n_s16(uLo, 25), vmulq_n_s16(vLo, 52));
            const int16x8_t crBLo = vmulq_n_s16(uLo, 129);

            const int16x8_t crRHi = vmulq_n_s16(vHi, 102);
            const int16x8_t crGHi = vaddq_s16(vmulq_n_s16(uHi, 25), vmulq_n_s16(vHi, 52));
            const int16x8_t crBHi = vmulq_n_s16(uHi, 129);

            // Row 0 (16 pixels)
            const uint8x16_t y0 = vld1q_u8(py0 + x);
            const int16x8_t l0Lo = vmulq_s16(vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(vget_low_u8(y0))), yOffset), yScale);
            const int16x8_t l0Hi = vmulq_s16(vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(vget_high_u8(y0))), yOffset), yScale);
            uint8x16x3_t p0;
            p0.val[r] = vcombine_u8(vqshrun_n_s16(vqaddq_s16(l0Lo, crRLo), 6), vqshrun_n_s16(vqaddq_s16(l0Hi, crRHi), 6));
            p0.val[1] = vcombine_u8(vqshrun_n_s16(vqsubq_s16(l0Lo, crGLo), 6), vqshrun_n_s16(vqsubq_s16(l0Hi, crGHi), 6));
            p0.val[b] = vcombine_u8(vqshrun_n_s16(vqaddq_s16(l0Lo, crBLo), 6), vqshrun_n_s16(vqaddq_s16(l0Hi, crBHi), 6));
            vst3q_u8(d0, p0);

            // Row 1 (16 pixels)
            const uint8x16_t y1 = vld1q_u8(py1 + x);
            const int16x8_t l1Lo = vmulq_s16(vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(vget_low_u8(y1))), yOffset), yScale);
            const int16x8_t l1Hi = vmulq_s16(vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(vget_high_u8(y1))), yOffset), yScale);
            uint8x16x3_t p1;
            p1.val[r] = vcombine_u8(vqshrun_n_s16(vqaddq_s16(l1Lo, crRLo), 6), vqshrun_n_s16(vqaddq_s16(l1Hi, crRHi), 6));
            p1.val[1] = vcombine_u8(vqshrun_n_s16(vqsubq_s16(l1Lo, crGLo), 6), vqshrun_n_s16(vqsubq_s16(l1Hi, crGHi), 6));
            p1.val[b] = vcombine_u8(vqshrun_n_s16(vqaddq_s16(l1Lo, crBLo), 6), vqshrun_n_s16(vqaddq_s16(l1Hi, crBHi), 6));
            vst3q_u8(d1, p1);
        }
        for (; x < w; ++x, d0 += 3, d1 += 3) {
            const int u = pu[x >> 1] - 128, v = pv[x >> 1] - 128;
            const int c0 = ys * (py0[x] - yo);
            d0[r] = clamp8((c0 + 409 * v + 128) >> 8);
            d0[1] = clamp8((c0 - 100 * u - 208 * v + 128) >> 8);
            d0[b] = clamp8((c0 + 516 * u + 128) >> 8);
            const int c1 = ys * (py1[x] - yo);
            d1[r] = clamp8((c1 + 409 * v + 128) >> 8);
            d1[1] = clamp8((c1 - 100 * u - 208 * v + 128) >> 8);
            d1[b] = clamp8((c1 + 516 * u + 128) >> 8);
        }
    }
    for (; y < h; ++y) {
        const int row = flipEnv ? y : (rows - 1 - y);
        uint8_t* d = out + static_cast<size_t>(row) * outPitch;
        const uint8_t* py = plane[0] + static_cast<ptrdiff_t>(y) * pitch[0];
        const uint8_t* pu = plane[1] + static_cast<ptrdiff_t>(y >> 1) * pitch[1];
        const uint8_t* pv = plane[2] + static_cast<ptrdiff_t>(y >> 1) * pitch[2];
        for (int x = 0; x < w; ++x, d += 3) {
            const int c = ys * (py[x] - yo), u = pu[x >> 1] - 128, v = pv[x >> 1] - 128;
            d[r] = clamp8((c + 409 * v + 128) >> 8);
            d[1] = clamp8((c - 100 * u - 208 * v + 128) >> 8);
            d[b] = clamp8((c + 516 * u + 128) >> 8);
        }
    }
}

static inline void videoPop(uint32_t queue) {
    const uint32_t index = guestR32(queue + 0x78);
    guestR32(queue + 0x74) -= 1;
    guestR32(queue + index * 8 + 0x80) = 0;
    guestR32(queue + 0x78) = (index + 1 >= guestR32(queue + 0x70)) ? 0 : (index + 1);
}

static void videoDecodeFrame() {
    const uint32_t player = g_cpu[0];  // g_eax
    const uint32_t queue = player + 0x5C;
    g_cpu[4] += 4;                     // g_esp += 4
    guestR32(player + 0x2A8) = 1;
    if (static_cast<int32_t>(guestR32(player + 0xD0)) < 1) {
        g_cpu[0] = 0;
        return;
    }
    const uint32_t index = guestR32(queue + 0x78);
    const uint32_t data = guestR32(queue + index * 8 + 0x7C);
    const uint32_t size = guestR32(queue + index * 8 + 0x80);
    if (!size) {
        videoPop(queue);
        g_cpu[0] = 0;
        return;
    }
    if (videoAvailable()) {
        const int width = std::abs(static_cast<int32_t>(guestR32(player + 0xA8)));
        const int height = std::abs(static_cast<int32_t>(guestR32(player + 0xAC)));
        VideoSlot* s = slotFor(player, width, height, guestR32(player + 0xB4));
        if (s) {
            static const bool prof = std::getenv("FO2_VIDEO_PROF") != nullptr;
            static uint64_t s_frames = 0, s_decUs = 0, s_yuvUs = 0;
            const auto t0 = prof ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
            struct PacketHead { void* buf; int64_t pts, dts; uint8_t* data; int size; };
            auto* p = reinterpret_cast<PacketHead*>(s->packet);
            p->data = guestPtr(data);
            p->size = static_cast<int>(size);
            int sent = g_ff.send_packet(s->ctx, s->packet);
            p->data = nullptr;
            p->size = 0;
            int got = (sent >= 0) ? g_ff.receive_frame(s->ctx, s->frame) : -1;
            const auto t1 = prof ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
            if (got >= 0) {
                struct FrameHead { uint8_t* data[8]; int linesize[8]; uint8_t** extended; int width, height, samples, format; };
                auto* f = reinterpret_cast<FrameHead*>(s->frame);
                if (f->format == 0 /* yuv420p */ || f->format == 12 /* yuvj420p */) {
                    const uint32_t out = guestR32(player + 0x2DC);
                    const int w = static_cast<int>(guestR32(player + 0x2B8));
                    const int rows = std::abs(static_cast<int32_t>(guestR32(player + 0x2BC)));
                    const int shown = f->width < w ? f->width : w;
                    yuvToBgrFast(const_cast<const uint8_t* const*>(f->data), f->linesize, shown, f->height,
                                 guestPtr(out), w * 3, rows, f->format == 12);
                }
                g_ff.frame_unref(s->frame);
            }
            if (prof) {
                const auto t2 = std::chrono::steady_clock::now();
                s_decUs += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count());
                s_yuvUs += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(t2 - t1).count());
                if (++s_frames % 120 == 0) {
                    std::printf("[FO2 VPROF] %llu frames (%dx%d): decode=%.2f ms, yuv2bgr=%.2f ms, sum=%.2f ms\n",
                                static_cast<unsigned long long>(s_frames), width, height,
                                s_decUs / 120000.0, s_yuvUs / 120000.0, (s_decUs + s_yuvUs) / 120000.0);
                    std::fflush(stdout);
                    s_decUs = s_yuvUs = 0;
                }
            }
        }
    }
    videoPop(queue);
    g_cpu[0] = 1;
}

// Fast ARM64 NEON replacement for FlatOut 2's lifted cdecl video tile blitter sub_004C8B90:
// void blit_bgr24_to_bgrx32(uint8_t* dst, int dstPitch, const uint8_t* src, int srcPitch, int width, int height)
// Copies 24-bit BGR DIB tiles to 32-bit X8R8G8B8 D3D9 staging surfaces with alpha=0xFF.
static void blitBgr24ToBgrx32() {
    const uint32_t esp = g_cpu[4];
    const uint32_t dstVa = guestR32(esp + 4);
    const int32_t dstPitch = static_cast<int32_t>(guestR32(esp + 8));
    const uint32_t srcVa = guestR32(esp + 12);
    const int32_t srcPitch = static_cast<int32_t>(guestR32(esp + 16));
    const int32_t width = static_cast<int32_t>(guestR32(esp + 20));
    const int32_t height = static_cast<int32_t>(guestR32(esp + 24));
    g_cpu[4] = esp + 4;  // cdecl ret pops return address only

    if (height <= 0 || width <= 0) return;

    uint8_t* dst = guestPtr(dstVa);
    const uint8_t* src = guestPtr(srcVa);
    const uint8x16_t opaque = vdupq_n_u8(0xFF);

    for (int32_t y = 0; y < height; ++y) {
        uint8_t* d = dst;
        const uint8_t* s = src;
        int32_t x = 0;
        for (; x + 16 <= width; x += 16, s += 48, d += 64) {
            uint8x16x3_t bgr = vld3q_u8(s);
            uint8x16x4_t bgra;
            bgra.val[0] = bgr.val[0];
            bgra.val[1] = bgr.val[1];
            bgra.val[2] = bgr.val[2];
            bgra.val[3] = opaque;
            vst4q_u8(d, bgra);
        }
        for (; x < width; ++x, s += 3, d += 4) {
            d[0] = s[0];
            d[1] = s[1];
            d[2] = s[2];
            d[3] = 0xFF;
        }
        dst += dstPitch;
        src += srcPitch;
    }
}

}  // namespace fo2_video_opt

extern "C" {
int opt_fo2_video_available(void) { return fo2_video_opt::videoAvailable(); }
void opt_fo2_video_close(uint32_t player) { fo2_video_opt::videoClose(player); }
void opt_fo2_video_decode_frame(void) { fo2_video_opt::videoDecodeFrame(); }
void opt_fo2_video_blit_bgr24_to_bgrx32(void) { fo2_video_opt::blitBgr24ToBgrx32(); }
}
