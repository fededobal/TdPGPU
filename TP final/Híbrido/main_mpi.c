#include <mpi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "comun.h"
#include "cuda_source.h"
#include "omp_source.h"

enum { T_TOTAL, T_GPU, T_CPU, VALOR_R, FILAS_GPU, FILAS_CPU, GPUS, DATOS };

static void intercambiar_halos(float *grilla, int N, int filas, int myRank,
                               int P) {
  int vecino_arriba = myRank > 0 ? myRank - 1 : MPI_PROC_NULL;
  int vecino_abajo = myRank < P - 1 ? myRank + 1 : MPI_PROC_NULL;

  MPI_Sendrecv(grilla + N, N, MPI_FLOAT, vecino_arriba, 0,
               grilla + (size_t)(filas + 1) * N, N, MPI_FLOAT, vecino_abajo, 0,
               MPI_COMM_WORLD, MPI_STATUS_IGNORE);
  MPI_Sendrecv(grilla + (size_t)filas * N, N, MPI_FLOAT, vecino_abajo, 1,
               grilla, N, MPI_FLOAT, vecino_arriba, 1, MPI_COMM_WORLD,
               MPI_STATUS_IGNORE);
}

static void mpi_function(int myRank, int P, parametros *p, float *local[2],
                         int fila_inicio, int filas, double datos[DATOS]) {
  int N = p->N;

  if (!p->R_dado) {
    double t_cpu, t_gpu;
    p->R = omp_perfilar(local[0] + N, local[1] + N, N, fila_inicio, filas,
                        p->T, p->hilosXBloque, &t_cpu, &t_gpu);
  }

  omp_function(local[0] + N, local[1] + N, N, fila_inicio, filas, p->T, p->R,
               p->hilosXBloque, NULL);

  reparto info;
  double suma_gpu = 0.0, suma_cpu = 0.0;
  MPI_Barrier(MPI_COMM_WORLD);
  double t_inicio = MPI_Wtime();

  for (int paso = 0; paso < p->pasos; paso++) {
    float *actual = local[paso % 2];
    float *siguiente = local[(paso + 1) % 2];
    omp_function(actual + N, siguiente + N, N, fila_inicio, filas, p->T, p->R,
                 p->hilosXBloque, &info);
    intercambiar_halos(siguiente, N, filas, myRank, P);
    suma_gpu += info.t_gpu;
    suma_cpu += info.t_cpu;
  }

  datos[T_TOTAL] = MPI_Wtime() - t_inicio;
  datos[T_GPU] = suma_gpu / p->pasos;
  datos[T_CPU] = suma_cpu / p->pasos;
  datos[VALOR_R] = p->R;
  datos[FILAS_GPU] = info.filas_gpu;
  datos[FILAS_CPU] = info.filas_cpu;
}

int main(int argc, char *argv[]) {
  int myRank, P, nivel;
  MPI_Init_thread(&argc, &argv, MPI_THREAD_FUNNELED, &nivel);
  MPI_Comm_rank(MPI_COMM_WORLD, &myRank);
  MPI_Comm_size(MPI_COMM_WORLD, &P);

  parametros p;
  int deviceCount = cuda_deviceCount();
  int ok = validar_parametros(argc, argv, &p, myRank == 0);
  if (ok && P > p.N) {
    if (myRank == 0)
      printf("Error: hay más procesos (%d) que filas (%d).\n", P, p.N);
    ok = 0;
  }
  ok = ok && ajustar_reparto(&p, deviceCount, myRank == 0);
  MPI_Allreduce(MPI_IN_PLACE, &ok, 1, MPI_INT, MPI_LAND, MPI_COMM_WORLD);
  if (!ok) {
    MPI_Finalize();
    return EXIT_FAILURE;
  }

  int N = p.N;
  int fila_inicio = myRank * N / P;
  int filas = (myRank + 1) * N / P - fila_inicio;
  cuda_inicializar();

  size_t bytes_local = (size_t)(filas + 2) * N * sizeof(float);
  float *local[2] = {cuda_reservar_host(bytes_local),
                     cuda_reservar_host(bytes_local)};
  memset(local[0], 0, bytes_local);
  memset(local[1], 0, bytes_local);

  float *h_datos = NULL;
  int *cuentas = NULL, *desplazamientos = NULL;
  if (myRank == 0) {
    h_datos = cuda_reservar_host((size_t)N * N * sizeof(float));
    inicializar_grilla(h_datos, N);
    cuentas = malloc(P * sizeof(int));
    desplazamientos = malloc(P * sizeof(int));
    for (int r = 0; r < P; r++) {
      int desde = r * N / P;
      int hasta = (r + 1) * N / P;
      cuentas[r] = (hasta - desde) * N;
      desplazamientos[r] = desde * N;
    }
  }

  MPI_Scatterv(h_datos, cuentas, desplazamientos, MPI_FLOAT, local[0] + N,
               filas * N, MPI_FLOAT, 0, MPI_COMM_WORLD);
  intercambiar_halos(local[0], N, filas, myRank, P);

  double datos[DATOS];
  mpi_function(myRank, P, &p, local, fila_inicio, filas, datos);
  datos[GPUS] = deviceCount;

  MPI_Gatherv(local[p.pasos % 2] + N, filas * N, MPI_FLOAT, h_datos, cuentas,
              desplazamientos, MPI_FLOAT, 0, MPI_COMM_WORLD);

  char nodo[MPI_MAX_PROCESSOR_NAME] = {0};
  int largo;
  MPI_Get_processor_name(nodo, &largo);
  double *todos = myRank == 0 ? malloc(P * DATOS * sizeof(double)) : NULL;
  char *nodos = myRank == 0 ? malloc(P * MPI_MAX_PROCESSOR_NAME) : NULL;
  MPI_Gather(datos, DATOS, MPI_DOUBLE, todos, DATOS, MPI_DOUBLE, 0,
             MPI_COMM_WORLD);
  MPI_Gather(nodo, MPI_MAX_PROCESSOR_NAME, MPI_CHAR, nodos,
             MPI_MAX_PROCESSOR_NAME, MPI_CHAR, 0, MPI_COMM_WORLD);

  if (myRank == 0) {
    printf("Grilla %dx%d, %d paso(s), %d proceso(s) MPI, T = %d\n", N, N,
           p.pasos, P, p.T);
    double t_total = 0.0;
    for (int r = 0; r < P; r++) {
      double *d = todos + r * DATOS;
      int desde = r * N / P;
      printf("  rank %d (%s): filas [%d, %d) | %d GPU(s) | R = %.3f -> GPUs "
             "%d filas, cores %d filas | T'gpu %.4f ms, T'cpu %.4f ms\n",
             r, nodos + r * MPI_MAX_PROCESSOR_NAME, desde, (r + 1) * N / P,
             (int)d[GPUS], d[VALOR_R], (int)d[FILAS_GPU], (int)d[FILAS_CPU],
             d[T_GPU] * 1000.0, d[T_CPU] * 1000.0);
      if (d[T_TOTAL] > t_total)
        t_total = d[T_TOTAL];
    }
    printf("Tiempo total             : %.4f s (%.4f ms por paso)\n", t_total,
           t_total * 1000.0 / p.pasos);

    if (hay_que_verificar()) {
      float dif = verificar(h_datos, N, p.pasos);
      printf("Verificación             : diferencia máxima con el secuencial "
             "= %.2e -> %s\n",
             dif, dif < 1e-3f ? "OK" : "ERROR");
    }

    cuda_liberar_host(h_datos);
    free(cuentas);
    free(desplazamientos);
    free(todos);
    free(nodos);
  }

  cuda_liberar_host(local[0]);
  cuda_liberar_host(local[1]);
  cuda_finalizar();
  MPI_Finalize();
  return EXIT_SUCCESS;
}
