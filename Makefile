SRC_DIR := src
EXAMPLE_DIR := examples
BUILD_DIR := build

CC ?= cc
CSTD ?= -std=c99
CFLAGS ?= -O3 -Wall -Wextra -ffast-math -fomit-frame-pointer
CPPFLAGS ?=
LDFLAGS ?=
LDLIBS ?= -lm

NFFT ?= 512
INPUT ?= test.wav
OUT_DIR ?= output

KISS_SRC := $(SRC_DIR)/kiss_fft.c $(SRC_DIR)/kiss_fftr.c
BENCH_SRC := $(EXAMPLE_DIR)/main_audio_FFT.c

BINS := \
	$(BUILD_DIR)/real_float \
	$(BUILD_DIR)/real_double \
	$(BUILD_DIR)/real_q15 \
	$(BUILD_DIR)/real_q31 \
	$(BUILD_DIR)/real_q1_23

COMMON_FLAGS := $(CSTD) $(CFLAGS) $(CPPFLAGS) -I$(SRC_DIR)

.PHONY: all clean bench bench-mixed bench-radix2 bench-radix4

all: $(BINS)

$(BUILD_DIR):
	mkdir -p $@

$(OUT_DIR):
	mkdir -p $@

$(BUILD_DIR)/real_float: $(BENCH_SRC) $(KISS_SRC) | $(BUILD_DIR)
	$(CC) $(COMMON_FLAGS) -DBENCH_DTYPE=\"float\" $^ $(LDFLAGS) $(LDLIBS) -o $@

$(BUILD_DIR)/real_double: $(BENCH_SRC) $(KISS_SRC) | $(BUILD_DIR)
	$(CC) $(COMMON_FLAGS) -Dkiss_fft_scalar=double -DBENCH_DTYPE=\"double\" $^ $(LDFLAGS) $(LDLIBS) -o $@

$(BUILD_DIR)/real_q15: $(BENCH_SRC) $(KISS_SRC) | $(BUILD_DIR)
	$(CC) $(COMMON_FLAGS) -DFIXED_POINT=16 -DBENCH_DTYPE=\"q15\" $^ $(LDFLAGS) $(LDLIBS) -o $@

$(BUILD_DIR)/real_q31: $(BENCH_SRC) $(KISS_SRC) | $(BUILD_DIR)
	$(CC) $(COMMON_FLAGS) -DFIXED_POINT=32 -DBENCH_DTYPE=\"q31\" $^ $(LDFLAGS) $(LDLIBS) -o $@

$(BUILD_DIR)/real_q1_23: $(BENCH_SRC) $(KISS_SRC) | $(BUILD_DIR)
	$(CC) $(COMMON_FLAGS) -DFIXED_POINT=24 -DBENCH_DTYPE=\"q1.23\" $^ $(LDFLAGS) $(LDLIBS) -o $@

bench: all | $(OUT_DIR)
	@for strategy in mixed radix2 radix4; do \
		echo "===== strategy=$$strategy ====="; \
		for bin in $(BINS); do \
			name=$$(basename $$bin); \
			for fft in real complex; do \
				out="$(OUT_DIR)/$${name}_$${fft}_$${strategy}.wav"; \
				echo "--- $$bin $$fft -> $$out ---"; \
				$$bin --input $(INPUT) --output $$out --nfft $(NFFT) --fft $$fft --strategy $$strategy || exit $$?; \
			done; \
		done; \
	done

bench-mixed: all | $(OUT_DIR)
	@for bin in $(BINS); do \
		name=$$(basename $$bin); \
		for fft in real complex; do \
			out="$(OUT_DIR)/$${name}_$${fft}_mixed.wav"; \
			echo "--- $$bin $$fft -> $$out ---"; \
			$$bin --input $(INPUT) --output $$out --nfft $(NFFT) --fft $$fft --strategy mixed || exit $$?; \
		done; \
	done

bench-radix2: all | $(OUT_DIR)
	@for bin in $(BINS); do \
		name=$$(basename $$bin); \
		for fft in real complex; do \
			out="$(OUT_DIR)/$${name}_$${fft}_radix2.wav"; \
			echo "--- $$bin $$fft -> $$out ---"; \
			$$bin --input $(INPUT) --output $$out --nfft $(NFFT) --fft $$fft --strategy radix2 || exit $$?; \
		done; \
	done

bench-radix4: all | $(OUT_DIR)
	@for bin in $(BINS); do \
		name=$$(basename $$bin); \
		for fft in real complex; do \
			out="$(OUT_DIR)/$${name}_$${fft}_radix4.wav"; \
			echo "--- $$bin $$fft -> $$out ---"; \
			$$bin --input $(INPUT) --output $$out --nfft $(NFFT) --fft $$fft --strategy radix4 || exit $$?; \
		done; \
	done

clean:
	rm -rf $(BUILD_DIR) $(OUT_DIR)
