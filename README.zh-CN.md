# KISS FFT 语音 FFT 音频实验工程

本项目用于测试 KISS FFT 在语音音频上的正逆 FFT 处理链路。程序读取 `test.wav`，按帧执行实数 FFT 或复数 FFT，再输出还原后的 WAV 文件：

```text
实数 FFT 路径：PCM -> kiss_fftr() -> kiss_fftri() -> PCM
复数 FFT 路径：PCM -> kiss_fft()  -> kiss_fft()   -> PCM
```

输出音频可以直接试听，用来判断正逆变换后的声音是否正常；同时程序会打印总耗时、单帧耗时和重建误差指标。

## 实验目标

- 使用真实 WAV 音频验证 FFT 正逆变换链路。
- 对比 `kiss_fftr` 实数 FFT 和 `kiss_fft` 复数 FFT 的音频还原与运行耗时。
- 对比 KISS FFT 默认 `mixed-radix`、实验扩展的纯 `radix-2`、实验扩展的纯 `radix-4` 三种分解策略。
- 保留 KISS FFT 常见数据类型路径：`float`、`double`、`Q15`、`Q31`。
- 增加 `Q1.23` 定点实验路径。

## 目录结构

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

`src/` 中是 KISS FFT 源码。`examples/main_audio_FFT.c` 是音频 FFT 正逆变换测试入口。

## 输入音频要求

当前工具支持：

```text
WAV
PCM
mono
16-bit
```

默认输入文件：

```text
test.wav
```

## 数据类型

Makefile 会生成 5 个音频测试程序：

```text
build/real_float    默认浮点路径，kiss_fft_scalar 为 float
build/real_double   浮点路径，kiss_fft_scalar 为 double
build/real_q15      FIXED_POINT=16，Q15，int16_t 存储
build/real_q31      FIXED_POINT=32，Q31，int32_t 存储
build/real_q1_23    FIXED_POINT=24，Q1.23，int32_t 存储，1 位符号位 + 23 位小数位
```

其中 `float`、`double`、`Q15`、`Q31` 是 KISS FFT 常见数据类型路径；`Q1.23` 是用于语音定点实验的扩展路径。

Q15 路径需要特别注意动态范围。KISS FFT 的定点实现会在 butterfly 中做缩放，低幅度 PCM 如果直接以 int16 值进入 Q15 FFT，逆变换后低位信息容易被截断。测试程序会对 Q15 输入按帧做 2 的整数次幂动态左移，IFFT 后再按相同 shift 还原；Q31 和 Q1.23 由于保留了更多小数位，不需要这一步。

## FFT 路径

每个程序都支持两种 FFT 路径：

```text
real      使用 kiss_fftr/kiss_fftri，适合语音 PCM 这类实数输入
complex   使用 kiss_fft/kiss_fft，把 PCM 放入复数实部，虚部补 0
```

## 策略类型

每个程序都支持三种策略：

```text
mixed   KISS FFT 默认 mixed-radix 策略
radix2  实验扩展：强制纯 radix-2 分解
radix4  实验扩展：强制纯 radix-4 分解
```

纯 `radix2` 和纯 `radix4` 都对点数有限制。程序不会隐藏这些限制；如果组合不满足条件，KISS FFT 会直接报错，便于观察不同路径的约束。

```text
complex + radix2：要求 NFFT 是 2 的整数次幂
complex + radix4：要求 NFFT 是 4 的整数次幂
real + radix2：要求 NFFT 是 2 的整数次幂
real + radix4：要求 NFFT/2 是 4 的整数次幂
```

例如默认 `NFFT=512` 时：

```text
real + radix4：内部复数 FFT 长度是 256，256 = 4^4，可以运行
complex + radix4：复数 FFT 长度是 512，512 不是 4 的整数次幂，会报错
```

## 编译

```sh
make
```

生成的可执行文件位于 `build/`：

```text
build/real_float
build/real_double
build/real_q15
build/real_q31
build/real_q1_23
```

清理编译产物和输出音频：

```sh
make clean
```

## 运行单个实验

测试 `Q1.23`、512 点实数 FFT、`radix4` 策略：

```sh
./build/real_q1_23 --input test.wav --output output/q1_23_real_radix4.wav --nfft 512 --fft real --strategy radix4
```

测试浮点复数 FFT 的默认 mixed 策略：

```sh
./build/real_float --input test.wav --output output/float_complex_mixed.wav --nfft 512 --fft complex --strategy mixed
```

运行后可以直接试听输出 WAV，判断正逆变换链路是否还原正常。

## 批量运行

```sh
make bench
```

该命令会尝试为 5 种数据类型、2 种 FFT 路径和 3 种策略生成输出 WAV：

```text
output/real_float_real_mixed.wav
output/real_float_complex_mixed.wav
output/real_float_real_radix2.wav
output/real_float_complex_radix2.wav
...
output/real_q1_23_real_radix4.wav
output/real_q1_23_complex_radix4.wav
```

如果某个组合不满足点数约束，例如 `NFFT=512` 下的 `complex + radix4`，程序会打印错误并停止。可以修改 `NFFT` 或单独运行有效组合。

只运行 mixed：

```sh
make bench-mixed
```

只运行 radix-2：

```sh
make bench-radix2
```

只运行 radix-4：

```sh
make bench-radix4
```

可以通过 Makefile 变量修改参数：

```sh
make bench INPUT=test.wav OUT_DIR=output NFFT=512
```

## 参数说明

```text
--input PATH              输入 WAV，默认 test.wav
--output PATH             输出 WAV，默认 out.wav
--nfft N                  FFT 点数，默认 512；使用 real 路径时必须为偶数
--fft real|complex        real 使用 kiss_fftr，complex 使用 kiss_fft
--strategy mixed|radix2|radix4
```

## 输出字段

示例输出：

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

字段含义：

```text
compute_ms        对整段音频执行 FFT + IFFT 的总计算耗时
per_frame_us      每帧平均计算耗时
audio_seconds     输入音频时长
frames            按 nfft 切分后的处理帧数
max_abs_error     输出音频相对输入音频的最大绝对误差
mean_abs_error    平均绝对误差
rms_error         RMS 误差
snr_db            基于输入和误差计算的信噪比
```

## 实验边界

当前工具是最小正逆变换验证工具，不做加窗、频域处理和 overlap-add。它按 `NFFT` 对音频顺序分块，不足一帧的尾部补零参与计算，但输出仍保持原始样本数。

由于正向 FFT 后没有修改频谱，理论上输出音频应接近输入音频。浮点路径主要受浮点舍入影响；定点路径还会受到定点缩放和量化误差影响。
