#ifndef FUNCION_OMP
#define FUNCION_OMP

typedef struct {
  int filas_gpu;
  int filas_cpu;
  double t_gpu;
  double t_cpu;
} reparto;

extern void omp_function(const float *h_entrada, float *h_salida, int N,
                         int fila_inicio, int filas, int T, float R,
                         int hilosXBloque, reparto *info);

extern float omp_perfilar(const float *h_entrada, float *h_salida, int N,
                          int fila_inicio, int filas, int T, int hilosXBloque,
                          double *t_cpu, double *t_gpu);

#endif
