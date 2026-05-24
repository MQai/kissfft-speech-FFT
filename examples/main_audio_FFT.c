#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>

#include "kiss_fft.h"
#include "kiss_fftr.h"

#ifndef BENCH_DTYPE
#define BENCH_DTYPE "float"
#endif

typedef struct {
    char riff[4];
    uint32_t riff_size;
    char wave[4];
} riff_header;

typedef struct {
    uint16_t audio_format;
    uint16_t num_channels;
    uint32_t sample_rate;
    uint32_t byte_rate;
    uint16_t block_align;
    uint16_t bits_per_sample;
} fmt_chunk;

typedef struct {
    unsigned char *header;
    size_t header_size;
    fmt_chunk fmt;
    int16_t *samples;
    size_t sample_count;
    uint32_t data_size;
} wav_data;

typedef enum {
    FFT_KIND_REAL = 0,
    FFT_KIND_COMPLEX = 1
} fft_kind;

typedef struct {
    int nfft;
    fft_kind fft;
    const char *fft_name;
    kiss_fft_strategy strategy;
    const char *strategy_name;
    const char *input_path;
    const char *output_path;
} app_options;

typedef struct {
    int max_abs_error;
    double mean_abs_error;
    double rms_error;
    double snr_db;
} audio_metrics;

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

static uint16_t read_le16(const unsigned char *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t read_le32(const unsigned char *p)
{
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void write_le32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v & 0xff);
    p[1] = (unsigned char)((v >> 8) & 0xff);
    p[2] = (unsigned char)((v >> 16) & 0xff);
    p[3] = (unsigned char)((v >> 24) & 0xff);
}

static int ensure_parent_dirs(const char *path)
{
    char *copy = NULL;
    size_t len = strlen(path);
    int rc = 0;

    copy = (char *)malloc(len + 1);
    if (!copy) {
        return -1;
    }
    memcpy(copy, path, len + 1);

    for (char *p = copy + 1; *p; ++p) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(copy, 0775) != 0 && errno != EEXIST) {
                rc = -1;
                *p = '/';
                break;
            }
            *p = '/';
        }
    }

    free(copy);
    return rc;
}

static void print_usage(const char *argv0)
{
    printf("Usage: %s --input test.wav --output out.wav [--nfft 512] [--fft real|complex] [--strategy mixed|radix2|radix4]\n", argv0);
}

static int parse_int_arg(const char *name, const char *value, int *out)
{
    char *end = NULL;
    long v;
    errno = 0;
    v = strtol(value, &end, 10);
    if (errno || end == value || *end != '\0' || v <= 0 || v > INT32_MAX) {
        fprintf(stderr, "Invalid value for %s: %s\n", name, value);
        return -1;
    }
    *out = (int)v;
    return 0;
}

static int parse_strategy(const char *value, kiss_fft_strategy *strategy, const char **strategy_name)
{
    if (strcmp(value, "mixed") == 0) {
        *strategy = KISS_FFT_STRATEGY_MIXED;
        *strategy_name = "mixed";
        return 0;
    }
    if (strcmp(value, "radix2") == 0) {
        *strategy = KISS_FFT_STRATEGY_RADIX2;
        *strategy_name = "radix2";
        return 0;
    }
    if (strcmp(value, "radix4") == 0) {
        *strategy = KISS_FFT_STRATEGY_RADIX4;
        *strategy_name = "radix4";
        return 0;
    }
    fprintf(stderr, "Invalid strategy: %s\n", value);
    return -1;
}

static int parse_fft_kind(const char *value, fft_kind *fft, const char **fft_name)
{
    if (strcmp(value, "real") == 0 || strcmp(value, "fftr") == 0) {
        *fft = FFT_KIND_REAL;
        *fft_name = "real";
        return 0;
    }
    if (strcmp(value, "complex") == 0 || strcmp(value, "fft") == 0) {
        *fft = FFT_KIND_COMPLEX;
        *fft_name = "complex";
        return 0;
    }
    fprintf(stderr, "Invalid FFT kind: %s\n", value);
    return -1;
}

static int parse_options(int argc, char **argv, app_options *opts)
{
    int i;
    opts->nfft = 512;
    opts->fft = FFT_KIND_REAL;
    opts->fft_name = "real";
    opts->strategy = KISS_FFT_STRATEGY_MIXED;
    opts->strategy_name = "mixed";
    opts->input_path = "test.wav";
    opts->output_path = "out.wav";

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            exit(0);
        } else if (strcmp(argv[i], "--input") == 0 && i + 1 < argc) {
            opts->input_path = argv[++i];
        } else if (strcmp(argv[i], "--output") == 0 && i + 1 < argc) {
            opts->output_path = argv[++i];
        } else if (strcmp(argv[i], "--nfft") == 0 && i + 1 < argc) {
            if (parse_int_arg("--nfft", argv[++i], &opts->nfft) != 0) return -1;
        } else if (strcmp(argv[i], "--fft") == 0 && i + 1 < argc) {
            if (parse_fft_kind(argv[++i], &opts->fft, &opts->fft_name) != 0) return -1;
        } else if (strcmp(argv[i], "--strategy") == 0 && i + 1 < argc) {
            if (parse_strategy(argv[++i], &opts->strategy, &opts->strategy_name) != 0) return -1;
        } else {
            fprintf(stderr, "Unknown or incomplete argument: %s\n", argv[i]);
            print_usage(argv[0]);
            return -1;
        }
    }

    if (opts->fft == FFT_KIND_REAL && (opts->nfft & 1) != 0) {
        fprintf(stderr, "Real FFT requires an even nfft, got %d\n", opts->nfft);
        return -1;
    }
    return 0;
}

static void free_wav(wav_data *wav)
{
    free(wav->header);
    free(wav->samples);
    memset(wav, 0, sizeof(*wav));
}

static int read_wav(const char *path, wav_data *wav)
{
    FILE *f = NULL;
    riff_header rh;
    fmt_chunk fmt;
    unsigned char chunk_header[8];
    long data_payload_pos = -1;
    uint32_t data_size = 0;

    memset(wav, 0, sizeof(*wav));
    f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "Failed to open input WAV %s: %s\n", path, strerror(errno));
        return -1;
    }

    if (fread(&rh, sizeof(rh), 1, f) != 1 ||
        memcmp(rh.riff, "RIFF", 4) != 0 ||
        memcmp(rh.wave, "WAVE", 4) != 0) {
        fprintf(stderr, "Invalid RIFF/WAVE file: %s\n", path);
        fclose(f);
        return -1;
    }

    while (fread(chunk_header, 1, sizeof(chunk_header), f) == sizeof(chunk_header)) {
        uint32_t chunk_size = read_le32(chunk_header + 4);
        long payload_pos = ftell(f);
        if (payload_pos < 0) {
            fclose(f);
            return -1;
        }

        if (memcmp(chunk_header, "fmt ", 4) == 0) {
            unsigned char fmt_buf[16];
            if (chunk_size < sizeof(fmt_buf) || fread(fmt_buf, 1, sizeof(fmt_buf), f) != sizeof(fmt_buf)) {
                fprintf(stderr, "Invalid fmt chunk in %s\n", path);
                fclose(f);
                return -1;
            }
            fmt.audio_format = read_le16(fmt_buf + 0);
            fmt.num_channels = read_le16(fmt_buf + 2);
            fmt.sample_rate = read_le32(fmt_buf + 4);
            fmt.byte_rate = read_le32(fmt_buf + 8);
            fmt.block_align = read_le16(fmt_buf + 12);
            fmt.bits_per_sample = read_le16(fmt_buf + 14);
        } else if (memcmp(chunk_header, "data", 4) == 0) {
            data_payload_pos = payload_pos;
            data_size = chunk_size;
            break;
        }

        if (fseek(f, payload_pos + (long)chunk_size + (long)(chunk_size & 1U), SEEK_SET) != 0) {
            fclose(f);
            return -1;
        }
    }

    if (data_payload_pos < 0 || data_size == 0) {
        fprintf(stderr, "No data chunk found in %s\n", path);
        fclose(f);
        return -1;
    }

    if (fmt.audio_format != 1 || fmt.num_channels != 1 || fmt.bits_per_sample != 16) {
        fprintf(stderr, "Only mono 16-bit PCM WAV is supported. Got format=%u channels=%u bits=%u\n",
                fmt.audio_format, fmt.num_channels, fmt.bits_per_sample);
        fclose(f);
        return -1;
    }

    wav->header_size = (size_t)data_payload_pos;
    wav->header = (unsigned char *)malloc(wav->header_size);
    if (!wav->header) {
        fclose(f);
        return -1;
    }
    if (fseek(f, 0, SEEK_SET) != 0 || fread(wav->header, 1, wav->header_size, f) != wav->header_size) {
        fprintf(stderr, "Failed to read WAV header\n");
        free_wav(wav);
        fclose(f);
        return -1;
    }

    wav->sample_count = data_size / sizeof(int16_t);
    wav->samples = (int16_t *)malloc(wav->sample_count * sizeof(int16_t));
    if (!wav->samples) {
        free_wav(wav);
        fclose(f);
        return -1;
    }
    if (fseek(f, data_payload_pos, SEEK_SET) != 0 ||
        fread(wav->samples, sizeof(int16_t), wav->sample_count, f) != wav->sample_count) {
        fprintf(stderr, "Failed to read WAV samples\n");
        free_wav(wav);
        fclose(f);
        return -1;
    }

    wav->fmt = fmt;
    wav->data_size = data_size;
    fclose(f);
    return 0;
}

static int write_wav(const char *path, const wav_data *in_wav, const int16_t *samples, size_t sample_count)
{
    FILE *f = NULL;
    unsigned char *header = NULL;
    uint32_t data_size;

    if (ensure_parent_dirs(path) != 0) {
        fprintf(stderr, "Failed to create output directory for %s: %s\n", path, strerror(errno));
        return -1;
    }

    f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "Failed to open output WAV %s: %s\n", path, strerror(errno));
        return -1;
    }

    data_size = (uint32_t)(sample_count * sizeof(int16_t));
    header = (unsigned char *)malloc(in_wav->header_size);
    if (!header) {
        fclose(f);
        return -1;
    }
    memcpy(header, in_wav->header, in_wav->header_size);
    if (in_wav->header_size >= 8) {
        write_le32(header + 4, (uint32_t)(in_wav->header_size - 8 + data_size));
    }
    if (in_wav->header_size >= 8) {
        write_le32(header + in_wav->header_size - 4, data_size);
    }

    if (fwrite(header, 1, in_wav->header_size, f) != in_wav->header_size ||
        fwrite(samples, sizeof(int16_t), sample_count, f) != sample_count) {
        fprintf(stderr, "Failed to write output WAV\n");
        free(header);
        fclose(f);
        return -1;
    }

    free(header);
    fclose(f);
    return 0;
}

#ifdef FIXED_POINT
#if (FIXED_POINT == 32)
#define SAMPLE_SHIFT 16
#elif (FIXED_POINT == 24)
#define SAMPLE_SHIFT 8
#else
#define SAMPLE_SHIFT 0
#endif

static int fixed_frame_shift(const int16_t *samples, size_t count)
{
#if (FIXED_POINT == 16)
    int max_abs = 0;
    int shift = 0;

    for (size_t i = 0; i < count; ++i) {
        int v = samples[i] == INT16_MIN ? 32768 : abs((int)samples[i]);
        if (v > max_abs) {
            max_abs = v;
        }
    }

    if (max_abs == 0) {
        return 0;
    }

    while (shift < 14 && ((int32_t)max_abs << (shift + 1)) <= INT16_MAX) {
        ++shift;
    }
    return shift;
#else
    (void)samples;
    (void)count;
    return 0;
#endif
}

static kiss_fft_scalar scalar_from_i16(int16_t sample, int frame_shift)
{
    int32_t v = ((int32_t)sample) << (SAMPLE_SHIFT + frame_shift);
    return (kiss_fft_scalar)v;
}

static int64_t round_shift_i64(int64_t v, int bits)
{
    int64_t offset;

    if (bits <= 0) {
        return v;
    }

    offset = (int64_t)1 << (bits - 1);
    if (v >= 0) {
        return (v + offset) >> bits;
    }
    return -(((-v) + offset) >> bits);
}

static int16_t scalar_to_i16_after_inverse(kiss_fft_scalar sample, int nfft, int frame_shift)
{
    int64_t v = (int64_t)sample * (int64_t)nfft;

    v = round_shift_i64(v, SAMPLE_SHIFT + frame_shift);
    if (v > 32767) v = 32767;
    if (v < -32768) v = -32768;
    return (int16_t)v;
}
#else
static int fixed_frame_shift(const int16_t *samples, size_t count)
{
    (void)samples;
    (void)count;
    return 0;
}

static kiss_fft_scalar scalar_from_i16(int16_t sample, int frame_shift)
{
    (void)frame_shift;
    return (kiss_fft_scalar)((double)sample / 32768.0);
}

static int16_t scalar_to_i16(kiss_fft_scalar sample)
{
    double scaled = (double)sample * 32768.0;
    long v;
    if (scaled >= 0.0) {
        v = (long)(scaled + 0.5);
    } else {
        v = (long)(scaled - 0.5);
    }
    if (v > 32767) v = 32767;
    if (v < -32768) v = -32768;
    return (int16_t)v;
}

static int16_t scalar_to_i16_after_inverse(kiss_fft_scalar sample, int nfft, int frame_shift)
{
    (void)frame_shift;
    return scalar_to_i16(sample / (kiss_fft_scalar)nfft);
}
#endif

static int process_wav_real(const app_options *opts, const wav_data *wav, int16_t **out_samples, int *frame_count, double *compute_ms)
{
    kiss_fftr_cfg cfg_fwd = NULL;
    kiss_fftr_cfg cfg_inv = NULL;
    kiss_fft_scalar *time_in = NULL;
    kiss_fft_scalar *time_out = NULL;
    kiss_fft_cpx *freq = NULL;
    int16_t *output = NULL;
    int frames;
    int n;
    double t0, t1;
    size_t pos = 0;

    n = opts->nfft;
    frames = (int)((wav->sample_count + (size_t)n - 1U) / (size_t)n);
    output = (int16_t *)calloc((size_t)frames * (size_t)n, sizeof(*output));
    time_in = (kiss_fft_scalar *)calloc((size_t)n, sizeof(*time_in));
    time_out = (kiss_fft_scalar *)calloc((size_t)n, sizeof(*time_out));
    freq = (kiss_fft_cpx *)calloc((size_t)(n / 2 + 1), sizeof(*freq));
    if (!output || !time_in || !time_out || !freq) {
        fprintf(stderr, "Failed to allocate processing buffers\n");
        free(output);
        free(time_in);
        free(time_out);
        free(freq);
        return -1;
    }

    cfg_fwd = kiss_fftr_alloc_with_strategy(n, 0, NULL, NULL, opts->strategy);
    cfg_inv = kiss_fftr_alloc_with_strategy(n, 1, NULL, NULL, opts->strategy);
    if (!cfg_fwd || !cfg_inv) {
        fprintf(stderr, "Failed to allocate FFT configs: nfft=%d strategy=%s\n", n, opts->strategy_name);
        free(output);
        free(time_in);
        free(time_out);
        free(freq);
        if (cfg_fwd) kiss_fftr_free(cfg_fwd);
        if (cfg_inv) kiss_fftr_free(cfg_inv);
        return -1;
    }

    t0 = now_ms();
    for (int frame = 0; frame < frames; ++frame) {
        size_t remaining = wav->sample_count - pos;
        int valid = remaining < (size_t)n ? (int)remaining : n;
        int frame_shift = fixed_frame_shift(wav->samples + pos, (size_t)valid);

        memset(time_in, 0, (size_t)n * sizeof(*time_in));
        memset(time_out, 0, (size_t)n * sizeof(*time_out));

        for (int i = 0; i < valid; ++i) {
            time_in[i] = scalar_from_i16(wav->samples[pos + (size_t)i], frame_shift);
        }
        pos += (size_t)valid;

        kiss_fftr(cfg_fwd, time_in, freq);
        kiss_fftri(cfg_inv, freq, time_out);

        for (int i = 0; i < valid; ++i) {
            output[(size_t)frame * (size_t)n + (size_t)i] =
                scalar_to_i16_after_inverse(time_out[i], n, frame_shift);
        }
    }
    t1 = now_ms();

    *out_samples = output;
    *frame_count = frames;
    *compute_ms = t1 - t0;

    free(time_in);
    free(time_out);
    free(freq);
    kiss_fftr_free(cfg_fwd);
    kiss_fftr_free(cfg_inv);
    return 0;
}

static int process_wav_complex(const app_options *opts, const wav_data *wav, int16_t **out_samples, int *frame_count, double *compute_ms)
{
    kiss_fft_cfg cfg_fwd = NULL;
    kiss_fft_cfg cfg_inv = NULL;
    kiss_fft_cpx *time_in = NULL;
    kiss_fft_cpx *time_out = NULL;
    kiss_fft_cpx *freq = NULL;
    int16_t *output = NULL;
    int frames;
    int n;
    double t0, t1;
    size_t pos = 0;

    n = opts->nfft;
    frames = (int)((wav->sample_count + (size_t)n - 1U) / (size_t)n);
    output = (int16_t *)calloc((size_t)frames * (size_t)n, sizeof(*output));
    time_in = (kiss_fft_cpx *)calloc((size_t)n, sizeof(*time_in));
    time_out = (kiss_fft_cpx *)calloc((size_t)n, sizeof(*time_out));
    freq = (kiss_fft_cpx *)calloc((size_t)n, sizeof(*freq));
    if (!output || !time_in || !time_out || !freq) {
        fprintf(stderr, "Failed to allocate complex processing buffers\n");
        free(output);
        free(time_in);
        free(time_out);
        free(freq);
        return -1;
    }

    cfg_fwd = kiss_fft_alloc_with_strategy(n, 0, NULL, NULL, opts->strategy);
    cfg_inv = kiss_fft_alloc_with_strategy(n, 1, NULL, NULL, opts->strategy);
    if (!cfg_fwd || !cfg_inv) {
        fprintf(stderr, "Failed to allocate complex FFT configs: nfft=%d strategy=%s\n", n, opts->strategy_name);
        free(output);
        free(time_in);
        free(time_out);
        free(freq);
        if (cfg_fwd) kiss_fft_free(cfg_fwd);
        if (cfg_inv) kiss_fft_free(cfg_inv);
        return -1;
    }

    t0 = now_ms();
    for (int frame = 0; frame < frames; ++frame) {
        size_t remaining = wav->sample_count - pos;
        int valid = remaining < (size_t)n ? (int)remaining : n;
        int frame_shift = fixed_frame_shift(wav->samples + pos, (size_t)valid);

        memset(time_in, 0, (size_t)n * sizeof(*time_in));
        memset(time_out, 0, (size_t)n * sizeof(*time_out));

        for (int i = 0; i < valid; ++i) {
            time_in[i].r = scalar_from_i16(wav->samples[pos + (size_t)i], frame_shift);
            time_in[i].i = 0;
        }
        pos += (size_t)valid;

        kiss_fft(cfg_fwd, time_in, freq);
        kiss_fft(cfg_inv, freq, time_out);

        for (int i = 0; i < valid; ++i) {
            output[(size_t)frame * (size_t)n + (size_t)i] =
                scalar_to_i16_after_inverse(time_out[i].r, n, frame_shift);
        }
    }
    t1 = now_ms();

    *out_samples = output;
    *frame_count = frames;
    *compute_ms = t1 - t0;

    free(time_in);
    free(time_out);
    free(freq);
    kiss_fft_free(cfg_fwd);
    kiss_fft_free(cfg_inv);
    return 0;
}

static int process_wav(const app_options *opts, const wav_data *wav, int16_t **out_samples, int *frame_count, double *compute_ms)
{
    if (opts->fft == FFT_KIND_COMPLEX) {
        return process_wav_complex(opts, wav, out_samples, frame_count, compute_ms);
    }
    return process_wav_real(opts, wav, out_samples, frame_count, compute_ms);
}

static audio_metrics compute_metrics(const int16_t *ref, const int16_t *test, size_t count)
{
    audio_metrics metrics;
    double abs_sum = 0.0;
    double err_power = 0.0;
    double sig_power = 0.0;
    int max_abs = 0;

    for (size_t i = 0; i < count; ++i) {
        int diff = (int)test[i] - (int)ref[i];
        int abs_diff = diff < 0 ? -diff : diff;
        if (abs_diff > max_abs) {
            max_abs = abs_diff;
        }
        abs_sum += (double)abs_diff;
        err_power += (double)diff * (double)diff;
        sig_power += (double)ref[i] * (double)ref[i];
    }

    metrics.max_abs_error = max_abs;
    metrics.mean_abs_error = count > 0 ? abs_sum / (double)count : 0.0;
    metrics.rms_error = count > 0 ? sqrt(err_power / (double)count) : 0.0;
    if (err_power <= 0.0) {
        metrics.snr_db = INFINITY;
    } else {
        metrics.snr_db = 10.0 * log10(sig_power / err_power);
    }
    return metrics;
}

int main(int argc, char **argv)
{
    app_options opts;
    wav_data wav;
    int16_t *out_samples = NULL;
    audio_metrics metrics;
    int frames = 0;
    double compute_ms = 0.0;
    int rc = 0;

    if (parse_options(argc, argv, &opts) != 0) {
        return 2;
    }

    if (read_wav(opts.input_path, &wav) != 0) {
        return 3;
    }

    if (process_wav(&opts, &wav, &out_samples, &frames, &compute_ms) != 0) {
        free_wav(&wav);
        return 4;
    }

    if (write_wav(opts.output_path, &wav, out_samples, wav.sample_count) != 0) {
        rc = 5;
    }

    metrics = compute_metrics(wav.samples, out_samples, wav.sample_count);

    printf("kissfft_audio_fft\n");
    printf("dtype=%s\n", BENCH_DTYPE);
    printf("input=%s\n", opts.input_path);
    printf("output=%s\n", opts.output_path);
    printf("fft=%s\n", opts.fft_name);
    printf("sample_rate=%u\n", wav.fmt.sample_rate);
    printf("channels=%u\n", wav.fmt.num_channels);
    printf("bits_per_sample=%u\n", wav.fmt.bits_per_sample);
    printf("samples=%zu\n", wav.sample_count);
    printf("nfft=%d\n", opts.nfft);
    printf("frames=%d\n", frames);
    printf("strategy=%s\n", opts.strategy_name);
    printf("compute_ms=%.3f\n", compute_ms);
    printf("per_frame_us=%.3f\n", compute_ms * 1000.0 / (double)frames);
    printf("audio_seconds=%.3f\n", (double)wav.sample_count / (double)wav.fmt.sample_rate);
    printf("max_abs_error=%d\n", metrics.max_abs_error);
    printf("mean_abs_error=%.6f\n", metrics.mean_abs_error);
    printf("rms_error=%.6f\n", metrics.rms_error);
    printf("snr_db=%.3f\n", metrics.snr_db);

    free(out_samples);
    free_wav(&wav);
    return rc;
}
