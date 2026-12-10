#ifndef GAME_H
#define GAME_H
#include "gfx.h"

enum {
	B_CROSS = 1 << 0, B_CIRCLE = 1 << 1, B_SQUARE = 1 << 2, B_TRIANGLE = 1 << 3,
	B_L1 = 1 << 4, B_R1 = 1 << 5, B_L2 = 1 << 6, B_R2 = 1 << 7,
	B_L3 = 1 << 8, B_R3 = 1 << 9,
	B_UP = 1 << 10, B_DOWN = 1 << 11, B_LEFT = 1 << 12, B_RIGHT = 1 << 13,
	B_START = 1 << 14, B_SELECT = 1 << 15
};

typedef struct {
	float lx, ly; /* stick izquierdo: x derecha +, y arriba + (-1..1) */
	float rx, ry; /* stick derecho idem */
	u32 held;
} Input;

/* Carga por pasos (para pintar la barra de carga). Devuelve 0..100 */
int game_load_step(const char *root);
void game_frame(const Input *in, float dt, double now_ms);
int game_wants_quit(void);
int game_gpu_selftest(void);   /* prueba la GPU con los datos reales; 0 = ok */
#endif
