#include "comun.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include "difusion.h"

bool validar_parametros(int argc, char *argv[], parametros *p, bool imprimir) {
  if (argc < 5) {
    if (imprimir) {
      printf("Se necesitan al menos 4 parámetros:\n");
      printf("    programa <N> <Pasos de simulación> <hilos por bloque> "
             "<hilos OpenMP T> [R]\n");
      printf("    R: proporción de filas para los cores de la CPU (0 a 1). "
             "Si no se pasa, se calcula con profiling.\n");
    }
    return false;
  }

  p->N = atoi(argv[1]);
  p->pasos = atoi(argv[2]);
  p->hilosXBloque = atoi(argv[3]);
  p->T = atoi(argv[4]);
  p->R_dado = argc > 5;
  p->R = p->R_dado ? strtof(argv[5], NULL) : 0.0f;

  const char *error = NULL;
  if (!(p->N > 0 && (p->N & (p->N - 1)) == 0))
    error = "N debe ser potencia de 2.";
  else if (p->N < 32)
    error = "N debe ser mayor o igual a 32.";
  else if (p->pasos < 1)
    error = "se requiere al menos 1 paso.";
  else if (p->hilosXBloque < ANCHO_BLOQUE || p->hilosXBloque > 1024 ||
           p->hilosXBloque % ANCHO_BLOQUE != 0)
    error = "los hilos por bloque deben ser multiplo de 32, entre 32 y 1024.";
  else if (p->T < 1)
    error = "T debe ser al menos 1.";
  else if (p->R_dado && !(p->R >= 0.0f && p->R <= 1.0f))
    error = "R debe estar entre 0 y 1.";

  if (error != NULL && imprimir)
    printf("Error: %s\n", error);
  return error == NULL;
}

bool ajustar_reparto(parametros *p, int deviceCount, bool imprimir) {
  if (p->T < deviceCount) {
    if (imprimir)
      printf("Error: T (%d) debe ser al menos la cantidad de GPUs (%d): se "
             "necesita un hilo por GPU.\n",
             p->T, deviceCount);
    return false;
  }
  if (deviceCount == 0) {
    if (imprimir)
      printf("Aviso: no hay GPUs, toda la grilla va a los cores (R = 1).\n");
    p->R = 1.0f;
    p->R_dado = true;
  } else if (p->T == deviceCount) {
    if (imprimir)
      printf("Aviso: no quedan hilos para los cores, toda la grilla va a las "
             "GPUs (R = 0).\n");
    p->R = 0.0f;
    p->R_dado = true;
  }
  return true;
}

double dwalltime(void) {
  struct timeval tv;
  gettimeofday(&tv, NULL);
  return tv.tv_sec + tv.tv_usec / 1000000.0;
}

static void poner_fuentes(float *grilla, int N) {
  int centro = N / 2;
  int d = distancia_fuentes(N);
  grilla[centro * N + centro] = TEMP_FUENTE;
  grilla[(centro + d) * N + (centro + d)] = TEMP_FUENTE;
  grilla[(centro - d) * N + (centro + d)] = TEMP_FUENTE;
  grilla[(centro + d) * N + (centro - d)] = TEMP_FUENTE;
  grilla[(centro - d) * N + (centro - d)] = TEMP_FUENTE;
}

void inicializar_grilla(float *grilla, int N) {
  memset(grilla, 0, (size_t)N * N * sizeof(float));
  poner_fuentes(grilla, N);
}

float verificar(const float *resultado, int N, int pasos) {
  size_t celdas = (size_t)N * N;
  float *grilla = malloc(celdas * sizeof(float));
  float *nueva = malloc(celdas * sizeof(float));
  inicializar_grilla(grilla, N);
  inicializar_grilla(nueva, N);

  for (int paso = 0; paso < pasos; paso++) {
    for (int y = 1; y < N - 1; y++) {
      for (int x = 1; x < N - 1; x++) {
        float suma = grilla[(y - 1) * N + x] + grilla[(y + 1) * N + x] +
                     grilla[y * N + (x - 1)] + grilla[y * N + (x + 1)];
        nueva[y * N + x] =
            grilla[y * N + x] + DIFUSION * (suma - 4 * grilla[y * N + x]);
      }
    }
    poner_fuentes(nueva, N);
    float *aux = grilla;
    grilla = nueva;
    nueva = aux;
  }

  float maxima = 0.0f;
  for (size_t i = 0; i < celdas; i++) {
    float dif = fabsf(resultado[i] - grilla[i]);
    if (isnan(dif)) {
      maxima = INFINITY;
      break;
    }
    if (dif > maxima)
      maxima = dif;
  }
  free(grilla);
  free(nueva);
  return maxima;
}

bool hay_que_verificar(void) {
  const char *v = getenv("VERIFICAR");
  return v == NULL || strcmp(v, "0") != 0;
}
