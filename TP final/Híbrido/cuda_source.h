#ifndef FUNCION_CUDA
#define FUNCION_CUDA

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

extern void cuda_function(int gpuID, const float *h_entrada, float *h_salida,
                          int N, int fila_inicio, int filas, int hilosXBloque);
extern int cuda_deviceCount(void);

extern void cuda_inicializar(void);
extern void cuda_finalizar(void);
extern float *cuda_reservar_host(size_t bytes);
extern void cuda_liberar_host(float *h_datos);

#ifdef __cplusplus
}
#endif

#endif
