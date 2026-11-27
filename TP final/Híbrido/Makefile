CUDA_HOME ?= /netusr/cuda-13.4
NVCC      ?= $(CUDA_HOME)/bin/nvcc
CC        := gcc
MPICC     ?= mpicc
ARCH      ?= -arch=native

CFLAGS  := -O3 -Wall -fopenmp
NVFLAGS := -O3 $(ARCH)
LDLIBS  := -L$(CUDA_HOME)/lib64 -Wl,-rpath,$(CUDA_HOME)/lib64 -lcudart -lstdc++ -lm

all: difusion_hibrido

difusion_hibrido: call_gpus.o omp_source.o comun.o cuda_source.o
	$(CC) $(CFLAGS) $^ -o $@ $(LDLIBS)

difusion_mpi: main_mpi.o omp_source.o comun.o cuda_source.o
	$(MPICC) $(CFLAGS) $^ -o $@ $(LDLIBS)

cuda_source.o: difusion_calor_cuda_streams_hibrido.cu cuda_source.h difusion.h
	$(NVCC) $(NVFLAGS) -c $< -o $@

main_mpi.o: main_mpi.c comun.h cuda_source.h omp_source.h
	$(MPICC) $(CFLAGS) -c $< -o $@

call_gpus.o: call_gpus.c comun.h cuda_source.h omp_source.h
omp_source.o: omp_source.c omp_source.h cuda_source.h difusion.h
comun.o: comun.c comun.h difusion.h

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f *.o difusion_hibrido difusion_mpi

.PHONY: all clean
