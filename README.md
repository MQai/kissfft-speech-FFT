# KISS FFT Speech Audio FFT Experiments

This project tests the KISS FFT forward/inverse FFT path on speech-style audio. It reads `test.wav`, processes the audio frame by frame with either real FFT or complex FFT, and writes a reconstructed WAV file:

```text
Real FFT path:    PCM -> kiss_fftr() -> kiss_fftri() -> PCM
Complex FFT path: PCM -> kiss_fft()  -> kiss_fft()   -> PCM
```

The output WAV can be listened to directly, while the program also prints timing and reconstruction-error metrics.

Chinese documentation: [README.zh-CN.md](README.zh-CN.md)

## Goals

- Validate FFT forward/inverse processing using a real WAV file.
- Compare `kiss_fftr` real FFT and `kiss_fft` complex FFT for audio reconstruction and runtime.
- Compare KISS FFT's default `mixed-radix` path with experimental pure `radix-2` and pure `radix-4` paths.
- Keep common KISS FFT data paths: `float`, `double`, `Q15`, and `Q31`.
- Add the experimental `Q1.23` fixed-point path.

## Layout

```text
kissfft-speech-FFT/
├── Makefile
├── README.md
├── README.zh-CN.md
├── examples/
│   └── main_audio_FFT.c
├── src/
│   ├── _kiss_fft_guts.h
│   ├── kiss_fft.c
│   ├── kiss_fft.h
│   ├── kiss_fft_log.h
│   ├── kiss_fftr.c
│   └── kiss_fftr.h
└── test.wav
```

`src/` contains the KISS FFT source code. `examples/main_audio_FFT.c` is the audio FFT roundtrip test entry point.

## Input Audio

The current tool supports:

```text
WAV
PCM
mono
16-bit
```

Default input:

```text
test.wav
```

## Data Types

The Makefile builds five audio test binaries:

```text
build/real_float    default floating-point path, kiss_fft_scalar is float
build/real_double   floating-point path, kiss_fft_scalar is double
build/real_q15      FIXED_POINT=16, Q15, stored as int16_t
build/real_q31      FIXED_POINT=32, Q31, stored as int32_t
build/real_q1_23    FIXED_POINT=24, Q1.23, stored as int32_t, 1 sign bit + 23 fractional bits
```

`float`, `double`, `Q15`, and `Q31` are common KISS FFT data paths. `Q1.23` is an experimental fixed-point path for speech experiments.

Q15 needs special care with dynamic range. KISS FFT applies scaling inside fixed-point butterflies, so low-level PCM samples can lose too many low bits if they are passed directly as int16 Q15 values. The test program applies a per-frame power-of-two left shift for Q15 input and restores the same shift after IFFT. Q31 and Q1.23 keep more fractional bits and do not need this step.

## FFT Paths

Each binary supports two FFT paths:

```text
real      uses kiss_fftr/kiss_fftri, suitable for real-valued speech PCM
complex   uses kiss_fft/kiss_fft, stores PCM in the complex real part and sets imag to 0
```

## Strategies

Each binary supports three strategies:

```text
mixed   KISS FFT's default mixed-radix strategy
radix2  experimental path: force pure radix-2 factorization
radix4  experimental path: force pure radix-4 factorization
```

Pure `radix2` and pure `radix4` both have size constraints. The program does not hide these constraints; if a combination is invalid, KISS FFT reports the error directly.

```text
complex + radix2: NFFT must be a power of 2
complex + radix4: NFFT must be a power of 4
real + radix2:    NFFT must be a power of 2
real + radix4:    NFFT/2 must be a power of 4
```

For the default `NFFT=512`:

```text
real + radix4: internal complex FFT size is 256, and 256 = 4^4, so it can run
complex + radix4: complex FFT size is 512, and 512 is not a power of 4, so it reports an error
```

## Build

```sh
make
```

Binaries are generated under `build/`:

```text
build/real_float
build/real_double
build/real_q15
build/real_q31
build/real_q1_23
```

Clean build artifacts and output audio:

```sh
make clean
```

## Run One Experiment

Example: `Q1.23`, 512-point real FFT, `radix4` strategy:

```sh
./build/real_q1_23 --input test.wav --output output/q1_23_real_radix4.wav --nfft 512 --fft real --strategy radix4
```

Example: floating-point complex FFT with the default mixed strategy:

```sh
./build/real_float --input test.wav --output output/float_complex_mixed.wav --nfft 512 --fft complex --strategy mixed
```

After running, listen to the output WAV to check whether the FFT/IFFT roundtrip sounds correct.

## Batch Run

```sh
make bench
```

This command tries to generate output WAV files for 5 data types, 2 FFT paths, and 3 strategies:

```text
output/real_float_real_mixed.wav
output/real_float_complex_mixed.wav
output/real_float_real_radix2.wav
output/real_float_complex_radix2.wav
...
output/real_q1_23_real_radix4.wav
output/real_q1_23_complex_radix4.wav
```

If a combination does not satisfy the size constraints, such as `complex + radix4` with `NFFT=512`, the program prints an error and stops. Change `NFFT` or run a valid combination directly.

Run only mixed:

```sh
make bench-mixed
```

Run only radix-2:

```sh
make bench-radix2
```

Run only radix-4:

```sh
make bench-radix4
```

Override Makefile variables:

```sh
make bench INPUT=test.wav OUT_DIR=output NFFT=512
```

## Options

```text
--input PATH              input WAV, default test.wav
--output PATH             output WAV, default out.wav
--nfft N                  FFT size, default 512; must be even for the real path
--fft real|complex        real uses kiss_fftr; complex uses kiss_fft
--strategy mixed|radix2|radix4
```

## Output

Example:

```text
kissfft_audio_fft
dtype=q1.23
input=test.wav
output=output/real_q1_23_real_radix4.wav
fft=real
sample_rate=16000
channels=1
bits_per_sample=16
samples=611200
nfft=512
frames=1194
strategy=radix4
compute_ms=18.500
per_frame_us=15.494
audio_seconds=38.200
max_abs_error=0
mean_abs_error=0.000000
rms_error=0.000000
snr_db=inf
```

Field meaning:

```text
compute_ms        total compute time for FFT + IFFT over the full audio
per_frame_us      average compute time per frame
audio_seconds     input audio duration
frames            processed frame count, based on nfft
max_abs_error     maximum absolute error of output audio versus input audio
mean_abs_error    mean absolute error
rms_error         RMS error
snr_db            SNR computed from input signal and reconstruction error
```

## Scope

This is a minimal forward/inverse FFT verification tool. It does not apply a window, frequency-domain processing, or overlap-add. It splits audio sequentially by `NFFT`; the final partial frame is zero-padded for processing, but the output WAV keeps the original sample count.

Because the spectrum is not modified after the forward FFT, the output should be close to the input. Floating-point paths are mainly affected by floating-point rounding. Fixed-point paths are also affected by fixed-point scaling and quantization.
