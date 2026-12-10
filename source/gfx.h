#ifndef GFX_H
#define GFX_H
#include <stdint.h>
#include <math.h>
#include <string.h>

#ifdef __PPU__
#include <ppu-types.h>
#else
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
#endif

/* ---------------------------------------------------------------- mates */
typedef struct { float x, y, z; } Vec3;
typedef struct { float m[16]; } Mat4; /* fila-mayor: m[fila*4+col], v' = M * v */

static inline Vec3 v3(float x, float y, float z) { Vec3 r = {x, y, z}; return r; }
static inline Vec3 v3add(Vec3 a, Vec3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline Vec3 v3sub(Vec3 a, Vec3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline Vec3 v3mul(Vec3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static inline float v3dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline Vec3 v3cross(Vec3 a, Vec3 b) {
	return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
static inline float v3len(Vec3 a) { return sqrtf(v3dot(a, a)); }
static inline Vec3 v3norm(Vec3 a) {
	float l = v3len(a);
	return l > 1e-9f ? v3mul(a, 1.0f / l) : v3(0, 0, 0);
}

static inline Mat4 m4id(void) {
	Mat4 r;
	memset(&r, 0, sizeof r);
	r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1;
	return r;
}
static inline Mat4 m4mul(const Mat4 *a, const Mat4 *b) {
	Mat4 r;
	for (int i = 0; i < 4; i++)
		for (int j = 0; j < 4; j++) {
			float s = 0;
			for (int k = 0; k < 4; k++) s += a->m[i * 4 + k] * b->m[k * 4 + j];
			r.m[i * 4 + j] = s;
		}
	return r;
}
static inline Mat4 m4trans(float x, float y, float z) {
	Mat4 r = m4id();
	r.m[3] = x; r.m[7] = y; r.m[11] = z;
	return r;
}
static inline Mat4 m4scale(float x, float y, float z) {
	Mat4 r = m4id();
	r.m[0] = x; r.m[5] = y; r.m[10] = z;
	return r;
}
static inline Mat4 m4rotx(float a) {
	Mat4 r = m4id(); float c = cosf(a), s = sinf(a);
	r.m[5] = c; r.m[6] = -s; r.m[9] = s; r.m[10] = c;
	return r;
}
static inline Mat4 m4roty(float a) {
	Mat4 r = m4id(); float c = cosf(a), s = sinf(a);
	r.m[0] = c; r.m[2] = s; r.m[8] = -s; r.m[10] = c;
	return r;
}
static inline Mat4 m4rotz(float a) {
	Mat4 r = m4id(); float c = cosf(a), s = sinf(a);
	r.m[0] = c; r.m[1] = -s; r.m[4] = s; r.m[5] = c;
	return r;
}
/* Euler 'YXZ' como three.js: R = Ry * Rx * Rz */
static inline Mat4 m4euler(float x, float y, float z) {
	Mat4 a = m4roty(y), b = m4rotx(x), c = m4rotz(z);
	Mat4 ab = m4mul(&a, &b);
	return m4mul(&ab, &c);
}
static inline Vec3 m4pt(const Mat4 *m, Vec3 p) {
	return v3(m->m[0] * p.x + m->m[1] * p.y + m->m[2] * p.z + m->m[3],
	          m->m[4] * p.x + m->m[5] * p.y + m->m[6] * p.z + m->m[7],
	          m->m[8] * p.x + m->m[9] * p.y + m->m[10] * p.z + m->m[11]);
}
static inline Vec3 m4dir(const Mat4 *m, Vec3 p) {
	return v3(m->m[0] * p.x + m->m[1] * p.y + m->m[2] * p.z,
	          m->m[4] * p.x + m->m[5] * p.y + m->m[6] * p.z,
	          m->m[8] * p.x + m->m[9] * p.y + m->m[10] * p.z);
}
/* perspectiva estilo OpenGL (z de -1 a 1), fov vertical en radianes */
static inline Mat4 m4persp(float fov, float aspect, float zn, float zf) {
	Mat4 r;
	memset(&r, 0, sizeof r);
	float f = 1.0f / tanf(fov * 0.5f);
	r.m[0] = f / aspect;
	r.m[5] = f;
	r.m[10] = (zf + zn) / (zn - zf);
	r.m[11] = 2 * zf * zn / (zn - zf);
	r.m[14] = -1;
	return r;
}
static inline Mat4 m4lookat(Vec3 eye, Vec3 tgt, Vec3 up) {
	Vec3 f = v3norm(v3sub(tgt, eye));
	Vec3 s = v3norm(v3cross(f, up));
	Vec3 u = v3cross(s, f);
	Mat4 r = m4id();
	r.m[0] = s.x; r.m[1] = s.y; r.m[2] = s.z; r.m[3] = -v3dot(s, eye);
	r.m[4] = u.x; r.m[5] = u.y; r.m[6] = u.z; r.m[7] = -v3dot(u, eye);
	r.m[8] = -f.x; r.m[9] = -f.y; r.m[10] = -f.z; r.m[11] = v3dot(f, eye);
	return r;
}

/* -------------------------------------------------------------- graficos */
typedef struct { float p[3], n[3], uv[2]; } Vtx; /* 32 bytes */

typedef struct GfxTex { int w, h; void *impl; } GfxTex;
typedef struct GfxMesh { int nv, ni; void *impl; } GfxMesh;

enum { BLEND_NONE = 0, BLEND_ALPHA = 1, BLEND_ADD = 2 };

typedef struct {
	GfxTex *tex;      /* NULL = blanco */
	float tint[4];    /* rgba */
	float emis[3];
	int lit;          /* aplicar luz hemisferica + sol */
	int fog;
	int flat;         /* color plano (gamma sobre tint*luz) en vez de textura */
	int blend;
	int depth_write;
	int alpha_test;   /* descarta alfa < 0.5 */
} GfxMat;

int gfx_init(void);                  /* 0 = ok */
void gfx_shutdown(void);
int gfx_selftest(void);
int gfx_flip_timeouts(void);
void gfx_set_flip_limit(int n);   /* iteraciones de 200 us que se espera un flip (15000 = ~3 s) */            /* diagnostico de la GPU: escribe el resultado en log.txt */
void gfx_begin_frame(float clear_r, float clear_g, float clear_b);
void gfx_end_frame(void);
int gfx_width(void);
int gfx_height(void);

GfxTex *gfx_tex_create(int w, int h, const u8 *argb);
void gfx_tex_update(GfxTex *t, const u8 *argb);
GfxMesh *gfx_mesh_create(const Vtx *v, int nv, const u16 *idx, int ni);

void gfx_set_camera(const Mat4 *view, const Mat4 *proj);
void gfx_set_2d(void);                  /* coordenadas virtuales 1280x720 */
void gfx_set_mat(const GfxMat *m);
void gfx_set_model(const Mat4 *model);  /* NULL = identidad */
void *gfx_dyn_alloc(int nv, u32 *handle); /* memoria de vertices por frame */
void gfx_draw_indexed(GfxMesh *m, u32 vb_handle, int first_idx, int count); /* vb_handle 0 = propio */
void gfx_draw_verts(u32 vb_handle, int first, int count);

#endif
