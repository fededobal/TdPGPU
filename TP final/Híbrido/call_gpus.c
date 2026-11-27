#include <stdio.h>
#include <stdlib.h>

#include "comun.h"
#include "cuda_source.h"
#include "omp_source.h"

int main(int argc, char *argv[]) {
  parametros p;
  if (!validar_parametros(argc, argv, &p, true))
    return EXIT_FAILURE;

  int deviceCount = cuda_deviceCount();
  if (!ajustar_reparto(&p, deviceCount, true))
    return EXIT_FAILURE;

  int N = p.N;
  cuda_inicializar();

  size_t bytes = (size_t)N * N * sizeof(float);
  float *h_datos[2] = {cuda_reservar_host(bytes), cuda_reservar_host(bytes)};
  inicializar_grilla(h_datos[0], N);
  inicializar_grilla(h_datos[1], N);

  printf("Grilla %dx%d, %d paso(s) | %d GPU(s) y %d core(s) de cómputo (T = "
         "%d)\n",
         N, N, p.pasos, deviceCount, p.T - deviceCount, p.T);

  if (!p.R_dado) {
    double t_cpu, t_gpu;
    p.R = omp_perfilar(h_datos[0], h_datos[1], N, 0, N, p.T, p.hilosXBloque,
                       &t_cpu, &t_gpu);
    printf("Profiling: Tcpu = %.3f ms, Tgpu = %.3f ms -> R = Tgpu / (Tcpu + "
           "Tgpu) = %.3f\n",
           t_cpu * 1000.0, t_gpu * 1000.0, p.R);
  }

  omp_function(h_datos[0], h_datos[1], N, 0, N, p.T, p.R, p.hilosXBloque,
               NULL);

  reparto info;
  double suma_gpu = 0.0, suma_cpu = 0.0;
  double t_inicio = dwalltime();

  for (int paso = 0; paso < p.pasos; paso++) {
    omp_function(h_datos[paso % 2], h_datos[(paso + 1) % 2], N, 0, N, p.T,
                 p.R, p.hilosXBloque, &info);
    suma_gpu += info.t_gpu;
    suma_cpu += info.t_cpu;
  }

  double t_total = dwalltime() - t_inicio;

  printf("Reparto con R = %.3f     : GPUs filas [0, %d) | cores filas [%d, %d)\n",
         p.R, info.filas_gpu, info.filas_gpu, N);
  printf("Tiempo total             : %.4f s (%.4f ms por paso)\n", t_total,
         t_total * 1000.0 / p.pasos);
  printf("T'gpu por paso           : %.4f ms\n", suma_gpu * 1000.0 / p.pasos);
  printf("T'cpu por paso           : %.4f ms\n", suma_cpu * 1000.0 / p.pasos);

  if (hay_que_verificar()) {
    float dif = verificar(h_datos[p.pasos % 2], N, p.pasos);
    printf("Verificación             : diferencia máxima con el secuencial = "
           "%.2e -> %s\n",
           dif, dif < 1e-3f ? "OK" : "ERROR");
  }

  cuda_liberar_host(h_datos[0]);
  cuda_liberar_host(h_datos[1]);
  cuda_finalizar();
  return EXIT_SUCCESS;
}
