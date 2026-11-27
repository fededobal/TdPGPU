#include <cuda_runtime.h>
#include <stdio.h>
#include <stdlib.h>

#include "cuda_source.h"
#include "difusion.h"

#define STREAMS 5
#define MAX_GPUS 8

#define HANDLE_ERROR(err) (HandleError(err, __FILE__, __LINE__))
static void HandleError(cudaError_t err, const char *file, int line) {
  if (err != cudaSuccess) {
    printf("%s in %s at line %d\n", cudaGetErrorString(err), file, line);
    exit(EXIT_FAILURE);
  }
}

typedef struct {
  bool listo;
  size_t capacidad;
  float *d_entrada;
  float *d_salida;
  cudaStream_t streams[STREAMS];
  cudaEvent_t copia_lista[STREAMS];
} recursos_gpu;

static recursos_gpu gpus[MAX_GPUS];

__global__ void difusion(const float *d_entrada, float *d_salida, int N,
                         int distancia, int fila_inicio, int filas) {
  extern __shared__ float tile[];

  int ancho_bloque = blockDim.x;
  int alto_bloque = blockDim.y;
  int col_bloque = threadIdx.x;
  int fila_bloque = threadIdx.y;

  int col = blockIdx.x * ancho_bloque + col_bloque;
  int fila_banda = blockIdx.y * alto_bloque + fila_bloque;
  int fila = fila_inicio + fila_banda;
  int idx = fila_banda * N + col;

  int ancho_tile = ancho_bloque + 2;
  int col_tile = col_bloque + 1;
  int fila_tile = fila_bloque + 1;

  bool activo = col < N && fila_banda < filas;
  if (activo) {
    tile[fila_tile * ancho_tile + col_tile] = d_entrada[idx];

    if (fila_bloque == 0 && fila > 0)
      tile[0 * ancho_tile + col_tile] = d_entrada[idx - N];
    if ((fila_bloque == alto_bloque - 1 || fila_banda == filas - 1) &&
        fila < N - 1)
      tile[(fila_tile + 1) * ancho_tile + col_tile] = d_entrada[idx + N];
    if (col_bloque == 0 && col > 0)
      tile[fila_tile * ancho_tile + 0] = d_entrada[idx - 1];
    if (col_bloque == ancho_bloque - 1 && col < N - 1)
      tile[fila_tile * ancho_tile + (ancho_bloque + 1)] = d_entrada[idx + 1];
  }

  __syncthreads();

  if (activo) {
    float centro = tile[fila_tile * ancho_tile + col_tile];
    bool frontera = col == 0 || col == N - 1 || fila == 0 || fila == N - 1;

    if (frontera) {
      d_salida[idx] = centro;
    } else {
      float arriba = tile[(fila_tile - 1) * ancho_tile + col_tile];
      float abajo = tile[(fila_tile + 1) * ancho_tile + col_tile];
      float izq = tile[fila_tile * ancho_tile + (col_tile - 1)];
      float der = tile[fila_tile * ancho_tile + (col_tile + 1)];
      d_salida[idx] = nueva_temperatura(col, fila, N, distancia, centro,
                                        arriba, abajo, izq, der);
    }
  }
}

static recursos_gpu *preparar_recursos(int gpuID, size_t celdas) {
  recursos_gpu *g = &gpus[gpuID];

  if (!g->listo) {
    for (int i = 0; i < STREAMS; i++) {
      HANDLE_ERROR(cudaStreamCreate(&g->streams[i]));
      HANDLE_ERROR(
          cudaEventCreateWithFlags(&g->copia_lista[i], cudaEventDisableTiming));
    }
    g->listo = true;
  }

  if (g->capacidad < celdas) {
    if (g->capacidad > 0) {
      HANDLE_ERROR(cudaFree(g->d_entrada));
      HANDLE_ERROR(cudaFree(g->d_salida));
    }
    HANDLE_ERROR(cudaMalloc(&g->d_entrada, celdas * sizeof(float)));
    HANDLE_ERROR(cudaMalloc(&g->d_salida, celdas * sizeof(float)));
    g->capacidad = celdas;
  }
  return g;
}

extern "C" void cuda_function(int gpuID, const float *h_entrada,
                              float *h_salida, int N, int fila_inicio,
                              int filas, int hilosXBloque) {
  if (filas <= 0)
    return;

  HANDLE_ERROR(cudaSetDevice(gpuID));
  recursos_gpu *g = preparar_recursos(gpuID, (size_t)(filas + 2) * N);

  int halo_arriba = fila_inicio > 0;
  int halo_abajo = fila_inicio + filas < N;
  float *d_banda = g->d_entrada + (size_t)halo_arriba * N;

  int distancia = distancia_fuentes(N);
  dim3 bloque(ANCHO_BLOQUE, hilosXBloque / ANCHO_BLOQUE);
  size_t bytes_compartidos = (bloque.x + 2) * (bloque.y + 2) * sizeof(float);
  int nStreams = filas < STREAMS ? filas : STREAMS;

  for (int i = 0; i < nStreams; i++) {
    int desde = i * filas / nStreams - (i == 0 ? halo_arriba : 0);
    int hasta = (i + 1) * filas / nStreams +
                (i == nStreams - 1 ? halo_abajo : 0);
    HANDLE_ERROR(cudaMemcpyAsync(
        d_banda + (ptrdiff_t)desde * N, h_entrada + (ptrdiff_t)desde * N,
        (size_t)(hasta - desde) * N * sizeof(float), cudaMemcpyHostToDevice,
        g->streams[i]));
    HANDLE_ERROR(cudaEventRecord(g->copia_lista[i], g->streams[i]));
  }

  for (int i = 0; i < nStreams; i++) {
    int desde = i * filas / nStreams;
    int hasta = (i + 1) * filas / nStreams;
    size_t offset = (size_t)desde * N;
    dim3 grid((N + bloque.x - 1) / bloque.x,
              (hasta - desde + bloque.y - 1) / bloque.y);

    if (i > 0)
      HANDLE_ERROR(cudaStreamWaitEvent(g->streams[i], g->copia_lista[i - 1], 0));
    if (i < nStreams - 1)
      HANDLE_ERROR(cudaStreamWaitEvent(g->streams[i], g->copia_lista[i + 1], 0));

    difusion<<<grid, bloque, bytes_compartidos, g->streams[i]>>>(
        d_banda + offset, g->d_salida + offset, N, distancia,
        fila_inicio + desde, hasta - desde);
    HANDLE_ERROR(cudaPeekAtLastError());

    HANDLE_ERROR(cudaMemcpyAsync(h_salida + offset, g->d_salida + offset,
                                 (size_t)(hasta - desde) * N * sizeof(float),
                                 cudaMemcpyDeviceToHost, g->streams[i]));
  }

  HANDLE_ERROR(cudaDeviceSynchronize());
}

extern "C" int cuda_deviceCount(void) {
  int nDevices = 0;
  if (cudaGetDeviceCount(&nDevices) != cudaSuccess) {
    cudaGetLastError();
    return 0;
  }
  return nDevices < MAX_GPUS ? nDevices : MAX_GPUS;
}

extern "C" void cuda_inicializar(void) {
  int nDevices = cuda_deviceCount();
  for (int i = 0; i < nDevices; i++) {
    HANDLE_ERROR(cudaSetDevice(i));
    HANDLE_ERROR(cudaFree(0));
  }
}

extern "C" void cuda_finalizar(void) {
  for (int id = 0; id < MAX_GPUS; id++) {
    recursos_gpu *g = &gpus[id];
    if (!g->listo)
      continue;
    HANDLE_ERROR(cudaSetDevice(id));
    for (int i = 0; i < STREAMS; i++) {
      HANDLE_ERROR(cudaStreamDestroy(g->streams[i]));
      HANDLE_ERROR(cudaEventDestroy(g->copia_lista[i]));
    }
    if (g->capacidad > 0) {
      HANDLE_ERROR(cudaFree(g->d_entrada));
      HANDLE_ERROR(cudaFree(g->d_salida));
    }
    g->listo = false;
    g->capacidad = 0;
  }
}

extern "C" float *cuda_reservar_host(size_t bytes) {
  float *h_datos = NULL;
  if (cuda_deviceCount() > 0)
    HANDLE_ERROR(cudaHostAlloc((void **)&h_datos, bytes, cudaHostAllocPortable));
  else
    h_datos = (float *)malloc(bytes);
  return h_datos;
}

extern "C" void cuda_liberar_host(float *h_datos) {
  if (cuda_deviceCount() > 0)
    HANDLE_ERROR(cudaFreeHost(h_datos));
  else
    free(h_datos);
}
