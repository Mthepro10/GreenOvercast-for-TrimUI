#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "video_decoder.h"

#include <dlfcn.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <linux/futex.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#define CEDAR_A133_LIB_CDC_BASE "/usr/lib/libcdc_base.so"
#define CEDAR_A133_LIB_MEM_ADAPTER "/usr/lib/libMemAdapter.so"
#define CEDAR_A133_LIB_VE "/usr/lib/libVE.so"
#define CEDAR_A133_LIB_VDECODER "/usr/lib/libvdecoder.so"
#define CEDAR_A133_LIB_H264 "/usr/lib/libawh264.so"

#define CEDAR_CODEC_H264 0x115
#define CEDAR_PIXEL_NV12 0x06

#define CEDAR_RESULT_UNSUPPORTED (-1)
#define CEDAR_RESULT_OK 0
#define CEDAR_RESULT_FRAME_DECODED 1
#define CEDAR_RESULT_CONTINUE 2
#define CEDAR_RESULT_KEYFRAME_DECODED 3
#define CEDAR_RESULT_NO_FRAME_BUFFER 4
#define CEDAR_RESULT_NO_BITSTREAM 5
#define CEDAR_RESULT_RESOLUTION_CHANGE 6

#define CEDAR_VBV_BYTES (4 * 1024 * 1024)
#define CEDAR_PPS_CAPACITY 256
#define CEDAR_DECODE_TRIES 32
#define CEDAR_PARSE_WAIT_NS UINT64_C(10000000)
#define CEDAR_PTS_STEP INT64_C(16667)

/*
 * Minimal A133P CedarC-v1.3.0 ABI. The offsets are the TrimUI Smart Pro
 * libvdecoder.so ABI, not the older CedarX structures vendored for H616.
 */
typedef struct CedarVConfig {
    int32_t bScaleDownEn;
    int32_t bRotationEn;
    int32_t bSecOutputEn;
    int32_t nHorizonScaleDownRatio;
    int32_t nVerticalScaleDownRatio;
    int32_t nSDWidth;
    int32_t nSDHeight;
    int32_t bAnySizeSD;
    int32_t nSecHorizonScaleDownRatio;
    int32_t nSecVerticalScaleDownRatio;
    int32_t nRotateDegree;
    int32_t bThumbnailMode;
    int32_t eOutputPixelFormat;
    int32_t eSecOutputPixelFormat;
    int32_t bNoBFrames;
    int32_t bDisable3D;
    int32_t bSupportMaf;
    int32_t bDispErrorFrame;
    int32_t nVbvBufferSize;
    int32_t nFrameBufferNum;
    int32_t bSecureosEn;
    int32_t bGpuBufValid;
    int32_t nAlignStride;
    int32_t bIsSoftDecoderFlag;
    int32_t bVirMallocSbm;
    int32_t bSupportPallocBufBeforeDecode;
    int32_t nDeInterlaceHoldingFrameBufferNum;
    int32_t nDisplayHoldingFrameBufferNum;
    int32_t nRotateHoldingFrameBufferNum;
    int32_t nDecodeSmoothFrameBufferNum;
    int32_t bIsTvStream;
    int32_t nLbcLossyComMod;
    uint32_t bIsLossy;
    uint32_t bRcEn;
    void *memops;
    int32_t eCtlAfbcMode;
    int32_t eCtlIptvMode;
    void *veOpsS;
    void *pVeOpsSelf;
    int32_t bConvertVp910bitTo8bit;
    uint32_t nVeFreq;
    int32_t bCalledByOmxFlag;
    int32_t bSetProcInfoEnable;
    int32_t nSetProcInfoFreq;
    int32_t nChannelNum;
    int32_t nSupportMaxWidth;
    int32_t nSupportMaxHeight;
    int32_t commonConfigFlag;
    int32_t bATMFlag;
} CedarVConfig;

typedef struct CedarVideoStreamInfo {
    int32_t eCodecFormat;
    int32_t nWidth;
    int32_t nHeight;
    int32_t nFrameRate;
    int32_t nFrameDuration;
    int32_t nAspectRatio;
    int32_t bIs3DStream;
    int32_t nCodecSpecificDataLen;
    char *pCodecSpecificData;
    int32_t bSecureStreamFlag;
    int32_t bSecureStreamFlagLevel1;
    int32_t bIsFramePackage;
    int32_t h265ReferencePictureNum;
    int32_t bReOpenEngine;
    int32_t bIsFrameCtsTestFlag;
} CedarVideoStreamInfo;

typedef struct CedarVideoStreamDataInfo {
    char *pData;
    int32_t nLength;
    int32_t pad0;
    int64_t nPts;
    int64_t nPcr;
    int32_t bIsFirstPart;
    int32_t bIsLastPart;
    int32_t nID;
    int32_t nStreamIndex;
    int32_t bValid;
    uint32_t bVideoInfoFlag;
    void *pVideoInfo;
} CedarVideoStreamDataInfo;

typedef struct CedarVideoPicture {
    int32_t nID;
    int32_t nStreamIndex;
    int32_t ePixelFormat;
    int32_t nWidth;
    int32_t nHeight;
    int32_t nLineStride;
    int32_t nTopOffset;
    int32_t nLeftOffset;
    int32_t nBottomOffset;
    int32_t nRightOffset;
    int32_t nFrameRate;
    int32_t nAspectRatio;
    int32_t bIsProgressive;
    int32_t bTopFieldFirst;
    int32_t bRepeatTopField;
    int32_t pad0;
    int64_t nPts;
    int64_t nPcr;
    char *pData0;
    char *pData1;
    char *pData2;
    char *pData3;
    int32_t bMafValid;
    int32_t pad1;
    char *pMafData;
    int32_t nMafFlagStride;
    int32_t bPreFrmValid;
    int32_t nBufId;
    int32_t pad2;
    uint64_t phyYBufAddr;
    uint64_t phyCBufAddr;
    void *pPrivate;
    int32_t nBufFd;
    int32_t nBufStatus;
    int32_t bTopFieldError;
    int32_t bBottomFieldError;
    int32_t nColorPrimary;
    int32_t bFrameErrorFlag;
    void *pMetaData;
    int32_t video_full_range_flag;
    int32_t transfer_characteristics;
    int32_t matrix_coeffs;
    uint8_t colour_primaries;
    uint8_t pad3[3];
    int32_t nLower2BitBufSize;
    int32_t nLower2BitBufOffset;
    int32_t nLower2BitBufStride;
    int32_t b10BitPicFlag;
    int32_t bEnableAfbcFlag;
    int32_t nLbcLossyComMod;
    uint32_t bIsLossy;
    uint32_t bRcEn;
    int32_t nBufSize;
    int32_t nAfbcSize;
    int32_t nLbcSize;
    int32_t nDebugCount;
    uint8_t nCurFrameInfo[72];
} CedarVideoPicture;

typedef void CedarDecoder;

typedef CedarDecoder *(*CedarCreateFn)(void);
typedef void (*CedarDestroyFn)(CedarDecoder *);
typedef int (*CedarInitializeFn)(CedarDecoder *, CedarVideoStreamInfo *, CedarVConfig *);
typedef void (*CedarResetFn)(CedarDecoder *);
typedef int (*CedarReopenFn)(CedarDecoder *, CedarVConfig *, CedarVideoStreamInfo *);
typedef int (*CedarDecodeFn)(CedarDecoder *, int, int, int, int64_t);
typedef int (*CedarRequestStreamFn)(CedarDecoder *, int, char **, int *, char **, int *, int);
typedef int (*CedarSubmitStreamFn)(CedarDecoder *, CedarVideoStreamDataInfo *, int);
typedef CedarVideoPicture *(*CedarRequestPictureFn)(CedarDecoder *, int);
typedef int (*CedarReturnPictureFn)(CedarDecoder *, CedarVideoPicture *);
typedef void (*CedarFlushCacheFn)(void *, int);
typedef void (*CedarAddPluginFn)(char *);
typedef void (*CedarPluginInitFn)(void);

_Static_assert(offsetof(CedarVConfig, eOutputPixelFormat) == 0x30, "A133 VConfig pixel format offset");
_Static_assert(offsetof(CedarVConfig, bNoBFrames) == 0x38, "A133 VConfig no-B offset");
_Static_assert(offsetof(CedarVConfig, nVbvBufferSize) == 0x48, "A133 VConfig VBV offset");
_Static_assert(offsetof(CedarVConfig, nAlignStride) == 0x58, "A133 VConfig stride offset");
_Static_assert(offsetof(CedarVConfig, nDisplayHoldingFrameBufferNum) == 0x6c,
               "A133 VConfig display hold offset");
_Static_assert(offsetof(CedarVConfig, memops) == 0x88, "A133 VConfig memops offset");
_Static_assert(sizeof(CedarVConfig) == 0xd0, "A133 VConfig size");
_Static_assert(offsetof(CedarVideoStreamInfo, pCodecSpecificData) == 0x20,
               "A133 VideoStreamInfo codec data offset");
_Static_assert(sizeof(CedarVideoStreamInfo) == 0x40, "A133 VideoStreamInfo size");
_Static_assert(offsetof(CedarVideoStreamDataInfo, nPts) == 0x10,
               "A133 VideoStreamDataInfo PTS offset");
_Static_assert(offsetof(CedarVideoStreamDataInfo, pVideoInfo) == 0x38,
               "A133 VideoStreamDataInfo video info offset");
_Static_assert(sizeof(CedarVideoStreamDataInfo) == 0x40, "A133 VideoStreamDataInfo size");
_Static_assert(offsetof(CedarVideoPicture, nTopOffset) == 0x18,
               "A133 VideoPicture top crop offset");
_Static_assert(offsetof(CedarVideoPicture, nLeftOffset) == 0x1c,
               "A133 VideoPicture left crop offset");
_Static_assert(offsetof(CedarVideoPicture, nBottomOffset) == 0x20,
               "A133 VideoPicture bottom crop offset");
_Static_assert(offsetof(CedarVideoPicture, nRightOffset) == 0x24,
               "A133 VideoPicture right crop offset");
_Static_assert(offsetof(CedarVideoPicture, pData0) == 0x50, "A133 VideoPicture Y offset");
_Static_assert(offsetof(CedarVideoPicture, b10BitPicFlag) == 0xe4,
               "A133 VideoPicture bit-depth offset");
_Static_assert(offsetof(CedarVideoPicture, bEnableAfbcFlag) == 0xe8,
               "A133 VideoPicture AFBC offset");
_Static_assert(offsetof(CedarVideoPicture, nAfbcSize) == 0xfc,
               "A133 VideoPicture AFBC size offset");
_Static_assert(offsetof(CedarVideoPicture, nLbcSize) == 0x100,
               "A133 VideoPicture LBC size offset");
_Static_assert(offsetof(CedarVideoPicture, video_full_range_flag) == 0xc8,
               "A133 VideoPicture range offset");
_Static_assert(offsetof(CedarVideoPicture, nCurFrameInfo) == 0x108,
               "A133 VideoPicture frame info offset");
_Static_assert(sizeof(CedarVideoPicture) == 0x150, "A133 VideoPicture size");

typedef struct CedarApi {
    void *libraries[4];
    void *h264_plugin;
    CedarCreateFn create;
    CedarDestroyFn destroy;
    CedarInitializeFn initialize;
    CedarResetFn reset;
    CedarReopenFn reopen;
    CedarDecodeFn decode;
    CedarRequestStreamFn request_stream;
    CedarSubmitStreamFn submit_stream;
    CedarRequestPictureFn request_picture;
    CedarReturnPictureFn return_picture;
    CedarFlushCacheFn flush_cache;
    bool loaded;
} CedarApi;

typedef struct CedarA133Decoder {
    GoVideoDecoder base;
    CedarDecoder *handle;
    CedarVConfig config;
    CedarVideoStreamInfo stream_info;
    CedarVideoPicture *pending_picture;
    CedarVideoPicture *outstanding_picture;
    uint8_t pps[CEDAR_PPS_CAPACITY];
    size_t pps_length;
    uint8_t *staging;
    size_t staging_capacity;
    size_t max_width;
    size_t max_height;
    int pending_units;
    int last_width;
    int last_height;
    int last_stride;
    int64_t frame_number;
    int frame_outstanding;
    char error[256];
} CedarA133Decoder;

static CedarApi cedar_api;
static pthread_mutex_t cedar_api_mutex = PTHREAD_MUTEX_INITIALIZER;
static _Atomic unsigned cedar_idle_sequence;
static _Atomic unsigned cedar_sync_waiters;

static const uint8_t h264_aud[] = { 0x00, 0x00, 0x00, 0x01, 0x09, 0xf0 };

static void write_error(char *destination, size_t capacity, const char *format, ...) {
    va_list arguments;

    if (destination == NULL || capacity == 0)
        return;
    va_start(arguments, format);
    (void)vsnprintf(destination, capacity, format, arguments);
    va_end(arguments);
}

static void decoder_error(CedarA133Decoder *decoder, const char *format, ...) {
    va_list arguments;

    va_start(arguments, format);
    (void)vsnprintf(decoder->error, sizeof(decoder->error), format, arguments);
    va_end(arguments);
}

static uint64_t monotonic_ns(void) {
    struct timespec value;

    if (clock_gettime(CLOCK_MONOTONIC, &value) != 0)
        return 0;
    return (uint64_t)value.tv_sec * UINT64_C(1000000000) + (uint64_t)value.tv_nsec;
}

static void cedar_announce_parser_idle(void) {
    (void)atomic_fetch_add_explicit(&cedar_idle_sequence, 1, memory_order_seq_cst);
    if (atomic_load_explicit(&cedar_sync_waiters, memory_order_seq_cst) != 0) {
        (void)syscall(SYS_futex, &cedar_idle_sequence, FUTEX_WAKE_PRIVATE, INT_MAX, NULL, NULL, 0);
    }
}

static int cedar_wait_for_parser(unsigned sequence, uint64_t deadline_ns) {
    int changed = 0;

    (void)atomic_fetch_add_explicit(&cedar_sync_waiters, 1, memory_order_seq_cst);
    for (;;) {
        struct timespec now;
        struct timespec relative;
        uint64_t now_ns;
        uint64_t remaining;

        if (atomic_load_explicit(&cedar_idle_sequence, memory_order_seq_cst) != sequence) {
            changed = 1;
            break;
        }
        if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
            break;
        now_ns = (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec;
        if (now_ns >= deadline_ns)
            break;
        remaining = deadline_ns - now_ns;
        relative.tv_sec = (time_t)(remaining / UINT64_C(1000000000));
        relative.tv_nsec = (long)(remaining % UINT64_C(1000000000));
        (void)syscall(SYS_futex, &cedar_idle_sequence, FUTEX_WAIT_PRIVATE, sequence,
                      &relative, NULL, 0);
    }
    (void)atomic_fetch_sub_explicit(&cedar_sync_waiters, 1, memory_order_seq_cst);
    return changed;
}

/* Exported by the executable; this replaces libcdc_base's polling wait. */
__attribute__((visibility("default"))) int SemTimedWait(sem_t *semaphore, int64_t timeout_ms) {
    struct timespec deadline;
    int result;

    if (semaphore == NULL || timeout_ms < -1)
        return -1;
    do {
        result = sem_trywait(semaphore);
    } while (result != 0 && errno == EINTR);
    if (result == 0)
        return 0;
    if (errno != EAGAIN || timeout_ms == 0)
        return -1;

    cedar_announce_parser_idle();
    if (timeout_ms == -1) {
        do {
            result = sem_wait(semaphore);
        } while (result != 0 && errno == EINTR);
        return result == 0 ? 0 : -1;
    }

    if (clock_gettime(CLOCK_MONOTONIC, &deadline) != 0)
        return -1;
    deadline.tv_sec += (time_t)(timeout_ms / 1000);
    deadline.tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
    if (deadline.tv_nsec >= 1000000000L) {
        deadline.tv_sec++;
        deadline.tv_nsec -= 1000000000L;
    }
    do {
        result = sem_clockwait(semaphore, CLOCK_MONOTONIC, &deadline);
    } while (result != 0 && errno == EINTR);
    return result == 0 ? 0 : -1;
}

static void *symbol_from_handle(void *handle, const char *name) {
    void *symbol;

    if (handle == NULL)
        return NULL;
    (void)dlerror();
    symbol = dlsym(handle, name);
    if (dlerror() != NULL)
        return NULL;
    return symbol;
}

static void *find_symbol(const char *name) {
    size_t index;

    for (index = 0; index < 4; index++) {
        void *symbol = symbol_from_handle(cedar_api.libraries[index], name);
        if (symbol != NULL)
            return symbol;
    }
    return symbol_from_handle(RTLD_DEFAULT, name);
}

static void *find_registration_symbol(void) {
    static const size_t order[] = { 3, 0, 2 };
    size_t index;

    for (index = 0; index < sizeof(order) / sizeof(order[0]); index++) {
        void *symbol = symbol_from_handle(cedar_api.libraries[order[index]],
                                          "AddVDPluginSingle");
        if (symbol != NULL)
            return symbol;
    }
    return NULL;
}

static void cedar_api_close_locked(void) {
    int index;

    if (cedar_api.h264_plugin != NULL)
        (void)dlclose(cedar_api.h264_plugin);
    for (index = 3; index >= 0; index--) {
        if (cedar_api.libraries[index] != NULL)
            (void)dlclose(cedar_api.libraries[index]);
    }
    memset(&cedar_api, 0, sizeof(cedar_api));
}

static int open_vendor_library(size_t index, const char *path, char *error, size_t capacity) {
    cedar_api.libraries[index] = dlopen(path, RTLD_NOW | RTLD_GLOBAL);
    if (cedar_api.libraries[index] == NULL) {
        const char *detail = dlerror();
        write_error(error, capacity, "dlopen(%s): %s", path,
                    detail != NULL ? detail : "unknown dynamic-loader error");
        return -1;
    }
    return 0;
}

#define CEDAR_LOAD_REQUIRED(field, symbol_name)                                      \
    do {                                                                             \
        void *cedar_symbol = find_symbol(symbol_name);                              \
        if (cedar_symbol == NULL) {                                                  \
            write_error(error, capacity, "missing Cedar symbol %s", symbol_name);  \
            cedar_api_close_locked();                                                \
            (void)pthread_mutex_unlock(&cedar_api_mutex);                            \
            return -1;                                                               \
        }                                                                            \
        _Static_assert(sizeof(cedar_api.field) == sizeof(cedar_symbol),              \
                       "function pointer and dlsym pointer sizes differ");          \
        memcpy(&cedar_api.field, &cedar_symbol, sizeof(cedar_api.field));            \
    } while (0)

static int cedar_api_open(char *error, size_t capacity) {
    CedarAddPluginFn add_plugin = NULL;
    CedarPluginInitFn plugin_init = NULL;
    void *registration_symbol;
    size_t index;

    if (pthread_mutex_lock(&cedar_api_mutex) != 0) {
        write_error(error, capacity, "unable to lock Cedar API state");
        return -1;
    }
    if (cedar_api.loaded) {
        (void)pthread_mutex_unlock(&cedar_api_mutex);
        return 0;
    }

    if (open_vendor_library(0, CEDAR_A133_LIB_CDC_BASE, error, capacity) != 0 ||
        open_vendor_library(1, CEDAR_A133_LIB_MEM_ADAPTER, error, capacity) != 0 ||
        open_vendor_library(2, CEDAR_A133_LIB_VE, error, capacity) != 0 ||
        open_vendor_library(3, CEDAR_A133_LIB_VDECODER, error, capacity) != 0) {
        cedar_api_close_locked();
        (void)pthread_mutex_unlock(&cedar_api_mutex);
        return -1;
    }

    CEDAR_LOAD_REQUIRED(create, "CreateVideoDecoder");
    CEDAR_LOAD_REQUIRED(destroy, "DestroyVideoDecoder");
    CEDAR_LOAD_REQUIRED(initialize, "InitializeVideoDecoder");
    CEDAR_LOAD_REQUIRED(reset, "ResetVideoDecoder");
    CEDAR_LOAD_REQUIRED(decode, "DecodeVideoStream");
    CEDAR_LOAD_REQUIRED(request_stream, "RequestVideoStreamBuffer");
    CEDAR_LOAD_REQUIRED(submit_stream, "SubmitVideoStreamData");
    CEDAR_LOAD_REQUIRED(request_picture, "RequestPicture");
    CEDAR_LOAD_REQUIRED(return_picture, "ReturnPicture");

    {
        void *reopen_symbol = find_symbol("ReopenVideoEngine");
        if (reopen_symbol != NULL)
            memcpy(&cedar_api.reopen, &reopen_symbol, sizeof(cedar_api.reopen));
    }

    {
        void *flush_symbol = find_symbol("MemAdapterFlushCache");
        if (flush_symbol == NULL)
            flush_symbol = find_symbol("AdapterMemFlushCache");
        if (flush_symbol == NULL) {
            write_error(error, capacity, "missing Cedar cache flush symbol");
            cedar_api_close_locked();
            (void)pthread_mutex_unlock(&cedar_api_mutex);
            return -1;
        }
        memcpy(&cedar_api.flush_cache, &flush_symbol, sizeof(cedar_api.flush_cache));
    }

    registration_symbol = find_registration_symbol();
    if (registration_symbol != NULL)
        memcpy(&add_plugin, &registration_symbol, sizeof(add_plugin));

    cedar_api.h264_plugin = dlopen(CEDAR_A133_LIB_H264, RTLD_NOW | RTLD_GLOBAL);
    if (cedar_api.h264_plugin == NULL) {
        const char *detail = dlerror();
        write_error(error, capacity, "dlopen(%s): %s", CEDAR_A133_LIB_H264,
                    detail != NULL ? detail : "unknown dynamic-loader error");
        cedar_api_close_locked();
        (void)pthread_mutex_unlock(&cedar_api_mutex);
        return -1;
    }

    if (add_plugin != NULL) {
        add_plugin((char *)CEDAR_A133_LIB_H264);
    } else {
        void *plugin_symbol = symbol_from_handle(cedar_api.h264_plugin, "CedarPluginVDInit");
        if (plugin_symbol == NULL) {
            write_error(error, capacity,
                        "AddVDPluginSingle not exported by libvdecoder/libcdc_base/libVE; "
                        "libawh264.so has no CedarPluginVDInit fallback");
            cedar_api_close_locked();
            (void)pthread_mutex_unlock(&cedar_api_mutex);
            return -1;
        }
        memcpy(&plugin_init, &plugin_symbol, sizeof(plugin_init));
        plugin_init();
    }

    for (index = 0; index < 4; index++) {
        if (cedar_api.libraries[index] == NULL) {
            write_error(error, capacity, "Cedar library initialization was incomplete");
            cedar_api_close_locked();
            (void)pthread_mutex_unlock(&cedar_api_mutex);
            return -1;
        }
    }
    cedar_api.loaded = true;
    (void)pthread_mutex_unlock(&cedar_api_mutex);
    return 0;
}

static size_t find_annexb_start(const uint8_t *data, size_t length, size_t offset,
                                size_t *prefix_length) {
    size_t index;

    for (index = offset; index + 3 <= length; index++) {
        if (data[index] != 0 || data[index + 1] != 0)
            continue;
        if (index + 4 <= length && data[index + 2] == 0 && data[index + 3] == 1) {
            *prefix_length = 4;
            return index;
        }
        if (data[index + 2] == 1) {
            *prefix_length = 3;
            return index;
        }
    }
    *prefix_length = 0;
    return length;
}

static int cache_access_unit_pps(CedarA133Decoder *decoder, const uint8_t *data,
                                 size_t length) {
    size_t prefix_length;
    size_t start = find_annexb_start(data, length, 0, &prefix_length);

    if (start == length)
        return -1;
    while (start < length) {
        size_t next_prefix_length;
        size_t nal_start = start + prefix_length;
        size_t next_start = find_annexb_start(data, length, nal_start,
                                              &next_prefix_length);
        size_t nal_end = next_start;

        if (nal_start < nal_end && (data[nal_start] & 0x1fU) == 8U) {
            size_t pps_length = nal_end - start;
            if (pps_length <= sizeof(decoder->pps)) {
                memcpy(decoder->pps, data + start, pps_length);
                decoder->pps_length = pps_length;
            }
        }
        if (next_start == length)
            break;
        start = next_start;
        prefix_length = next_prefix_length;
    }
    return 0;
}

static int reserve_staging(CedarA133Decoder *decoder, size_t required) {
    uint8_t *replacement;

    if (required <= decoder->staging_capacity)
        return 0;
    replacement = realloc(decoder->staging, required);
    if (replacement == NULL) {
        decoder_error(decoder, "out of memory growing Cedar access-unit buffer to %zu bytes",
                      required);
        return -1;
    }
    decoder->staging = replacement;
    decoder->staging_capacity = required;
    return 0;
}

static int submit_stream_bytes(CedarA133Decoder *decoder, const uint8_t *data, size_t length,
                               int64_t pts) {
    CedarVideoStreamDataInfo stream_info;
    char *first_buffer = NULL;
    char *ring_buffer = NULL;
    int first_capacity = 0;
    int ring_capacity = 0;
    size_t copied = 0;

    if (length == 0 || length > (size_t)INT_MAX)
        return -1;
    if (cedar_api.request_stream(decoder->handle, (int)length, &first_buffer,
                                 &first_capacity, &ring_buffer, &ring_capacity, 0) != 0)
        return 1;
    if (first_capacity < 0 || ring_capacity < 0 || first_buffer == NULL ||
        (uint64_t)(unsigned int)first_capacity + (uint64_t)(unsigned int)ring_capacity <
            (uint64_t)length) {
        decoder_error(decoder, "Cedar returned an invalid stream buffer");
        return -1;
    }

    while (copied < length) {
        char *destination;
        size_t available;
        size_t count;

        if (copied < (size_t)first_capacity) {
            destination = first_buffer + copied;
            available = (size_t)first_capacity - copied;
        } else {
            size_t ring_offset = copied - (size_t)first_capacity;
            if (ring_buffer == NULL || ring_offset >= (size_t)ring_capacity) {
                decoder_error(decoder, "Cedar returned an incomplete ring buffer");
                return -1;
            }
            destination = ring_buffer + ring_offset;
            available = (size_t)ring_capacity - ring_offset;
        }
        count = length - copied;
        if (count > available)
            count = available;
        memcpy(destination, data + copied, count);
        copied += count;
    }

    memset(&stream_info, 0, sizeof(stream_info));
    stream_info.pData = first_buffer;
    stream_info.nLength = (int)length;
    stream_info.nPts = pts;
    stream_info.nPcr = -1;
    stream_info.bIsFirstPart = 1;
    stream_info.bIsLastPart = 1;
    stream_info.nStreamIndex = 0;
    stream_info.bValid = 1;
    if (cedar_api.submit_stream(decoder->handle, &stream_info, 0) != 0) {
        decoder_error(decoder, "SubmitVideoStreamData rejected the H.264 access unit");
        return -1;
    }
    return 0;
}

static int keep_latest_picture(CedarA133Decoder *decoder) {
    CedarVideoPicture *picture;

    while ((picture = cedar_api.request_picture(decoder->handle, 0)) != NULL) {
        if (decoder->pending_picture != NULL)
            (void)cedar_api.return_picture(decoder->handle, decoder->pending_picture);
        decoder->pending_picture = picture;
    }
    return 0;
}

static int cedar_decode_submitted(CedarA133Decoder *decoder, unsigned sequence) {
    uint64_t deadline = monotonic_ns() + CEDAR_PARSE_WAIT_NS;
    int parsed = 0;
    int result = CEDAR_RESULT_OK;
    int attempt;

    if (decoder->pending_units < 2)
        decoder->pending_units++;

    for (attempt = 0; attempt < CEDAR_DECODE_TRIES; attempt++) {
        if (!parsed) {
            parsed = cedar_wait_for_parser(sequence, deadline);
            sequence = atomic_load_explicit(&cedar_idle_sequence, memory_order_seq_cst);
        }
        result = cedar_api.decode(decoder->handle, 0, 0, 0, 0);
        if (result == CEDAR_RESULT_FRAME_DECODED ||
            result == CEDAR_RESULT_KEYFRAME_DECODED) {
            if (decoder->pending_units > 0)
                decoder->pending_units--;
            (void)keep_latest_picture(decoder);
            if (decoder->pending_units == 0)
                break;
            continue;
        }
        if (result == CEDAR_RESULT_NO_BITSTREAM) {
            if (monotonic_ns() < deadline) {
                parsed = 0;
                continue;
            }
            break;
        }
        if (result == CEDAR_RESULT_CONTINUE || result == CEDAR_RESULT_OK)
            continue;
        if (result == CEDAR_RESULT_NO_FRAME_BUFFER) {
            (void)usleep(1000);
            continue;
        }
        if (result == CEDAR_RESULT_RESOLUTION_CHANGE && cedar_api.reopen != NULL) {
            if (cedar_api.reopen(decoder->handle, &decoder->config,
                                 &decoder->stream_info) == 0) {
                decoder->last_width = 0;
                decoder->last_height = 0;
                decoder->last_stride = 0;
                continue;
            }
        }
        decoder_error(decoder, "DecodeVideoStream returned Cedar result %d", result);
        return -1;
    }
    return 0;
}

static GoVideoDecoderResult cedar_a133_submit(GoVideoDecoder *base, const uint8_t *data,
                                               size_t length) {
    CedarA133Decoder *decoder = (CedarA133Decoder *)base;
    size_t suffix_length;
    size_t total_length;
    const uint8_t *suffix;
    unsigned sequence;
    int submit_result;

    if (data == NULL || length == 0 || length > (size_t)INT_MAX - sizeof(h264_aud)) {
        decoder_error(decoder, "invalid H.264 access unit");
        return GO_VIDEO_DECODER_RESULT_FATAL;
    }
    if (decoder->frame_outstanding || decoder->pending_picture != NULL)
        return GO_VIDEO_DECODER_RESULT_AGAIN;
    if (cache_access_unit_pps(decoder, data, length) != 0) {
        decoder_error(decoder, "Cedar A133 backend requires Annex-B H.264 access units");
        return GO_VIDEO_DECODER_RESULT_FATAL;
    }

    if (decoder->pps_length != 0) {
        suffix = decoder->pps;
        suffix_length = decoder->pps_length;
    } else {
        suffix = h264_aud;
        suffix_length = sizeof(h264_aud);
    }
    if (length > SIZE_MAX - suffix_length) {
        decoder_error(decoder, "H.264 access-unit size overflow");
        return GO_VIDEO_DECODER_RESULT_FATAL;
    }
    total_length = length + suffix_length;
    if (total_length > (size_t)INT_MAX || reserve_staging(decoder, total_length) != 0)
        return GO_VIDEO_DECODER_RESULT_FATAL;
    memcpy(decoder->staging, data, length);
    memcpy(decoder->staging + length, suffix, suffix_length);

    sequence = atomic_load_explicit(&cedar_idle_sequence, memory_order_seq_cst);
    submit_result = submit_stream_bytes(decoder, decoder->staging, total_length,
                                        ++decoder->frame_number * CEDAR_PTS_STEP);
    if (submit_result > 0)
        return GO_VIDEO_DECODER_RESULT_AGAIN;
    if (submit_result < 0) {
        if (decoder->error[0] == '\0')
            decoder_error(decoder, "unable to submit H.264 access unit to Cedar");
        return GO_VIDEO_DECODER_RESULT_FATAL;
    }
    if (cedar_decode_submitted(decoder, sequence) != 0)
        return GO_VIDEO_DECODER_RESULT_FATAL;
    return GO_VIDEO_DECODER_RESULT_OK;
}

static GoVideoDecoderResult cedar_a133_receive(GoVideoDecoder *base,
                                                GoDecodedVideoFrame *output) {
    CedarA133Decoder *decoder = (CedarA133Decoder *)base;
    CedarVideoPicture *picture = decoder->pending_picture;
    int left;
    int top;
    int right;
    int bottom;
    int width;
    int height;
    int stride;
    size_t y_offset;
    size_t uv_offset;
    size_t y_bytes;
    size_t uv_bytes;

    if (output == NULL)
        return GO_VIDEO_DECODER_RESULT_FATAL;
    if (picture == NULL)
        return GO_VIDEO_DECODER_RESULT_AGAIN;
    if (picture->ePixelFormat != CEDAR_PIXEL_NV12 || picture->pData0 == NULL ||
        picture->pData1 == NULL || picture->nLineStride <= 0 ||
        picture->nWidth <= 0 || picture->nHeight <= 0 ||
        picture->bEnableAfbcFlag != 0 || picture->bIsLossy != 0 ||
        picture->b10BitPicFlag != 0 || picture->nAfbcSize != 0 ||
        picture->nLbcSize != 0 || picture->nLower2BitBufSize != 0) {
        decoder_error(decoder, "Cedar did not return linear 8-bit NV12 picture data");
        (void)cedar_api.return_picture(decoder->handle, picture);
        decoder->pending_picture = NULL;
        return GO_VIDEO_DECODER_RESULT_FATAL;
    }

    left = picture->nLeftOffset;
    top = picture->nTopOffset;
    if (picture->nRightOffset < 0 || picture->nBottomOffset < 0) {
        decoder_error(decoder, "Cedar returned negative NV12 crop coordinates");
        (void)cedar_api.return_picture(decoder->handle, picture);
        decoder->pending_picture = NULL;
        return GO_VIDEO_DECODER_RESULT_FATAL;
    }
    right = picture->nRightOffset > 0 ? picture->nRightOffset : picture->nWidth;
    bottom = picture->nBottomOffset > 0 ? picture->nBottomOffset : picture->nHeight;
    if (left < 0 || top < 0 || (left & 1) != 0 || (top & 1) != 0 ||
        right > picture->nWidth || bottom > picture->nHeight ||
        right <= left || bottom <= top) {
        decoder_error(decoder, "Cedar returned invalid NV12 crop offsets");
        (void)cedar_api.return_picture(decoder->handle, picture);
        decoder->pending_picture = NULL;
        return GO_VIDEO_DECODER_RESULT_FATAL;
    }
    width = right - left;
    height = bottom - top;
    stride = picture->nLineStride;
    if (stride < picture->nWidth + (picture->nWidth & 1) ||
        width > (int)decoder->max_width || height > (int)decoder->max_height) {
        decoder_error(decoder, "Cedar NV12 dimensions/stride exceed the configured limits");
        (void)cedar_api.return_picture(decoder->handle, picture);
        decoder->pending_picture = NULL;
        return GO_VIDEO_DECODER_RESULT_FATAL;
    }

    y_offset = (size_t)top * (size_t)stride + (size_t)left;
    uv_offset = (size_t)(top / 2) * (size_t)stride + (size_t)(left & ~1);
    y_bytes = (size_t)stride * (size_t)picture->nHeight;
    uv_bytes = (size_t)stride * (size_t)((picture->nHeight + 1) / 2);
    if (y_bytes > (size_t)INT_MAX || uv_bytes > (size_t)INT_MAX) {
        decoder_error(decoder, "Cedar NV12 plane size is too large to flush");
        (void)cedar_api.return_picture(decoder->handle, picture);
        decoder->pending_picture = NULL;
        return GO_VIDEO_DECODER_RESULT_FATAL;
    }
    cedar_api.flush_cache(picture->pData0, (int)y_bytes);
    cedar_api.flush_cache(picture->pData1, (int)uv_bytes);

    output->format = GO_VIDEO_PIXEL_FORMAT_NV12;
    output->color_range = picture->video_full_range_flag != 0 ?
        GO_VIDEO_COLOR_RANGE_FULL : GO_VIDEO_COLOR_RANGE_LIMITED;
    output->width = width;
    output->height = height;
    output->coded_width = picture->nWidth;
    output->coded_height = picture->nHeight;
    output->planes[0] = (const uint8_t *)picture->pData0 + y_offset;
    output->planes[1] = (const uint8_t *)picture->pData1 + uv_offset;
    output->planes[2] = NULL;
    output->strides[0] = stride;
    output->strides[1] = stride;
    output->strides[2] = 0;
    output->corrupt = picture->bFrameErrorFlag != 0;
    output->info_changed = decoder->last_width != width || decoder->last_height != height ||
        decoder->last_stride != stride;
    output->backend_frame = picture;

    decoder->last_width = width;
    decoder->last_height = height;
    decoder->last_stride = stride;
    decoder->pending_picture = NULL;
    decoder->outstanding_picture = picture;
    decoder->frame_outstanding = 1;
    return GO_VIDEO_DECODER_RESULT_OK;
}

static void cedar_a133_release(GoVideoDecoder *base, GoDecodedVideoFrame *frame) {
    CedarA133Decoder *decoder = (CedarA133Decoder *)base;
    CedarVideoPicture *picture;

    if (frame == NULL || frame->backend_frame == NULL)
        return;
    picture = (CedarVideoPicture *)frame->backend_frame;
    if (decoder->handle != NULL)
        (void)cedar_api.return_picture(decoder->handle, picture);
    if (decoder->outstanding_picture == picture)
        decoder->outstanding_picture = NULL;
    decoder->frame_outstanding = 0;
}

static int cedar_a133_reset(GoVideoDecoder *base) {
    CedarA133Decoder *decoder = (CedarA133Decoder *)base;

    if (decoder->frame_outstanding) {
        decoder_error(decoder, "Cedar reset refused while SDL owns an NV12 frame");
        return -1;
    }
    if (decoder->pending_picture != NULL) {
        (void)cedar_api.return_picture(decoder->handle, decoder->pending_picture);
        decoder->pending_picture = NULL;
    }
    cedar_api.reset(decoder->handle);
    decoder->pending_units = 0;
    decoder->last_width = 0;
    decoder->last_height = 0;
    decoder->last_stride = 0;
    decoder->error[0] = '\0';
    return 0;
}

static const char *cedar_a133_last_error(const GoVideoDecoder *base) {
    const CedarA133Decoder *decoder = (const CedarA133Decoder *)base;

    return decoder->error[0] != '\0' ? decoder->error : "Cedar A133 H.264 decoder failure";
}

static void cedar_a133_destroy(GoVideoDecoder *base) {
    CedarA133Decoder *decoder = (CedarA133Decoder *)base;

    if (decoder->handle != NULL) {
        if (decoder->pending_picture != NULL)
            (void)cedar_api.return_picture(decoder->handle, decoder->pending_picture);
        if (decoder->outstanding_picture != NULL)
            (void)cedar_api.return_picture(decoder->handle, decoder->outstanding_picture);
        cedar_api.destroy(decoder->handle);
    }
    free(decoder->staging);
    free(decoder);
}

static const GoVideoDecoderOps cedar_a133_ops = {
    .name = "cedar-a133",
    .backend = GO_VIDEO_DECODER_BACKEND_CEDAR,
    .submit_access_unit = cedar_a133_submit,
    .receive_frame = cedar_a133_receive,
    .release_frame = cedar_a133_release,
    .reset = cedar_a133_reset,
    .last_error = cedar_a133_last_error,
    .destroy = cedar_a133_destroy,
};

GoVideoDecoder *go_video_decoder_cedar_a133_create(int max_width, int max_height,
                                                   char *error_buffer, size_t error_capacity) {
    CedarA133Decoder *decoder;

    if (max_width <= 0 || max_height <= 0 || max_width > 6144 || max_height > 3840) {
        write_error(error_buffer, error_capacity, "invalid Cedar A133 decoder dimensions");
        return NULL;
    }
    if (cedar_api_open(error_buffer, error_capacity) != 0)
        return NULL;

    decoder = calloc(1, sizeof(*decoder));
    if (decoder == NULL) {
        write_error(error_buffer, error_capacity, "out of memory creating Cedar A133 decoder");
        return NULL;
    }
    decoder->max_width = (size_t)max_width;
    decoder->max_height = (size_t)max_height;
    decoder->stream_info.eCodecFormat = CEDAR_CODEC_H264;
    decoder->stream_info.nWidth = max_width;
    decoder->stream_info.nHeight = max_height;
    decoder->stream_info.nFrameRate = 60 * 1000;
    decoder->stream_info.nFrameDuration = 1000000 / 60;
    decoder->stream_info.bIsFramePackage = 1;

    decoder->config.eOutputPixelFormat = CEDAR_PIXEL_NV12;
    decoder->config.bGpuBufValid = 0;
    decoder->config.eCtlAfbcMode = 0;
    decoder->config.bSupportMaf = 0;
    decoder->config.bIsLossy = 0;
    decoder->config.bRcEn = 0;
    decoder->config.bNoBFrames = 1;
    decoder->config.bDisable3D = 1;
    decoder->config.nVbvBufferSize = CEDAR_VBV_BYTES;
    decoder->config.nAlignStride = 16;
    decoder->config.nDeInterlaceHoldingFrameBufferNum = 0;
    decoder->config.nDisplayHoldingFrameBufferNum = 1;
    decoder->config.nDecodeSmoothFrameBufferNum = 0;
    decoder->config.nSupportMaxWidth = max_width;
    decoder->config.nSupportMaxHeight = max_height;

    decoder->handle = cedar_api.create();
    if (decoder->handle == NULL) {
        write_error(error_buffer, error_capacity, "CreateVideoDecoder returned NULL");
        free(decoder);
        return NULL;
    }
    if (cedar_api.initialize(decoder->handle, &decoder->stream_info,
                             &decoder->config) != 0) {
        cedar_api.destroy(decoder->handle);
        write_error(error_buffer, error_capacity, "InitializeVideoDecoder failed for A133P H.264");
        free(decoder);
        return NULL;
    }

    go_video_decoder_initialize(&decoder->base, &cedar_a133_ops);
    if (error_buffer != NULL && error_capacity > 0)
        error_buffer[0] = '\0';
    return &decoder->base;
}
