CC ?= gcc
CFLAGS ?= -O3 -funroll-loops -Wall

all: miner miner-avx2 simd

# Full native build (uses AVX-512 engine if host supports it at compile time).
# Only run on a CPU matching the build host.
miner: miner.c bsf1.h bsf1_simd.h
	$(CC) $(CFLAGS) -march=native -o $@ miner.c -lpthread

# Portable AVX2 build for Modal CPU containers (check /proc/cpuinfo for avx2).
miner-avx2: miner.c bsf1.h bsf1_simd.h
	$(CC) $(CFLAGS) -mavx2 -mbmi2 -o $@ miner.c -lpthread

simd: simd.c bsf1.h bsf1_simd.h
	$(CC) $(CFLAGS) -march=native -o $@ simd.c

interleave: interleave.c bsf1.h
	$(CC) $(CFLAGS) -march=native -o $@ interleave.c

test: miner
	./miner selftest
	node crosscheck.mjs ./miner

bench: miner
	./miner bench 5 1 0
	./miner bench 5 1 8
	./miner bench 5 1 16

cuda:
	nvcc -O3 -arch=sm_90 -o cuda/miner_cuda cuda/miner.cu

clean:
	rm -f miner miner-avx2 simd interleave cuda/miner_cuda
