#include "../source/game.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
int stub_draws(void); long stub_skinned(void); float stub_skinmax(void);
static Input in;
static void press(u32 b){ in.held|=b; }
int main(int argc,char**argv){
  const char*root=argc>1?argv[1]:"pkg/USRDIR/"; srand(argc>2?atoi(argv[2]):1);
  int p=0; while(p<100){ p=game_load_step(root); }
  double now=0; float dt=1/30.0f;
  /* menu: pulsar JUGAR */
  press(B_CROSS); game_frame(&in,dt,now); in.held=0; now+=33;
  long maxd=0;
  for(int f=0;f<30*400;f++){
    now+=33.3; in.held=0;
    float t=f/30.0f;
    in.lx=sinf(t*.7f); in.ly=.9f; in.rx=sinf(t*.3f)*.6f; in.ry=sinf(t*.5f)*.3f;
    if(f%45<20) in.held|=B_R2; if(f%97==0) in.held|=B_CROSS; if(f%53==0) in.held|=B_CIRCLE;
    if(f%211==0) in.held|=B_UP; if(f%300==150) in.held|=B_L1; if(f%300>150&&f%300<175){in.held|=B_L1;in.rx=.9f;in.ry=0;}
    if(f%400==390) in.held|=B_DOWN; if(f%150==70) in.held|=B_SQUARE;
    game_frame(&in,dt,now);
    if(stub_draws()>maxd)maxd=stub_draws();
  }
  printf("OK maxdraws=%ld skinned_chars_checked=%ld max|coord|=%.2f\n",maxd,stub_skinned(),stub_skinmax());
  return 0;
}
