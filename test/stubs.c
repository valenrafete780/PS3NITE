#include "../source/gfx.h"
#include "../source/audio.h"
#include <stdlib.h>
#include <stdio.h>
static int frames, draws, dyn_over;
int gfx_init(void){return 0;} void gfx_shutdown(void){}
void gfx_begin_frame(float r,float g,float b){(void)r;(void)g;(void)b;draws=0;}
void gfx_end_frame(void){frames++;}
int gfx_width(void){return 1280;} int gfx_height(void){return 720;}
GfxTex *gfx_tex_create(int w,int h,const u8*a){(void)a;GfxTex*t=calloc(1,sizeof*t);t->w=w;t->h=h;return t;}
void gfx_tex_update(GfxTex*t,const u8*a){(void)t;(void)a;}
GfxMesh *gfx_mesh_create(const Vtx*v,int nv,const u16*idx,int ni){
  for(int i=0;i<ni;i++) if(idx[i]>=nv){fprintf(stderr,"BAD INDEX %d >= %d\n",idx[i],nv);abort();}
  for(int i=0;i<nv;i++) for(int k=0;k<8;k++){float f=((const float*)&v[i])[k]; if(f!=f||fabsf(f)>1e6f){fprintf(stderr,"BAD VERT %d\n",i);abort();}}
  GfxMesh*m=calloc(1,sizeof*m);m->nv=nv;m->ni=ni;return m;}
void gfx_set_camera(const Mat4*v,const Mat4*p){(void)v;(void)p;}
void gfx_set_2d(void){} void gfx_set_mat(const GfxMat*m){(void)m;} void gfx_set_model(const Mat4*m){
  if(m) for(int i=0;i<16;i++) if(m->m[i]!=m->m[i]){fprintf(stderr,"NaN model\n");abort();}}
static Vtx dynbuf[400000]; static int dyncur;
void *gfx_dyn_alloc(int nv,u32*h){ if(dyncur+nv>400000){dyncur=0;dyn_over++;} Vtx*p=&dynbuf[dyncur]; *h=(u32)(dyncur+1); dyncur+=nv; return p;}
long skinned_checked; float skin_maxabs;
void gfx_draw_indexed(GfxMesh*m,u32 h,int f,int c){if(h){Vtx*v=&dynbuf[h-1];for(int i=0;i<m->nv;i++){for(int k=0;k<3;k++){float a=fabsf(v[i].p[k]);if(a>skin_maxabs)skin_maxabs=a;if(a!=a||a>4){fprintf(stderr,"SKIN OUT OF RANGE v%d k%d %f\n",i,k,v[i].p[k]);abort();}}}skinned_checked++;}if(f<0||f+c>m->ni){fprintf(stderr,"BAD DRAW RANGE %d+%d>%d\n",f,c,m->ni);abort();}draws++;}
void gfx_draw_verts(u32 h,int f,int c){(void)h;(void)f;(void)c;draws++;}
int stub_draws(void){return draws;}
void audio_init(const char*r){(void)r;} void audio_sfx(int i,float v){(void)i;(void)v;} void audio_sfx_stop(int i){(void)i;}
float audio_sfx_time(int i){(void)i;return -1;} void audio_music(int s){(void)s;}

long stub_skinned(void){return skinned_checked;} float stub_skinmax(void){return skin_maxabs;}
