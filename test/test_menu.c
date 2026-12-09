#include "../source/game.h"
#include <stdio.h>
#include <stdlib.h>
static Input in; static double now;
static void tap(u32 b){ in.held=b; now+=33; game_frame(&in,1/30.0f,now); in.held=0; now+=33; game_frame(&in,1/30.0f,now);}
int main(int c,char**v){ srand(5); int p=0; while(p<100)p=game_load_step(c>1?v[1]:"pkg/USRDIR/");
 tap(B_DOWN);tap(B_DOWN);tap(B_CROSS);          /* tienda */
 tap(B_CROSS);tap(B_DOWN);tap(B_CROSS);tap(B_DOWN);tap(B_CROSS);tap(B_CROSS);tap(B_CIRCLE);
 tap(B_UP);tap(B_UP);tap(B_CROSS);tap(B_DOWN);tap(B_CROSS);tap(B_CIRCLE);   /* skins */
 tap(B_DOWN);tap(B_DOWN);tap(B_CROSS);tap(B_RIGHT);tap(B_DOWN);tap(B_RIGHT);tap(B_DOWN);tap(B_CROSS);tap(B_CIRCLE); /* opciones */
 tap(B_UP);tap(B_CROSS);tap(B_CIRCLE);          /* controles */
 tap(B_UP);tap(B_UP);tap(B_UP);tap(B_UP);tap(B_UP);
 tap(B_CROSS);                                  /* jugar */
 for(int i=0;i<60;i++){tap(0);} tap(B_START); tap(B_DOWN); tap(B_CROSS); /* pausa->menu */
 tap(B_CROSS); for(int i=0;i<30;i++)tap(0); tap(B_START); tap(B_CROSS);
 puts("menu test OK"); return 0; }
