#ifndef DIFUSION_H
#define DIFUSION_H

#define N_REFERENCIA 512
#define DISTANCIA_REFERENCIA 20
#define TEMP_FUENTE 100.0f
#define DIFUSION 0.25f
#define ANCHO_BLOQUE 32

#ifdef __CUDACC__
#define HOST_DEVICE __host__ __device__
#else
#define HOST_DEVICE
#endif

static inline HOST_DEVICE int distancia_fuentes(int N) {
  return N * DISTANCIA_REFERENCIA / N_REFERENCIA;
}

static inline HOST_DEVICE int es_fuente(int col, int fila, int N,
                                        int distancia) {
  int dc = col - N / 2;
  int df = fila - N / 2;

  int es_centro = dc == 0 && df == 0;
  int es_diagonal = (dc == distancia || dc == -distancia) &&
                    (df == distancia || df == -distancia);
  return es_centro || es_diagonal;
}

static inline HOST_DEVICE float nueva_temperatura(int col, int fila, int N,
                                                  int distancia, float centro,
                                                  float arriba, float abajo,
                                                  float izq, float der) {
  if (es_fuente(col, fila, N, distancia))
    return TEMP_FUENTE;
  float suma_vecinos = arriba + abajo + izq + der;
  return centro + DIFUSION * (suma_vecinos - 4 * centro);
}

#endif
