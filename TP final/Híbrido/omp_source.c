#include "omp_source.h"

#include <omp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cuda_source.h"
#include "difusion.h"

#define REPETICIONES_PERFIL 3

static void core_function(const float *h_entrada, float *h_salida, int N,
                          int fila_inicio, int filas) {
  int distancia = distancia_fuentes(N);

  for (int f = 0; f < filas; f++) {
    int fila = fila_inicio + f;
    const float *centro = h_entrada + (size_t)f * N;
    float *nueva = h_salida + (size_t)f * N;

    if (fila == 0 || fila == N - 1) {
      memcpy(nueva, centro, N * sizeof(float));
      continue;
    }

    nueva[0] = centro[0];
    nueva[N - 1] = centro[N - 1];
    for (int col = 1; col < N - 1; col++)
      nueva[col] = nueva_temperatura(col, fila, N, distancia, centro[col],
                                     centro[col - N], centro[col + N],
                                     centro[col - 1], centro[col + 1]);
  }
}

void omp_function(const float *h_entrada, float *h_salida, int N,
                  int fila_inicio, int filas, int T, float R, int hilosXBloque,
                  reparto *info) {
  int deviceCount = cuda_deviceCount();
  int cores = T - deviceCount;

  int filas_cpu = (int)(R * filas + 0.5f);
  if (deviceCount == 0)
    filas_cpu = filas;
  if (cores <= 0)
    filas_cpu = 0;
  int m = filas - filas_cpu;

  double t_gpu = 0.0, t_cpu = 0.0;
  int hilos_creados = T;

#pragma omp parallel num_threads(T) reduction(max : t_gpu, t_cpu)
  {
    int tid = omp_get_thread_num();
    double t = omp_get_wtime();

    if (tid < deviceCount) {
      int desde = m * tid / deviceCount;
      int hasta = m * (tid + 1) / deviceCount;
      const float *d_datos_entrada = h_entrada + (size_t)desde * N;
      float *d_datos_salida = h_salida + (size_t)desde * N;
      cuda_function(tid, d_datos_entrada, d_datos_salida, N,
                    fila_inicio + desde, hasta - desde, hilosXBloque);
      t_gpu = omp_get_wtime() - t;
    } else {
      int core = tid - deviceCount;
      int desde = m + filas_cpu * core / cores;
      int hasta = m + filas_cpu * (core + 1) / cores;
      core_function(h_entrada + (size_t)desde * N, h_salida + (size_t)desde * N,
                    N, fila_inicio + desde, hasta - desde);
      t_cpu = omp_get_wtime() - t;
    }

    if (tid == 0)
      hilos_creados = omp_get_num_threads();
  }

  if (hilos_creados != T) {
    fprintf(stderr, "Error: OpenMP creó %d hilos en lugar de %d.\n",
            hilos_creados, T);
    exit(EXIT_FAILURE);
  }

  if (info != NULL) {
    info->filas_gpu = m;
    info->filas_cpu = filas_cpu;
    info->t_gpu = t_gpu;
    info->t_cpu = t_cpu;
  }
}

static double medir(const float *h_entrada, float *h_salida, int N,
                    int fila_inicio, int filas, int T, float R,
                    int hilosXBloque) {
  double mejor = 0.0;
  for (int i = 0; i < REPETICIONES_PERFIL; i++) {
    double t = omp_get_wtime();
    omp_function(h_entrada, h_salida, N, fila_inicio, filas, T, R,
                 hilosXBloque, NULL);
    t = omp_get_wtime() - t;
    if (i == 0 || t < mejor)
      mejor = t;
  }
  return mejor;
}

float omp_perfilar(const float *h_entrada, float *h_salida, int N,
                   int fila_inicio, int filas, int T, int hilosXBloque,
                   double *t_cpu, double *t_gpu) {
  int deviceCount = cuda_deviceCount();
  *t_gpu = 0.0;
  *t_cpu = 0.0;

  if (deviceCount == 0)
    return 1.0f;
  if (T <= deviceCount)
    return 0.0f;

  *t_gpu = medir(h_entrada, h_salida, N, fila_inicio, filas, T, 0.0f,
                 hilosXBloque);
  *t_cpu = medir(h_entrada, h_salida, N, fila_inicio, filas, T, 1.0f,
                 hilosXBloque);
  return (float)(*t_gpu / (*t_cpu + *t_gpu));
}
