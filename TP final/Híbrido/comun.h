#ifndef COMUN_H
#define COMUN_H

#include <stdbool.h>

typedef struct {
  int N;
  int pasos;
  int hilosXBloque;
  int T;
  float R;
  bool R_dado;
} parametros;

bool validar_parametros(int argc, char *argv[], parametros *p, bool imprimir);
bool ajustar_reparto(parametros *p, int deviceCount, bool imprimir);
double dwalltime(void);
void inicializar_grilla(float *grilla, int N);
float verificar(const float *resultado, int N, int pasos);
bool hay_que_verificar(void);

#endif
