/* PS3NITE - port a PS3 (PSL1GHT) del prototipo HTML/Three.js "Mini Battle Royale 3D".
 * Logica del juego portada 1:1 desde el JS; render con gfx.h; entrada por mando. */
#include "game.h"
#include "audio.h"
#include "dbg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define PI_F 3.14159265f
#define MAXENT 40
#define WX 520.0f
#define WZ 540.0f
#define HS 12.0f
#define WL 4.0f

static char ROOT[256];

/* ------------------------------------------------------------ utilidades */
static float R(float a, float b) { return a + (rand() / (float)RAND_MAX) * (b - a); }
static float rnd(void) { return rand() / (float)RAND_MAX; }
static float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static float minf(float a, float b) { return a < b ? a : b; }
static float maxf(float a, float b) { return a > b ? a : b; }

static u32 be32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }
static float bef(const u8 *p) {
	u32 u = be32(p);
	float f;
	memcpy(&f, &u, 4);
	return f;
}
static u8 *read_file(const char *name, long *size) {
	char p[300];
	snprintf(p, sizeof p, "%s%s", ROOT, name);
	FILE *f = fopen(p, "rb");
	if (!f) { dbg("FALTA archivo: %s", p); return NULL; }
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	u8 *b = (u8 *)malloc(n + 1);
	if (!b) { fclose(f); return NULL; }
	if (fread(b, 1, n, f) != (size_t)n) { free(b); fclose(f); return NULL; }
	fclose(f);
	if (size) *size = n;
	return b;
}
static GfxTex *load_tex(const char *name) {
	long n;
	u8 *b = read_file(name, &n);
	if (!b) {
		u8 magenta[4] = {255, 255, 0, 255};
		return gfx_tex_create(1, 1, magenta);
	}
	GfxTex *t = gfx_tex_create((int)be32(b), (int)be32(b + 4), b + 8);
	free(b);
	return t;
}

/* -------------------------------------------------------------- mallas */
typedef struct {
	int nv, ni, ng, nb, skin;
	Vtx *v; u16 *idx; u32 *grp; u8 *si, *sw; int *bpar; Vec3 *bpos, *blocal;
	GfxMesh *gm;
} Mesh;

static int load_mesh(Mesh *m, const char *name) {
	long n;
	u8 *b = read_file(name, &n);
	memset(m, 0, sizeof *m);
	if (!b || memcmp(b, "MSH1", 4)) return -1;
	m->nv = (int)be32(b + 4); m->ni = (int)be32(b + 8); m->ng = (int)be32(b + 12);
	m->nb = (int)be32(b + 16); m->skin = (int)be32(b + 20);
	const u8 *p = b + 24;
	m->v = (Vtx *)malloc(sizeof(Vtx) * m->nv);
	for (int i = 0; i < m->nv; i++) {
		for (int k = 0; k < 3; k++) m->v[i].p[k] = bef(p + (i * 3 + k) * 4);
	}
	p += m->nv * 12;
	for (int i = 0; i < m->nv; i++)
		for (int k = 0; k < 3; k++) m->v[i].n[k] = bef(p + (i * 3 + k) * 4);
	p += m->nv * 12;
	for (int i = 0; i < m->nv; i++)
		for (int k = 0; k < 2; k++) m->v[i].uv[k] = bef(p + (i * 2 + k) * 4);
	p += m->nv * 8;
	m->idx = (u16 *)malloc(2 * m->ni);
	for (int i = 0; i < m->ni; i++) m->idx[i] = (u16)((p[i * 2] << 8) | p[i * 2 + 1]);
	p += ((m->ni * 2) + 3) & ~3;
	m->grp = (u32 *)malloc(12 * m->ng);
	for (int i = 0; i < m->ng * 3; i++) m->grp[i] = be32(p + i * 4);
	p += m->ng * 12;
	if (m->skin) {
		m->si = (u8 *)malloc(m->nv * 4); m->sw = (u8 *)malloc(m->nv * 4);
		memcpy(m->si, p, m->nv * 4); p += m->nv * 4;
		memcpy(m->sw, p, m->nv * 4); p += m->nv * 4;
	}
	if (m->nb) {
		m->bpar = (int *)malloc(sizeof(int) * m->nb);
		m->bpos = (Vec3 *)malloc(sizeof(Vec3) * m->nb);
		m->blocal = (Vec3 *)malloc(sizeof(Vec3) * m->nb);
		for (int i = 0; i < m->nb; i++) {
			m->bpar[i] = (int)be32(p);
			m->bpos[i] = v3(bef(p + 4), bef(p + 8), bef(p + 12));
			p += 16;
		}
		for (int i = 0; i < m->nb; i++) {
			Vec3 pp = m->bpar[i] < 0 ? v3(0, 0, 0) : m->bpos[m->bpar[i]];
			m->blocal[i] = v3sub(m->bpos[i], pp);
		}
	}
	free(b);
	m->gm = gfx_mesh_create(m->v, m->nv, m->idx, m->ni);
	return 0;
}

/* mallas generadas: cilindro abierto y torno (lathe) */
static GfxMesh *make_cyl(float r, float h, int seg) {
	Vtx *v = (Vtx *)calloc((seg + 1) * 2, sizeof(Vtx));
	u16 *ix = (u16 *)malloc(seg * 6 * 2);
	for (int i = 0; i <= seg; i++) {
		float a = i / (float)seg * 2 * PI_F, c = cosf(a), s = sinf(a);
		for (int k = 0; k < 2; k++) {
			Vtx *q = &v[i * 2 + k];
			q->p[0] = c * r; q->p[1] = (k ? 0.5f : -0.5f) * h; q->p[2] = s * r;
			q->n[0] = c; q->n[1] = 0; q->n[2] = s;
			q->uv[0] = i / (float)seg; q->uv[1] = (float)k;
		}
	}
	int n = 0;
	for (int i = 0; i < seg; i++) {
		int a = i * 2, b = i * 2 + 1, c = (i + 1) * 2, d = (i + 1) * 2 + 1;
		ix[n++] = a; ix[n++] = b; ix[n++] = c; ix[n++] = c; ix[n++] = b; ix[n++] = d;
	}
	GfxMesh *m = gfx_mesh_create(v, (seg + 1) * 2, ix, n);
	free(v); free(ix);
	return m;
}
/* perfil (r,y) -> malla; devuelve rango de indices en first/count */
static GfxMesh *make_lathe(const float (*pts)[2], int np, int seg, GfxMesh **cap) {
	int nv = np * (seg + 1) + 2 * (seg + 1);
	Vtx *v = (Vtx *)calloc(nv + 2 * (seg + 1), sizeof(Vtx));
	u16 *ix = (u16 *)malloc(((np - 1) * seg * 6 + seg * 6) * 2);
	int vi = 0, n = 0;
	for (int j = 0; j < np; j++) {
		int j0 = j > 0 ? j - 1 : j, j1 = j < np - 1 ? j + 1 : j;
		float dr = pts[j1][0] - pts[j0][0], dy = pts[j1][1] - pts[j0][1];
		float nr = dy, ny = -dr, l = sqrtf(nr * nr + ny * ny);
		if (l < 1e-6f) { nr = 1; ny = 0; l = 1; }
		nr /= l; ny /= l;
		for (int i = 0; i <= seg; i++) {
			float a = i / (float)seg * 2 * PI_F, c = cosf(a), s = sinf(a);
			Vtx *q = &v[vi++];
			q->p[0] = c * pts[j][0]; q->p[1] = pts[j][1]; q->p[2] = s * pts[j][0];
			q->n[0] = c * nr; q->n[1] = ny; q->n[2] = s * nr;
		}
	}
	for (int j = 0; j < np - 1; j++)
		for (int i = 0; i < seg; i++) {
			int a = j * (seg + 1) + i, b = a + 1, c = a + (seg + 1), d = c + 1;
			ix[n++] = a; ix[n++] = c; ix[n++] = b; ix[n++] = b; ix[n++] = c; ix[n++] = d;
		}
	int body = n;
	/* tapa: cilindro corto r=.09 h=.1 en y=.6 (segunda parte de los indices) */
	int base = vi;
	for (int i = 0; i <= seg; i++) {
		float a = i / (float)seg * 2 * PI_F, c = cosf(a), s = sinf(a);
		for (int k = 0; k < 2; k++) {
			Vtx *q = &v[vi++];
			q->p[0] = c * .09f; q->p[1] = .6f + (k ? .05f : -.05f); q->p[2] = s * .09f;
			q->n[0] = c; q->n[1] = 0; q->n[2] = s;
		}
	}
	for (int i = 0; i < seg; i++) {
		int a = base + i * 2, b = a + 1, c = a + 2, d = a + 3;
		ix[n++] = a; ix[n++] = b; ix[n++] = c; ix[n++] = c; ix[n++] = b; ix[n++] = d;
	}
	GfxMesh *m = gfx_mesh_create(v, vi, ix, n);
	m->nv = body; /* guardamos aqui el numero de indices del cuerpo */
	free(v); free(ix);
	(void)cap;
	return m;
}

/* ---------------------------------------------------------------- estado */
typedef struct {
	Mesh m;
	GfxTex *tex[3];
	int notint;
	float sg;
} Skin;

typedef struct Ent {
	int used, me, dead, fall, ground, dance, emo, token;
	float deadT;
	float x, y, z, vy, hp, sh, dir;
	char name[24];
	int skin;
	float tint[3];
	int hastint;
	float cd, wt, tx, tz, recoil, flash, stormT;
	/* animacion */
	float spd, ph, dt, lx, lz, hy;
	int lxv;
	float rot[13][3];
	Vec3 lpos[13];
	Mat4 W[13];
	Mat4 gunM, model;
	Vec3 muzzle;
	int gun_vis, flash_vis;
	float flash_sc;
	struct { Vec3 q, v; int init; } jig[2];
	/* jugador */
	int sel, mag, shells, inv_slurp, inv_chug, use_k;
	float reload, reload_delay, use_t;
} Ent;

typedef struct { int t; /* 0 cofre, 1 slurp, 2 chug */ float x, z; int done, beam; float rot; } Loot;
typedef struct { Vec3 o, d; float len, t; int hit; float col[3]; } Tracer;
typedef struct { Vec3 p; float t; float col[3]; } Spark;

static Skin skins[3]; /* 0 jonesy, 1 freddy, 2 frenni */
static Mesh m_shotgun, m_chest, m_jug;
static GfxMesh *g_slurp, *g_beam, *g_storm, *g_terrain, *g_water;
static int slurp_body_idx;
static GfxTex *t_shotgun, *t_map, *t_mini, *t_font, *t_logo, *t_flash, *t_cover[2], *t_pir;
static float *HG;
static int Hn;

static Ent ents[MAXENT];
static int nents;
static Ent *P;
static Loot loot[40];
static int nloot;
static Tracer trs[64];
static int ntrs;
static Spark spk[96];
static int nspk;

static float yaw, pitch, kick, camOff, fov = 70;
static Vec3 camPos, camTgt;
static Mat4 viewM, projM;
static int started, over, paused;
static int elims;
static float T;
static float endT;
static int endShow, endWin;
static float hitT, hitDead, dmgT;
static double NOW;

typedef struct { float cx, cz, r, fx, fz, fr, t0, tx, tz, tr; int ph, wait; } Storm;
static Storm st;
static const struct { float r, w, s, d; } PH[5] = {{240, 35, 30, 1}, {130, 25, 25, 2}, {65, 20, 20, 4}, {22, 15, 15, 6}, {0, 8, 12, 10}};

/* opciones y guardado */
typedef struct { float sens; int sound; int bots; int skin; } Opt;
static Opt OPT = {1.0f, 1, 15, 0};
typedef struct { u32 magic; int coins; int owned[3]; int song; int token; int skin; } Save;
static Save SAVE = {0x504E3333, 300, {0, 0, 0}, -1, 0, -1};
static int pendingToken;

static void save_game(void) {
	char p[300];
	snprintf(p, sizeof p, "%ssave.bin", ROOT);
	FILE *f = fopen(p, "wb");
	if (!f) return;
	fwrite(&SAVE, sizeof SAVE, 1, f);
	fclose(f);
}
static void load_save(void) {
	char p[300];
	snprintf(p, sizeof p, "%ssave.bin", ROOT);
	FILE *f = fopen(p, "rb");
	if (!f) return;
	Save s;
	if (fread(&s, sizeof s, 1, f) == 1 && s.magic == 0x504E3333) SAVE = s;
	fclose(f);
}

/* ------------------------------------------------------------- mensajes */
static char feed_txt[8][80];
static float feed_t[8];
static void feed(const char *s) {
	for (int i = 7; i > 0; i--) { memcpy(feed_txt[i], feed_txt[i - 1], 80); feed_t[i] = feed_t[i - 1]; }
	snprintf(feed_txt[0], 80, "%s", s);
	feed_t[0] = 5.0f;
}
static char toast_txt[64];
static float toast_t;
static void toast(const char *s) { snprintf(toast_txt, sizeof toast_txt, "%s", s); toast_t = 2.6f; }

/* --------------------------------------------------------------- terreno */
static float gy(float x, float z) {
	float fx = (x / WX + .5f) * (Hn - 1), fz = (z / WZ + .5f) * (Hn - 1);
	fx = maxf(0, minf(Hn - 1.001f, fx));
	fz = maxf(0, minf(Hn - 1.001f, fz));
	int ix = (int)fx, iz = (int)fz;
	float tx = fx - ix, tz = fz - iz;
	int i = iz * Hn + ix;
	return (HG[i] * (1 - tx) + HG[i + 1] * tx) * (1 - tz) + (HG[i + Hn] * (1 - tx) + HG[i + Hn + 1] * tx) * tz;
}
static void randLand(float m, float cx, float cz, float r, float *ox, float *oz) {
	for (int k = 0; k < 400; k++) {
		float a = R(0, 6.283f), d = sqrtf(rnd()) * r, x = cx + cosf(a) * d, z = cz + sinf(a) * d;
		if (fabsf(x) < WX / 2 - 10 && fabsf(z) < WZ / 2 - 10 && gy(x, z) > m) { *ox = x; *oz = z; return; }
	}
	*ox = 0; *oz = 0;
}
static int load_terrain(void) {
	long n;
	u8 *b = read_file("map.hgt", &n);
	if (!b) return -1;
	Hn = (int)be32(b);
	HG = (float *)malloc(sizeof(float) * Hn * Hn);
	for (int i = 0; i < Hn * Hn; i++) {
		float q = (float)((b[4 + i * 2] << 8) | b[5 + i * 2]);
		HG[i] = (q / 16383.0f - 1 + 0.9642f) * HS;
	}
	free(b);
	Vtx *v = (Vtx *)calloc(Hn * Hn, sizeof(Vtx));
	u16 *ix = (u16 *)malloc((Hn - 1) * (Hn - 1) * 6 * 2);
	float dx = WX / (Hn - 1), dz = WZ / (Hn - 1);
	for (int z = 0; z < Hn; z++)
		for (int x = 0; x < Hn; x++) {
			int i = z * Hn + x;
			float hl = HG[z * Hn + (x > 0 ? x - 1 : x)], hr = HG[z * Hn + (x < Hn - 1 ? x + 1 : x)];
			float hu = HG[(z > 0 ? z - 1 : z) * Hn + x], hd = HG[(z < Hn - 1 ? z + 1 : z) * Hn + x];
			Vec3 nn = v3norm(v3((hl - hr) / (2 * dx), 1.0f, (hu - hd) / (2 * dz)));
			v[i].p[0] = (x / (float)(Hn - 1) - .5f) * WX; v[i].p[1] = HG[i]; v[i].p[2] = (z / (float)(Hn - 1) - .5f) * WZ;
			v[i].n[0] = nn.x; v[i].n[1] = nn.y; v[i].n[2] = nn.z;
			v[i].uv[0] = x / (float)(Hn - 1); v[i].uv[1] = 1 - z / (float)(Hn - 1);
		}
	int k = 0;
	for (int z = 0; z < Hn - 1; z++)
		for (int x = 0; x < Hn - 1; x++) {
			int a = z * Hn + x, b2 = a + 1, c = a + Hn, d = c + 1;
			ix[k++] = a; ix[k++] = c; ix[k++] = b2; ix[k++] = b2; ix[k++] = c; ix[k++] = d;
		}
	g_terrain = gfx_mesh_create(v, Hn * Hn, ix, k);
	free(v); free(ix);
	/* agua: plano grande a y=2.4 */
	Vtx w[4];
	memset(w, 0, sizeof w);
	float ws[4][2] = {{-1000, -1000}, {1000, -1000}, {-1000, 1000}, {1000, 1000}};
	for (int i = 0; i < 4; i++) { w[i].p[0] = ws[i][0]; w[i].p[1] = 2.4f; w[i].p[2] = ws[i][1]; w[i].n[1] = 1; }
	u16 wi[6] = {0, 2, 1, 1, 2, 3};
	g_water = gfx_mesh_create(w, 4, wi, 6);
	return 0;
}

/* --------------------------------------------------------------- carga */
static int ld_step = 0;

static void make_flash_tex(void) {
	u8 px[64 * 64 * 4];
	for (int y = 0; y < 64; y++)
		for (int x = 0; x < 64; x++) {
			float d = sqrtf((x - 31.5f) * (x - 31.5f) + (y - 31.5f) * (y - 31.5f)) / 32.0f;
			float r, g, b, a;
			if (d <= .3f) { float k = d / .3f; r = 255; g = 255 + (208 - 255) * k; b = 255 + (96 - 255) * k; a = 1; }
			else if (d <= 1) { float k = (d - .3f) / .7f; r = 255; g = 208 + (120 - 208) * k; b = 96 * (1 - k); a = 1 - k; }
			else { r = 255; g = 120; b = 0; a = 0; }
			u8 *p = &px[(y * 64 + x) * 4];
			p[0] = (u8)(a * 255); p[1] = (u8)r; p[2] = (u8)g; p[3] = (u8)b; /* ARGB */
		}
	t_flash = gfx_tex_create(64, 64, px);
}

static void reset(void);
static void music_sync(void);

int game_load_step(const char *root) {
	if (ld_step == 0) snprintf(ROOT, sizeof ROOT, "%s", root);
	dbg("load step %d", ld_step);
	switch (ld_step++) {
	case 0: t_font = load_tex("font.tex"); t_logo = load_tex("logo.tex"); make_flash_tex(); break;
	case 1: load_save(); audio_init(ROOT); break;
	case 2: skins[0].tex[0] = load_tex("jonesy0.tex"); skins[0].tex[1] = load_tex("jonesy1.tex"); skins[0].tex[2] = load_tex("jonesy2.tex"); break;
	case 3: skins[1].tex[0] = load_tex("freddy0.tex"); skins[1].tex[1] = load_tex("freddy1.tex"); skins[1].notint = 1; break;
	case 4: skins[2].tex[0] = load_tex("frenni0.tex"); skins[2].notint = 1; t_shotgun = load_tex("shotgun0.tex"); break;
	case 5: load_mesh(&skins[0].m, "jonesy.msh"); load_mesh(&skins[1].m, "freddy.msh"); break;
	case 6: load_mesh(&skins[2].m, "frenni.msh"); load_mesh(&m_shotgun, "shotgun.msh"); break;
	case 7: load_mesh(&m_chest, "chest.msh"); load_mesh(&m_jug, "chugjug.msh"); break;
	case 8: t_map = load_tex("map.tex"); t_mini = load_tex("mini.tex"); t_cover[0] = load_tex("cover0.tex"); t_cover[1] = load_tex("cover1.tex"); break;
	case 9: load_terrain();
		{
			static const float prof[8][2] = {{0, 0}, {.16f, 0}, {.2f, .05f}, {.2f, .3f}, {.13f, .42f}, {.07f, .48f}, {.07f, .56f}, {0, .56f}};
			g_slurp = make_lathe(prof, 8, 16, NULL);
			slurp_body_idx = g_slurp->nv;
			g_slurp->nv = 0;
			g_beam = make_cyl(.5f, 28, 12);
			g_storm = make_cyl(1, 260, 64);
			for (int i = 0; i < 3; i++) {
				Skin *s = &skins[i];
				s->sg = s->m.nb > 3 && s->m.bpos[3].x < 0 ? -1.0f : 1.0f;
			}
		}
		break;
	case 10:
		if (SAVE.skin >= 0 && SAVE.skin <= 2) OPT.skin = SAVE.skin;
		reset();
		music_sync();
		break;
	default: return 100;
	}
	return ld_step * 100 / 11;
}

/* ------------------------------------------------------------ jugador/IA */
static Ent *new_ent(void) {
	Ent *e = &ents[nents++];
	memset(e, 0, sizeof *e);
	e->used = 1;
	e->hp = 100;
	e->ground = 1;
	return e;
}
static void init_pose(Ent *e) {
	Skin *s = &skins[e->skin];
	e->hy = s->m.bpos[0].y;
	for (int i = 0; i < s->m.nb; i++) e->lpos[i] = s->m.blocal[i];
}

static int alive_count(void) {
	int n = 0;
	for (int i = 0; i < nents; i++)
		if (!ents[i].dead) n++;
	return n;
}

static int stormInside(const Ent *e) { return hypotf(e->x - st.cx, e->z - st.cz) > st.r; }

static void startPhase(void) {
	st.fx = st.cx; st.fz = st.cz; st.fr = st.r;
	float a = R(0, 6.28f), d = maxf(0, st.r - PH[st.ph].r) * R(.1f, .7f);
	st.tx = st.cx + cosf(a) * d; st.tz = st.cz + sinf(a) * d; st.tr = PH[st.ph].r;
	st.t0 = T; st.wait = 1;
}
static void stormStep(void) {
	float e = T - st.t0;
	if (st.wait) {
		if (e >= PH[st.ph].w) { st.wait = 0; st.t0 = T; }
	} else {
		float k = minf(1, e / PH[st.ph].s);
		st.cx = st.fx + (st.tx - st.fx) * k; st.cz = st.fz + (st.tz - st.fz) * k; st.r = st.fr + (st.tr - st.fr) * k;
		if (k >= 1 && st.ph < 4) { st.ph++; startPhase(); }
	}
}

static void hsl2rgb(float h, float s, float l, float *o) {
	float q = l < .5f ? l * (1 + s) : l + s - l * s, p = 2 * l - q;
	float t[3] = {h + 1 / 3.0f, h, h - 1 / 3.0f};
	for (int i = 0; i < 3; i++) {
		float tt = t[i];
		if (tt < 0) tt += 1;
		if (tt > 1) tt -= 1;
		o[i] = tt < 1 / 6.0f ? p + (q - p) * 6 * tt : tt < .5f ? q : tt < 2 / 3.0f ? p + (q - p) * (2 / 3.0f - tt) * 6 : p;
	}
}

static void reset(void) {
	nents = 0; nloot = 0; ntrs = 0; nspk = 0; elims = 0; T = 0; over = 0; endShow = 0;
	memset(feed_t, 0, sizeof feed_t);
	memset(feed_txt, 0, sizeof feed_txt);
	float px, pz;
	randLand(8, 0, 0, 240, &px, &pz);
	P = new_ent();
	P->me = 1; P->x = px; P->z = pz; P->y = gy(px, pz); strcpy(P->name, "Tu");
	P->skin = OPT.skin; P->mag = 5; P->shells = 10; P->inv_slurp = 1; P->inv_chug = 0; P->sel = 0;
	P->token = 0;
	init_pose(P);
	yaw = atan2f(-px, -pz); pitch = -.1f; kick = 0; camOff = 0;
	for (int i = 0; i < OPT.bots && nents < MAXENT; i++) {
		float x, z;
		randLand(8, 0, 0, 240, &x, &z);
		Ent *b = new_ent();
		b->x = x; b->z = z; b->y = gy(x, z);
		snprintf(b->name, sizeof b->name, "Jugador %d", i + 2);
		b->skin = rnd() < .3f ? 1 : 0;
		b->hastint = 1;
		hsl2rgb(rnd(), .45f, .65f, b->tint);
		b->cd = R(1, 3); b->tx = x; b->tz = z;
		init_pose(b);
	}
	P->fall = 1; P->y = gy(P->x, P->z) + 230; P->vy = 0; pitch = -.5f;
	for (int i = 1; i < nents; i++) {
		Ent *b = &ents[i];
		b->fall = 1; b->y = gy(b->x, b->z) + R(200, 300); b->dir = R(0, 6.28f);
	}
	feed("El autobus te dejo saltar!");
	for (int gx = 0; gx < 5; gx++)
		for (int gz = 0; gz < 5; gz++) {
			if (rnd() < .12f || nloot >= 30) continue;
			float x = 0, z = 0;
			int ok = 0;
			for (int k = 0; k < 40 && !ok; k++) {
				x = (gx / 5.0f - .5f) * WX + R(8, WX / 5 - 8);
				z = (gz / 5.0f - .5f) * WZ + R(8, WZ / 5 - 8);
				ok = gy(x, z) > 8;
			}
			if (!ok) continue;
			Loot *l = &loot[nloot++];
			l->t = 0; l->x = x; l->z = z; l->done = 0; l->beam = 1; l->rot = R(0, 6.28f);
		}
	for (int i = 0; i < 10; i++) {
		float x, z;
		randLand(8, 0, 0, 240, &x, &z);
		Loot *l = &loot[nloot++];
		l->t = i < 6 ? 1 : 2; l->x = x; l->z = z; l->done = 0; l->beam = 0; l->rot = 0;
	}
	float sx, sz;
	randLand(8, 0, 0, 110, &sx, &sz);
	memset(&st, 0, sizeof st);
	st.cx = sx; st.cz = sz; st.r = 380; st.fx = sx; st.fz = sz; st.fr = 380; st.tx = sx; st.tz = sz; st.tr = 380;
	startPhase();
}

/* ------------------------------------------------------------------ fx */
static void spark(Vec3 p, const float *col) {
	if (nspk >= 96) return;
	Spark *s = &spk[nspk++];
	s->p = p; s->t = 0; memcpy(s->col, col, 12);
}
static void spark_hex(Vec3 p, u32 hex) {
	float c[3] = {((hex >> 16) & 255) / 255.0f, ((hex >> 8) & 255) / 255.0f, (hex & 255) / 255.0f};
	spark(p, c);
}
static void tracer(Vec3 o, Vec3 d, float len, u32 hex) {
	if (ntrs >= 64) return;
	Tracer *q = &trs[ntrs++];
	q->o = o; q->d = d; q->len = len; q->t = 0; q->hit = 0;
	q->col[0] = ((hex >> 16) & 255) / 255.0f; q->col[1] = ((hex >> 8) & 255) / 255.0f; q->col[2] = (hex & 255) / 255.0f;
}
static void fx_step(float dt) {
	for (int i = ntrs - 1; i >= 0; i--) {
		Tracer *q = &trs[i];
		q->t += dt * 230;
		float tail = maxf(0, q->t - 2.2f);
		if (tail >= q->len) { trs[i] = trs[--ntrs]; continue; }
		if (!q->hit && q->t >= q->len) { q->hit = 1; spark(v3add(q->o, v3mul(q->d, q->len)), q->col); }
	}
	for (int i = nspk - 1; i >= 0; i--) {
		spk[i].t += dt;
		if (spk[i].t > .25f) spk[i] = spk[--nspk];
	}
}

static void shot_sound(float v) { if (OPT.sound) audio_sfx(SND_SHOT, clampf(v, 0, 1)); }

/* ----------------------------------------------------------- combate */
static void end_game(int win);
static void kill_ent(Ent *e, Ent *src) {
	e->dead = 1; e->deadT = 0;
	char b[100];
	snprintf(b, sizeof b, "%s elimino a %s", src ? src->name : "La tormenta", e->name);
	feed(b);
	if (src && src->me) elims++;
	if (e->me) end_game(0);
	else if (alive_count() == 1 && !P->dead) end_game(1);
}
static void hurt(Ent *e, float d, Ent *src) {
	if (e->dead) return;
	if (e->sh > 0) { float s = minf(e->sh, d); e->sh -= s; d -= s; }
	e->hp -= d;
	if (e->me) dmgT = .2f;
	if (e->hp <= 0) kill_ent(e, src);
}
static void end_game(int win) {
	over = 1; endWin = win; endT = win ? .8f : 1.4f; endShow = 0;
}

static float terrain_dist(Vec3 o, Vec3 v, float mx) {
	for (float s = 1.5f; s < mx; s += 1.5f) {
		float x = o.x + v.x * s, y = o.y + v.y * s, z = o.z + v.z * s;
		if (y < gy(x, z)) return s;
	}
	return mx;
}
static Vec3 aim_dir(void) { return v3norm(v3sub(camTgt, camPos)); }

static void do_reload(void) {
	if (P->reload > 0 || P->mag >= 5 || P->shells <= 0) return;
	P->reload = 1.6f;
}
static void fire(void) {
	if (P->dance || P->cd > 0 || P->sel != 0 || P->use_k || P->reload > 0 || P->dead) return;
	if (P->mag <= 0) { do_reload(); return; }
	P->mag--; P->cd = .95f;
	Vec3 d = aim_dir(), o = camPos, mz = P->muzzle;
	float acc[MAXENT];
	memset(acc, 0, sizeof acc);
	for (int i = 0; i < 8; i++) {
		Vec3 v = v3norm(v3add(d, v3(R(-.04f, .04f), R(-.04f, .04f), R(-.04f, .04f))));
		int best = -1; float bt = 55, bmul = 1;
		for (int k = 1; k < nents; k++) {
			Ent *b = &ents[k];
			if (b->dead) continue;
			static const float parts[2][3] = {{1.62f, .24f, 2}, {.85f, .55f, 1}};
			for (int q = 0; q < 2; q++) {
				Vec3 c = v3sub(v3(b->x, b->y + parts[q][0], b->z), o);
				float t = v3dot(c, v);
				if (t < 0 || t > bt) continue;
				if (v3dot(c, c) - t * t < parts[q][1] * parts[q][1]) { bt = t; best = k; bmul = parts[q][2]; }
			}
		}
		float td = terrain_dist(o, v, 55), L = td;
		u32 col = 0xd8c080;
		if (best >= 0 && bt < td) {
			float dm = roundf((bt < 12 ? 11 : maxf(3, 11 - (bt - 12) * .2f)) * bmul);
			acc[best] += dm; L = bt; col = 0xff5533;
		}
		Vec3 end = v3add(o, v3mul(v, L)), dir = v3sub(end, mz);
		float len = v3len(dir);
		if (len > .2f) tracer(mz, v3norm(dir), len, col);
	}
	for (int k = 1; k < nents; k++)
		if (acc[k] > 0) {
			hurt(&ents[k], acc[k], P);
			hitT = .18f; hitDead = ents[k].dead;
		}
	P->recoil = .2f; P->flash = .07f; kick = .06f;
	shot_sound(1);
	if (P->mag <= 0 && P->shells > 0) P->reload_delay = .5f;
}
static float cam_dist2_fwd(const Ent *e) {
	float dx = camPos.x - e->x, dy = camPos.y - e->y, dz = camPos.z - e->z;
	return dx * dx + dy * dy + dz * dz;
}
static void bot_shot(Ent *b, Ent *tg) {
	Vec3 mz = cam_dist2_fwd(b) < 90.0f * 90.0f ? b->muzzle : v3(b->x, b->y + 1.3f, b->z);
	b->recoil = .2f; b->flash = .07f;
	for (int i = 0; i < 5; i++) {
		Vec3 e = v3(tg->x + R(-1.2f, 1.2f), tg->y + 1.1f + R(-.6f, .6f), tg->z + R(-1.2f, 1.2f));
		Vec3 dir = v3sub(e, mz);
		float len = v3len(dir);
		tracer(mz, v3norm(dir), len, 0xd8c080);
	}
	shot_sound(.8f / (1 + hypotf(b->x - P->x, b->z - P->z) / 12));
}

/* --------------------------------------------------------- movimiento */
static int try_move(Ent *e, float dx, float dz) {
	float nx = e->x + dx, nz = e->z + dz, ny = gy(nx, nz);
	if (ny > WL && ny - e->y < .15f + hypotf(dx, dz) * 1.6f) { e->x = nx; e->z = nz; return 1; }
	if (dx != 0 && dz != 0) return try_move(e, dx, 0) || try_move(e, 0, dz);
	return 0;
}
static void phys(Ent *e, float dt) {
	float g = gy(e->x, e->z);
	e->vy -= 22 * dt; e->y += e->vy * dt;
	if (e->y <= g) { e->y = g; e->vy = 0; }
	e->ground = e->y <= g + .01f;
}
static void step_fall(Ent *e, float dt, float mx, float my) {
	float g0 = gy(e->x, e->z), h = e->y - g0;
	if (e->me) {
		float fx = sinf(yaw), fz = cosf(yaw), rx = -cosf(yaw), rz = sinf(yaw);
		float l = hypotf(mx, my);
		if (l < 1e-4f) l = 1;
		float sp = h > 45 ? 16 : 9;
		e->x = clampf(e->x + (fx * mx + rx * my) / l * sp * dt, -WX / 2 + 8, WX / 2 - 8);
		e->z = clampf(e->z + (fz * mx + rz * my) / l * sp * dt, -WZ / 2 + 8, WZ / 2 - 8);
	}
	e->y -= (h > 45 ? 48 : 10 + (h / 45) * 38) * dt;
	float g = gy(e->x, e->z);
	if (e->y <= g) {
		e->y = g; e->vy = 0; e->fall = 0; e->ground = 1;
		if (g <= WL + .05f) { float nx, nz; randLand(8, e->x, e->z, 40, &nx, &nz); e->x = nx; e->z = nz; e->y = gy(nx, nz); }
		for (int k = 0; k < 6; k++) spark_hex(v3(e->x + R(-.7f, .7f), e->y + .25f, e->z + R(-.7f, .7f)), 0xcbbd9a);
		if (e->me) feed("Aterrizaste!");
	}
}

/* ----------------------------------------------------------- objetos */
static const struct { float t, hp, sh; const char *n; } ITEM[2] = {{2.5f, 25, 25, "Slurp Juice"}, {4, 100, 100, "Chug Jug"}};
static void use_item(int k) {
	if (P->fall || P->use_k || P->dead) return;
	if ((k == 1 ? P->inv_slurp : P->inv_chug) <= 0) return;
	if (P->hp >= 100 && P->sh >= 100) return;
	P->use_k = k; P->use_t = 0;
}
static int interact(void) {
	int nr = -1;
	float nd = 3.5f;
	for (int i = 0; i < nloot; i++) {
		if (loot[i].done) continue;
		float d = hypotf(loot[i].x - P->x, loot[i].z - P->z);
		if (d < nd) { nd = d; nr = i; }
	}
	return nr;
}

/* token pirata */
static int pir_on, pir_n, pir_k = -1;
static double pir_t0;
static int pir_count(void) {
	if (pir_n) return pir_n;
	long n;
	u8 *b = read_file("pir/count.txt", &n);
	if (b) { b[n] = 0; pir_n = atoi((char *)b); free(b); }
	return pir_n;
}
static void pirate_stop(void) {
	pir_on = 0; pir_k = -1;
	audio_sfx_stop(SND_PIRATE);
}
static void pirate_token(void) {
	P->token = 1; SAVE.token = 1; save_game(); pendingToken = 1;
	feed("Token pirata encontrado!");
	if (pir_count() > 0) {
		pir_on = 1; pir_k = -1; pir_t0 = NOW;
		if (OPT.sound) audio_sfx(SND_PIRATE, 1.0f);
	}
}
static void pirate_tick(void) {
	if (!pir_on) return;
	float t = audio_sfx_time(SND_PIRATE);
	if (t < 0) t = (float)((NOW - pir_t0) / 1000.0);
	int k = (int)(t * 15);
	if (k >= pir_n) { pirate_stop(); return; }
	if (k != pir_k) {
		char nm[40];
		snprintf(nm, sizeof nm, "pir/%03d.tex", k);
		long n;
		u8 *b = read_file(nm, &n);
		if (b) {
			if (!t_pir) t_pir = gfx_tex_create((int)be32(b), (int)be32(b + 4), b + 8);
			else gfx_tex_update(t_pir, b + 8);
			free(b);
		}
		pir_k = k;
	}
}

static void add_coins(int n) {
	SAVE.coins += n; save_game();
	char b[40];
	snprintf(b, sizeof b, "+%d monedas", n);
	feed(b); toast(b);
}
static void pick(int li) {
	Loot *l = &loot[li];
	l->done = 1;
	if (l->t == 0) {
		P->shells += 6; P->inv_slurp += 1;
		if (rnd() < .5f) P->inv_chug += 1;
		feed(P->inv_chug ? "Cofre abierto: +6 cartuchos, Slurp y Chug Jug" : "Cofre abierto: +6 cartuchos, Slurp");
		l->beam = 0;
		if (!P->token && !SAVE.token && rnd() < 1.0f / 50) pirate_token();
		if (rnd() < 1.0f / 40) add_coins(1 + (int)(rnd() * 1000));
		for (int k = 0; k < 10; k++) spark_hex(v3(l->x + R(-.7f, .7f), gy(l->x, l->z) + R(.3f, 1.2f), l->z + R(-.7f, .7f)), 0xffd24a);
	} else {
		if (l->t == 1) P->inv_slurp++; else P->inv_chug++;
		char b[60];
		snprintf(b, sizeof b, "Recogiste %s", ITEM[l->t - 1].n);
		feed(b);
	}
}

/* emotes */
static const char *EMO_NAME[8] = {"Bailar", "67", "", "", "Parar", "", "", ""};
static int wheel_open, wheel_sel;
static int emote_locked(int k) { return k == 1 && !SAVE.owned[2]; }
static void wheel_run(int k) {
	if (k == 0) { if (P->dance && !P->emo) return; P->emo = 0; P->dance = 1; }
	else if (k == 1) {
		if (emote_locked(1)) { toast("Compra el emote 67 en la tienda"); return; }
		if (P->dance && P->emo == 1) return;
		P->emo = 1; P->dance = 1;
	} else if (k == 4) { P->dance = 0; P->emo = 0; }
}
static void wheel_aim(float x, float y, float mn) {
	if (hypotf(x, y) < mn) return;
	wheel_sel = ((int)roundf(atan2f(x, -y) / (PI_F / 4)) + 8) % 8;
}

/* ------------------------------------------------------- animacion */
static float cam_dist2(const Ent *e) {
	float dx = camPos.x - e->x, dy = camPos.y - e->y, dz = camPos.z - e->z;
	return dx * dx + dy * dy + dz * dz;
}
#define SETR(i, a, b, c) do { e->rot[i][0] = (a); e->rot[i][1] = (b); e->rot[i][2] = (c); } while (0)

static void anim_char(Ent *e, float dt, double now) {
	Skin *S = &skins[e->skin];
	float sg = S->sg;
	int nb = S->m.nb;
	e->gun_vis = 1; e->flash_vis = 0;
	float gunz = .45f, pvx = 0;
	float hipsx = 0, hipsy = e->hy;
	/* indices: hips0 chest1 head2 ul3 ll4 ur5 lr6 tl7 cl8 tr9 cr10 */
	if (e->fall) {
		float w = sinf((float)now / 70) * .08f;
		e->lx = e->x; e->lz = e->z; e->lxv = 1; e->spd = 0; e->gun_vis = 0;
		SETR(0, 1.1f, 0, w); hipsx = 0;
		SETR(1, -.2f, 0, 0); SETR(2, -.7f, 0, 0);
		SETR(3, 0, 0, sg * 1.35f); SETR(5, 0, 0, -sg * 1.35f);
		SETR(4, -.2f, 0, 0); SETR(6, -.2f, 0, 0);
		SETR(7, -.35f + w, 0, sg * .15f); SETR(9, -.35f - w, 0, -sg * .15f);
		SETR(8, .5f, 0, 0); SETR(10, .5f, 0, 0);
	} else if (e->dance && e->emo == 1) {
		e->dt += dt;
		float t = e->dt, s = sinf(t * 10), a = fabsf(sinf(t * 10));
		e->lx = e->x; e->lz = e->z; e->lxv = 1; e->spd = 0; e->gun_vis = 0;
		SETR(0, 0, 0, 0); hipsx = 0; hipsy = e->hy - a * .03f;
		SETR(1, 0, 0, 0); SETR(2, sinf(t * 5) * .08f, 0, 0);
		SETR(3, -1.45f + .4f * s, 0, -sg * .3f); SETR(5, -1.45f - .4f * s, 0, sg * .3f);
		SETR(4, -.4f, sg * 1.57f, 0); SETR(6, -.4f, -sg * 1.57f, 0);
		SETR(7, -.1f, 0, 0); SETR(9, -.1f, 0, 0); SETR(8, .2f, 0, 0); SETR(10, .2f, 0, 0);
	} else if (e->dance) {
		e->dt += dt;
		float t = e->dt, b = t * 7.85f, sn = sinf(b), bn = fabsf(sn) * .35f;
		int ph3 = (int)floorf(t / 3.2f) % 3;
		e->lx = e->x; e->lz = e->z; e->lxv = 1; e->spd = 0; e->gun_vis = 0;
		SETR(0, 0, 0, sn * .14f); hipsx = sn * .05f; hipsy = e->hy - bn * .12f;
		SETR(1, 0, sn * .12f, -sn * .12f); SETR(2, sinf(b * 2) * .08f, sn * .18f, 0);
		SETR(7, -bn * .8f, 0, 0); SETR(9, -bn * .8f, 0, 0); SETR(8, bn * 1.2f, 0, 0); SETR(10, bn * 1.2f, 0, 0);
		if (ph3 == 0) {
			SETR(3, -.5f - .4f * sn, 0, sg * .7f); SETR(5, -.5f + .4f * sn, 0, -sg * .7f);
			SETR(4, -1.8f, 0, 0); SETR(6, -1.8f, 0, 0);
		} else if (ph3 == 1) {
			float k = sinf(b * 2);
			SETR(3, 0, 0, sg * (1.5f + .45f * k)); SETR(5, 0, 0, -sg * (1.5f + .45f * k));
			SETR(4, -.3f, 0, 0); SETR(6, -.3f, 0, 0);
		} else {
			SETR(3, .8f * sn, 0, sg * .25f); SETR(5, -.8f * sn, 0, -sg * .25f);
			SETR(4, -1, 0, 0); SETR(6, -1, 0, 0);
		}
	} else {
		e->dt = 0;
		SETR(0, 0, 0, 0); hipsx = 0;
		float sp = e->lxv ? hypotf(e->x - e->lx, e->z - e->lz) / maxf(dt, 1e-3f) : 0;
		e->lx = e->x; e->lz = e->z; e->lxv = 1;
		e->spd += (minf(sp, 10) - e->spd) * minf(1, dt * 10);
		float s = minf(1, e->spd / 5);
		if (e->spd > .3f) e->ph += dt * (5 + e->spd * .9f);
		float ph = e->ph;
		int air = !e->ground;
		float pit = e->me ? pitch : 0;
		e->recoil = maxf(0, e->recoil - dt);
		float rc = e->recoil, cd = e->cd;
		float sw = sinf(ph) * .75f * s;
		SETR(7, air ? -.5f : sw, 0, 0); SETR(9, air ? -.2f : -sw, 0, 0);
		SETR(8, air ? .9f : (.5f + .5f * sinf(ph + 1.4f)) * .9f * s, 0, 0);
		SETR(10, air ? .5f : (.5f + .5f * sinf(ph + 4.54f)) * .9f * s, 0, 0);
		float ax = -1.25f - pit - rc * 2.2f;
		SETR(3, ax, -sg * .38f, 0); SETR(5, ax, sg * .38f, 0);
		float pump = 0;
		if (cd < .9f && cd > .3f) pump = sinf((.9f - cd) / .6f * PI_F);
		SETR(4, -.4f - pump * .4f, -sg * .5f, 0); SETR(6, -.4f, sg * .5f, 0);
		SETR(1, -pit * .35f - rc * .9f + sinf((float)now / 700) * .012f, sinf(ph) * .07f * s, 0);
		SETR(2, -pit * .5f + rc * .5f, 0, 0);
		hipsy = e->hy + fabsf(sinf(ph)) * .035f * s;
		pvx = -pit - rc * 2.2f;
		gunz = .45f - rc * 1.1f - pump * .05f;
		if (e->flash > 0) { e->flash -= dt; e->flash_vis = 1; e->flash_sc = R(.7f, 1.2f); }
	}
	/* posiciones locales: hips con override, resto bind (los huesos 11-12 los mueve el jiggle) */
	e->lpos[0] = v3(hipsx, hipsy, S->m.blocal[0].z);
	for (int i = 1; i < nb && i < 11; i++) e->lpos[i] = S->m.blocal[i];
	for (int i = 11; i < nb; i++) if (!e->jig[i - 11].init) e->lpos[i] = S->m.blocal[i];
	/* pose mundo (espacio del personaje) de los huesos normales */
	for (int i = 0; i < nb; i++) {
		if (i >= 11) continue;
		Mat4 T4 = m4trans(e->lpos[i].x, e->lpos[i].y, e->lpos[i].z);
		Mat4 R4 = m4euler(e->rot[i][0], e->rot[i][1], e->rot[i][2]);
		Mat4 L = m4mul(&T4, &R4);
		int par = S->m.bpar[i];
		e->W[i] = par < 0 ? L : m4mul(&e->W[par], &L);
	}
	/* jiggle (fisicas) para los huesos extra */
	if (nb > 11) {
		Mat4 cw = m4mul(&e->model, &e->W[1]);
		Mat4 rotT = m4id();
		for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) rotT.m[r * 4 + c] = cw.m[c * 4 + r]; /* inversa de la rotacion */
		int far = cam_dist2(e) > 900;
		static const float K[2] = {170, 190};
		for (int j = 0; j < 2 && 11 + j < nb; j++) {
			Vec3 r = S->m.blocal[11 + j];
			Vec3 JP = m4pt(&cw, r);
			float d2 = 0;
			if (e->jig[j].init) { Vec3 dd = v3sub(e->jig[j].q, JP); d2 = v3dot(dd, dd); }
			if (!e->jig[j].init || far || d2 > .25f) {
				e->jig[j].q = JP; e->jig[j].v = v3(0, 0, 0); e->jig[j].init = 1;
				e->lpos[11 + j] = r;
				continue;
			}
			int n = (int)ceilf(dt * 90);
			if (n > 4) n = 4;
			float h = minf(dt, .05f) / (n ? n : 1);
			for (int s = 0; s < n; s++) {
				Vec3 JO = v3mul(v3sub(JP, e->jig[j].q), K[j] * h);
				e->jig[j].v = v3mul(v3add(e->jig[j].v, JO), expf(-9 * h));
				e->jig[j].q = v3add(e->jig[j].q, v3mul(e->jig[j].v, h));
			}
			Vec3 JO = v3sub(e->jig[j].q, JP);
			float l = v3len(JO);
			if (l > .045f) JO = v3mul(JO, .045f / l);
			e->jig[j].q = v3add(JP, JO);
			e->lpos[11 + j] = v3add(m4dir(&rotT, JO), r);
		}
		for (int i = 11; i < nb; i++) {
			Mat4 L = m4trans(e->lpos[i].x, e->lpos[i].y, e->lpos[i].z);
			int par = S->m.bpar[i];
			e->W[i] = m4mul(&e->W[par], &L);
		}
	}
	/* escopeta: chest * T(pv) * Rx(pitch) * T(gun) */
	Mat4 a = m4trans(0, S->m.bpos[3].y - S->m.bpos[1].y, 0), b = m4rotx(pvx), c = m4trans(0, -.2f, gunz);
	Mat4 ab = m4mul(&a, &b), abc = m4mul(&ab, &c);
	Mat4 cg = m4mul(&e->W[1], &abc);
	e->gunM = m4mul(&e->model, &cg);
	e->muzzle = m4pt(&e->gunM, v3(0, 0, .45f));
}

/* ------------------------------------------------------- entrada/menus */
enum { ST_MENU, ST_PLAY, ST_PAUSE, ST_END, ST_CTL, ST_OPT, ST_SKIN, ST_SHOP, ST_TOKEN };
static int state = ST_MENU, cursor = 0, quit = 0;
static u32 prevHeld;
int game_wants_quit(void) { return quit; }

typedef struct { const char *name, *sub; int price; int type; /* 0 cancion 1 emote */ int songId, cover; } ShopItem;
static const ShopItem SHOP[3] = {
	{"Los Padrinos Tragicos", "Adrity 35 - cancion de fondo del menu", 200, 0, 0, 0},
	{"Esa Estrella Era Mi Lujo", "Patricio Rey y sus Redonditos de Ricota - cancion de fondo", 200, 0, 1, 1},
	{"Emote 67", "Sube y baja los brazos, uno y luego el otro - rueda de emotes", 100, 1, -1, -1}};

static void music_sync(void) {
	int want = (state != ST_PLAY && state != ST_PAUSE && state != ST_END && OPT.sound) ? SAVE.song : -1;
	if (want >= 0 && !SAVE.owned[want]) want = -1;
	audio_music(want);
}
static int shop_price(int i) { return SAVE.token ? 0 : SHOP[i].price; }

static void start_game(void) {
	reset();
	started = 1; paused = 0; over = 0; wheel_open = 0;
	state = ST_PLAY; music_sync();
}
static void to_menu(void) {
	started = 0; paused = 0; over = 0; wheel_open = 0;
	pirate_stop();
	state = ST_MENU; cursor = 0; music_sync();
	if (pendingToken) { pendingToken = 0; state = ST_TOKEN; }
}

/* ------------------------------------------------------- dibujo 2D */
static void ui_mat(GfxTex *t, float r, float g, float b, float a) {
	GfxMat m;
	memset(&m, 0, sizeof m);
	m.tex = t; m.tint[0] = r; m.tint[1] = g; m.tint[2] = b; m.tint[3] = a;
	m.blend = a < 1.0f || t ? BLEND_ALPHA : BLEND_NONE;
	gfx_set_mat(&m);
	gfx_set_model(NULL);
}
static void put_quad(Vtx *v, float x, float y, float w, float h, float u0, float v0, float u1, float v1) {
	int o[6] = {0, 2, 1, 1, 2, 3};
	float QX[4] = {x, x + w, x, x + w}, QY[4] = {y, y, y + h, y + h};
	float QU[4] = {u0, u1, u0, u1}, QV[4] = {v0, v0, v1, v1};
	for (int i = 0; i < 6; i++) {
		memset(&v[i], 0, sizeof(Vtx));
		v[i].p[0] = QX[o[i]]; v[i].p[1] = QY[o[i]]; v[i].p[2] = 0; v[i].n[2] = 1;
		v[i].uv[0] = QU[o[i]]; v[i].uv[1] = QV[o[i]];
	}
}
static void ui_rect(float x, float y, float w, float h, float r, float g, float b, float a) {
	u32 hd;
	Vtx *v = (Vtx *)gfx_dyn_alloc(6, &hd);
	if (!v) return;
	put_quad(v, x, y, w, h, 0, 0, 1, 1);
	ui_mat(NULL, r, g, b, a);
	gfx_draw_verts(hd, 0, 6);
}
static void ui_tex(GfxTex *t, float x, float y, float w, float h, float a) {
	u32 hd;
	Vtx *v = (Vtx *)gfx_dyn_alloc(6, &hd);
	if (!v) return;
	put_quad(v, x, y, w, h, 0, 0, 1, 1);
	ui_mat(t, 1, 1, 1, a);
	gfx_draw_verts(hd, 0, 6);
}
static float text_w(const char *s, float sz) { return (float)strlen(s) * sz * .6f; }
static void ui_text(float x, float y, float sz, const char *s, float r, float g, float b, float a) {
	int n = (int)strlen(s);
	if (n <= 0) return;
	u32 hd;
	Vtx *v = (Vtx *)gfx_dyn_alloc(n * 6, &hd);
	if (!v) return;
	int cnt = 0;
	for (int i = 0; i < n; i++) {
		int c = (unsigned char)s[i];
		if (c < 32 || c > 126) c = '?';
		if (c == ' ') continue;
		int k = c - 32, col = k % 16, row = k / 16;
		put_quad(v + cnt * 6, x + i * sz * .6f, y, sz * .8f, sz, col / 16.0f, row / 6.0f, (col + 1) / 16.0f, (row + 1) / 6.0f);
		cnt++;
	}
	if (!cnt) return;
	ui_mat(t_font, r, g, b, a);
	gfx_draw_verts(hd, 0, cnt * 6);
}
static void ui_text_c(float cx, float y, float sz, const char *s, float r, float g, float b, float a) {
	ui_text(cx - text_w(s, sz) / 2, y, sz, s, r, g, b, a);
}
static void ui_text_shadow(float x, float y, float sz, const char *s, float r, float g, float b) {
	ui_text(x + 2, y + 2, sz, s, 0, 0, 0, .8f);
	ui_text(x, y, sz, s, r, g, b, 1);
}
static void ui_poly(const float (*pt)[2], int n, float r, float g, float b, float a) {
	u32 hd;
	Vtx *v = (Vtx *)gfx_dyn_alloc(n * 3, &hd);
	if (!v) return;
	float cx = 0, cy = 0;
	for (int i = 0; i < n; i++) { cx += pt[i][0]; cy += pt[i][1]; }
	cx /= n; cy /= n;
	for (int i = 0; i < n; i++) {
		int j = (i + 1) % n;
		float c[3][2] = {{cx, cy}, {pt[i][0], pt[i][1]}, {pt[j][0], pt[j][1]}};
		for (int k = 0; k < 3; k++) {
			Vtx *q = &v[i * 3 + k];
			memset(q, 0, sizeof *q);
			q->p[0] = c[k][0]; q->p[1] = c[k][1]; q->n[2] = 1;
		}
	}
	ui_mat(NULL, r, g, b, a);
	gfx_draw_verts(hd, 0, n * 3);
}
static void ui_disc(float cx, float cy, float rad, float r, float g, float b, float a) {
	float pt[24][2];
	for (int i = 0; i < 24; i++) { pt[i][0] = cx + cosf(i / 24.0f * 2 * PI_F) * rad; pt[i][1] = cy + sinf(i / 24.0f * 2 * PI_F) * rad; }
	ui_poly(pt, 24, r, g, b, a);
}
static void ui_line(float x0, float y0, float x1, float y1, float w, float r, float g, float b, float a) {
	float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy);
	if (l < 1e-3f) return;
	float nx = -dy / l * w / 2, ny = dx / l * w / 2;
	float pt[4][2] = {{x0 + nx, y0 + ny}, {x1 + nx, y1 + ny}, {x1 - nx, y1 - ny}, {x0 - nx, y0 - ny}};
	ui_poly(pt, 4, r, g, b, a);
}
static void ui_frame(float x, float y, float w, float h, float t, float r, float g, float b) {
	ui_rect(x, y, w, t, r, g, b, 1); ui_rect(x, y + h - t, w, t, r, g, b, 1);
	ui_rect(x, y, t, h, r, g, b, 1); ui_rect(x + w - t, y, t, h, r, g, b, 1);
}
static void ui_bg(void) { /* fondo azul degradado como la pantalla de carga */
	for (int i = 0; i < 24; i++) {
		float k = i / 23.0f;
		ui_rect(0, i * 30.0f, 1280, 31, .18f + (.04f - .18f) * k, .84f + (.64f - .84f) * k, 1.0f + (.90f - 1.0f) * k, 1);
	}
}
static void ui_button(float cx, float y, float w, const char *s, int sel, int disabled) {
	float h = 54;
	float x = cx - w / 2;
	if (sel) { ui_rect(x - 5, y - 5, w + 10, h + 10, 1, .83f, .24f, 1); }
	ui_rect(x, y, w, h, disabled ? .8f : .04f, disabled ? .85f : .31f, disabled ? .87f : .47f, 1);
	ui_text_c(cx, y + 10, 34, s, 1, 1, 1, 1);
}
static void ui_card(float w, float h) {
	ui_rect(0, 0, 1280, 720, 0, 0, 0, .55f);
	ui_rect(640 - w / 2 - 4, 360 - h / 2 - 4, w + 8, h + 8, .04f, .31f, .47f, 1);
	ui_rect(640 - w / 2, 360 - h / 2, w, h, 1, 1, 1, 1);
}

/* -------------------------------------------------------- render 3D */
static int visible(Vec3 p, float rad, float maxd) {
	Vec3 q = m4pt(&viewM, p);
	if (-q.z < -rad) return 0;
	if (v3len(q) > maxd) return 0;
	return 1;
}
static void mat_flat(GfxMat *m, u32 hex, float a, u32 emis) {
	memset(m, 0, sizeof *m);
	m->tint[0] = ((hex >> 16) & 255) / 255.0f; m->tint[1] = ((hex >> 8) & 255) / 255.0f; m->tint[2] = (hex & 255) / 255.0f;
	m->tint[3] = a;
	m->emis[0] = ((emis >> 16) & 255) / 255.0f; m->emis[1] = ((emis >> 8) & 255) / 255.0f; m->emis[2] = (emis & 255) / 255.0f;
	m->lit = 1; m->fog = 1; m->flat = 1; m->depth_write = 1;
	m->blend = a < 1 ? BLEND_ALPHA : BLEND_NONE;
}
static void draw_group(Mesh *m, int g) {
	gfx_draw_indexed(m->gm, 0, (int)m->grp[g * 3 + 1], (int)m->grp[g * 3 + 2]);
}

static void billboard(Vec3 p, float size, GfxTex *t, const float *col, float a, Vec3 right, Vec3 up) {
	u32 hd;
	Vtx *v = (Vtx *)gfx_dyn_alloc(6, &hd);
	if (!v) return;
	Vec3 c[4] = {v3add(v3sub(p, v3mul(right, size)), v3mul(up, size)), v3add(v3add(p, v3mul(right, size)), v3mul(up, size)),
	             v3sub(v3sub(p, v3mul(right, size)), v3mul(up, size)), v3sub(v3add(p, v3mul(right, size)), v3mul(up, size))};
	float uv[4][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};
	int o[6] = {0, 2, 1, 1, 2, 3};
	for (int i = 0; i < 6; i++) {
		memset(&v[i], 0, sizeof(Vtx));
		v[i].p[0] = c[o[i]].x; v[i].p[1] = c[o[i]].y; v[i].p[2] = c[o[i]].z;
		v[i].uv[0] = uv[o[i]][0]; v[i].uv[1] = uv[o[i]][1];
	}
	GfxMat m;
	memset(&m, 0, sizeof m);
	m.tex = t; m.tint[0] = col[0]; m.tint[1] = col[1]; m.tint[2] = col[2]; m.tint[3] = a; m.blend = BLEND_ADD;
	gfx_set_mat(&m);
	gfx_set_model(NULL);
	gfx_draw_verts(hd, 0, 6);
}

static Mat4 model_of(const Ent *e) {
	Mat4 t = m4trans(e->x, e->y, e->z);
	float dir = e->me ? yaw : e->dir;
	Mat4 ry = m4roty(dir), rx = m4rotx(e->dead ? -minf(1.45f, e->deadT * 3.5f) : 0);
	Mat4 r = m4mul(&ry, &rx);
	return m4mul(&t, &r);
}

static void draw_char(Ent *e) {
	Skin *S = &skins[e->skin];
	Mesh *m = &S->m;
	float d = sqrtf(cam_dist2(e));
	if (d > 220) return;
	if (!visible(v3(e->x, e->y + 1, e->z), 3, 600)) return;
	Mat4 M = e->model;
	GfxMat mat;
	memset(&mat, 0, sizeof mat);
	mat.tint[0] = mat.tint[1] = mat.tint[2] = mat.tint[3] = 1;
	mat.lit = 1; mat.fog = 1; mat.depth_write = 1;
	u32 vb = 0;
	if (d < 70 && m->skin) {
		Vtx *out = (Vtx *)gfx_dyn_alloc(m->nv, &vb);
		if (out) {
			Mat4 SM[13];
			for (int i = 0; i < m->nb; i++) {
				Mat4 ti = m4trans(-m->bpos[i].x, -m->bpos[i].y, -m->bpos[i].z);
				SM[i] = m4mul(&e->W[i], &ti);
			}
			for (int i = 0; i < m->nv; i++) {
				const Vtx *src = &m->v[i];
				Vec3 p = v3(0, 0, 0), n = v3(0, 0, 0);
				Vec3 sp = v3(src->p[0], src->p[1], src->p[2]), sn = v3(src->n[0], src->n[1], src->n[2]);
				for (int k = 0; k < 4; k++) {
					float w = m->sw[i * 4 + k] * (1.0f / 255.0f);
					if (w <= 0) continue;
					int bi = m->si[i * 4 + k];
					if (bi >= m->nb) bi = 0;
					p = v3add(p, v3mul(m4pt(&SM[bi], sp), w));
					n = v3add(n, v3mul(m4dir(&SM[bi], sn), w));
				}
				out[i].p[0] = p.x; out[i].p[1] = p.y; out[i].p[2] = p.z;
				n = v3norm(n);
				out[i].n[0] = n.x; out[i].n[1] = n.y; out[i].n[2] = n.z;
				out[i].uv[0] = src->uv[0]; out[i].uv[1] = src->uv[1];
			}
		}
	}
	gfx_set_model(&M);
	for (int g = 0; g < m->ng; g++) {
		mat.tex = S->tex[g];
		mat.alpha_test = (e->skin == 0 && g == 2);
		mat.tint[0] = mat.tint[1] = mat.tint[2] = 1;
		if (g == 0 && e->hastint && !S->notint) {
			mat.tint[0] = sqrtf(e->tint[0]); mat.tint[1] = sqrtf(e->tint[1]); mat.tint[2] = sqrtf(e->tint[2]);
		}
		gfx_set_mat(&mat);
		gfx_set_model(&M);
		gfx_draw_indexed(m->gm, vb, (int)m->grp[g * 3 + 1], (int)m->grp[g * 3 + 2]);
	}
	/* escopeta */
	if (e->gun_vis && !e->dead && d < 90) {
		memset(&mat, 0, sizeof mat);
		mat.tex = t_shotgun; mat.tint[0] = mat.tint[1] = mat.tint[2] = mat.tint[3] = 1;
		mat.lit = 1; mat.fog = 1; mat.depth_write = 1;
		gfx_set_mat(&mat);
		gfx_set_model(&e->gunM);
		for (int g = 0; g < m_shotgun.ng; g++) draw_group(&m_shotgun, g);
	}
}

static void draw_loot(void) {
	GfxMat mat;
	for (int i = 0; i < nloot; i++) {
		Loot *l = &loot[i];
		float y = gy(l->x, l->z);
		if (l->t == 0) {
			if (!visible(v3(l->x, y, l->z), 4, 450)) continue;
			Mat4 t = m4trans(l->x, y, l->z), ry = m4roty(l->rot), sc = m4scale(1.3f, 1.3f, 1.3f);
			Mat4 a = m4mul(&t, &ry), M = m4mul(&a, &sc);
			static const u32 col[4] = {0xc9902a, 0x5a3416, 0x9aa0a8, 0x9aa0a8};
			for (int g = 0; g < m_chest.ng; g++) {
				mat_flat(&mat, col[g & 3], 1, g == 0 ? 0x302000 : 0);
				gfx_set_mat(&mat);
				gfx_set_model(&M);
				draw_group(&m_chest, g);
			}
		} else if (!l->done) {
			float yy = y + .5f + sinf((float)NOW / 400) * .1f;
			if (!visible(v3(l->x, yy, l->z), 2, 300)) continue;
			Mat4 t = m4trans(l->x, yy, l->z), ry = m4roty((float)NOW / 600);
			if (l->t == 1) {
				Mat4 M = m4mul(&t, &ry);
				mat_flat(&mat, 0x35e6ff, 1, 0x0a6a80);
				gfx_set_mat(&mat); gfx_set_model(&M);
				gfx_draw_indexed(g_slurp, 0, 0, slurp_body_idx);
				mat_flat(&mat, 0xeeeeee, 1, 0);
				gfx_set_mat(&mat); gfx_set_model(&M);
				gfx_draw_indexed(g_slurp, 0, slurp_body_idx, g_slurp->ni - slurp_body_idx);
			} else {
				Mat4 sc = m4scale(.45f, .45f, .45f), a = m4mul(&t, &ry), M = m4mul(&a, &sc);
				static const u32 col[5] = {0x777777, 0xb64bff, 0xbfe6ff, 0x4a7fd0, 0xdfe6ee};
				for (int g = 0; g < m_jug.ng; g++) {
					mat_flat(&mat, col[g % 5], g == 2 ? .4f : 1, g == 1 ? 0x601090 : 0);
					gfx_set_mat(&mat); gfx_set_model(&M); draw_group(&m_jug, g);
				}
			}
		}
	}
}

static void draw_effects(Vec3 right, Vec3 up) {
	GfxMat mat;
	/* trazadoras */
	for (int i = 0; i < ntrs; i++) {
		Tracer *q = &trs[i];
		float head = minf(q->t, q->len), tail = maxf(0, q->t - 2.2f);
		float len = maxf(.01f, head - tail);
		if (len < .02f) continue;
		Vec3 a = v3add(q->o, v3mul(q->d, tail)), b = v3add(q->o, v3mul(q->d, tail + len));
		Vec3 side = v3norm(v3cross(q->d, v3norm(v3sub(camPos, a))));
		side = v3mul(side, .05f);
		Vec3 c[4] = {v3sub(a, side), v3add(a, side), v3sub(b, side), v3add(b, side)};
		u32 hd;
		Vtx *v = (Vtx *)gfx_dyn_alloc(6, &hd);
		if (!v) continue;
		int o[6] = {0, 2, 1, 1, 2, 3};
		for (int k = 0; k < 6; k++) {
			memset(&v[k], 0, sizeof(Vtx));
			v[k].p[0] = c[o[k]].x; v[k].p[1] = c[o[k]].y; v[k].p[2] = c[o[k]].z;
		}
		memset(&mat, 0, sizeof mat);
		mat.tint[0] = 1; mat.tint[1] = .914f; mat.tint[2] = .627f; mat.tint[3] = 1; mat.flat = 1; mat.depth_write = 1;
		gfx_set_mat(&mat); gfx_set_model(NULL);
		gfx_draw_verts(hd, 0, 6);
	}
	/* chispas */
	for (int i = 0; i < nspk; i++) {
		Spark *s = &spk[i];
		billboard(s->p, (.2f + s->t * 3) * .5f, t_flash, s->col, maxf(0, 1 - s->t / .25f), right, up);
	}
	/* fogonazos */
	for (int i = 0; i < nents; i++) {
		Ent *e = &ents[i];
		if (e->flash_vis && e->gun_vis && !e->dead) {
			float c[3] = {1, 1, 1};
			billboard(e->muzzle, e->flash_sc * .5f, t_flash, c, 1, right, up);
		}
	}
}

static void render_world(void) {
	float aspect = (float)gfx_width() / (float)gfx_height();
	projM = m4persp(fov * PI_F / 180, aspect, .1f, 1000);
	viewM = m4lookat(camPos, camTgt, v3(0, 1, 0));
	gfx_set_camera(&viewM, &projM);
	Vec3 right = v3(viewM.m[0], viewM.m[1], viewM.m[2]), up = v3(viewM.m[4], viewM.m[5], viewM.m[6]);

	GfxMat mat;
	memset(&mat, 0, sizeof mat);
	mat.tex = t_map; mat.tint[0] = mat.tint[1] = mat.tint[2] = mat.tint[3] = 1;
	mat.lit = 1; mat.fog = 1; mat.depth_write = 1;
	gfx_set_mat(&mat); gfx_set_model(NULL);
	gfx_draw_indexed(g_terrain, 0, 0, g_terrain->ni);

	for (int i = 0; i < nents; i++) {
		Ent *e = &ents[i];
		if (e->dead && e->deadT > 4 && !e->me) continue;
		draw_char(e);
	}
	draw_loot();

	/* transparentes */
	mat_flat(&mat, 0x2f8fd8, .85f, 0);
	mat.depth_write = 0;
	gfx_set_mat(&mat); gfx_set_model(NULL);
	gfx_draw_indexed(g_water, 0, 0, 6);

	for (int i = 0; i < nloot; i++) {
		if (loot[i].t != 0 || loot[i].done || !loot[i].beam) continue;
		float y = gy(loot[i].x, loot[i].z) + 14;
		if (!visible(v3(loot[i].x, y, loot[i].z), 15, 450)) continue;
		memset(&mat, 0, sizeof mat);
		mat.tint[0] = 1; mat.tint[1] = .82f; mat.tint[2] = .29f; mat.tint[3] = .28f; mat.flat = 1; mat.blend = BLEND_ADD;
		gfx_set_mat(&mat);
		Mat4 M = m4trans(loot[i].x, y, loot[i].z);
		gfx_set_model(&M);
		gfx_draw_indexed(g_beam, 0, 0, g_beam->ni);
	}
	/* tormenta */
	memset(&mat, 0, sizeof mat);
	mat.tint[0] = .6f; mat.tint[1] = .24f; mat.tint[2] = 1; mat.tint[3] = .35f; mat.blend = BLEND_ALPHA; mat.flat = 1;
	gfx_set_mat(&mat);
	{
		Mat4 t = m4trans(st.cx, 60, st.cz), sc = m4scale(maxf(st.r, .01f), 1, maxf(st.r, .01f)), M = m4mul(&t, &sc);
		gfx_set_model(&M);
		gfx_draw_indexed(g_storm, 0, 0, g_storm->ni);
	}
	draw_effects(right, up);
}

/* --------------------------------------------------------------- HUD */
static void hud_minimap(void) {
	const float X = 24, Y = 24, S = 180, SC = S / 150.0f;
	ui_rect(X - 4, Y - 4, S + 8, S + 8, 0, 0, 0, 1);
	ui_rect(X - 2, Y - 2, S + 4, S + 4, 1, 1, 1, 1);
	/* textura del mapa rotada con el jugador */
	float a = yaw - PI_F, ca = cosf(a), sa = sinf(a);
	float cc[4][2] = {{-75, -75}, {75, -75}, {-75, 75}, {75, 75}};
	u32 hd;
	Vtx *v = (Vtx *)gfx_dyn_alloc(6, &hd);
	if (v) {
		int o[6] = {0, 2, 1, 1, 2, 3};
		for (int i = 0; i < 6; i++) {
			float cx = cc[o[i]][0], cy = cc[o[i]][1];
			float dx = ca * cx + sa * cy, dz = -sa * cx + ca * cy; /* R(-a) */
			float wx = P->x + dx, wz = P->z + dz;
			memset(&v[i], 0, sizeof(Vtx));
			v[i].p[0] = X + S / 2 + cx * SC; v[i].p[1] = Y + S / 2 + cy * SC; v[i].n[2] = 1;
			v[i].uv[0] = clampf(wx / WX + .5f, 0, 1); v[i].uv[1] = clampf(wz / WZ + .5f, 0, 1);
		}
		ui_mat(t_mini, 1, 1, 1, 1);
		gfx_draw_verts(hd, 0, 6);
	}
	/* circulos de la tormenta */
	for (int c = 0; c < 2; c++) {
		float cx = c ? st.tx : st.cx, cz = c ? st.tz : st.cz, r = c ? st.tr : st.r;
		float px = 0, py = 0;
		int have = 0;
		for (int i = 0; i <= 48; i++) {
			float t = i / 48.0f * 2 * PI_F;
			float dx = cx - P->x + cosf(t) * r, dz = cz - P->z + sinf(t) * r;
			float sx = ca * dx - sa * dz, sy = sa * dx + ca * dz; /* R(a) */
			sx *= SC; sy *= SC;
			if (fabsf(sx) < S / 2 && fabsf(sy) < S / 2) {
				float X2 = X + S / 2 + sx, Y2 = Y + S / 2 + sy;
				if (have) ui_line(px, py, X2, Y2, 2.5f, c ? 1 : .71f, c ? 1 : .42f, 1, 1);
				px = X2; py = Y2; have = 1;
			} else have = 0;
		}
	}
	for (int i = 0; i < nloot; i++) {
		if (loot[i].t != 0 || loot[i].done) continue;
		float dx = loot[i].x - P->x, dz = loot[i].z - P->z;
		float sx = (ca * dx - sa * dz) * SC, sy = (sa * dx + ca * dz) * SC;
		if (fabsf(sx) < S / 2 - 4 && fabsf(sy) < S / 2 - 4) ui_rect(X + S / 2 + sx - 3, Y + S / 2 + sy - 3, 6, 6, 1, .83f, .24f, 1);
	}
	float tri[3][2] = {{X + S / 2, Y + S / 2 - 14 * 1}, {X + S / 2 + 9, Y + S / 2 + 10}, {X + S / 2 - 9, Y + S / 2 + 10}};
	ui_poly(tri, 3, 1, 1, 1, 1);
}

static void hud_bar(float x, float y, float w, float h, float frac, float r, float g, float b, int val) {
	ui_rect(x, y, w, h, 0, 0, 0, .6f);
	ui_rect(x + 2, y + 2, (w - 4) * clampf(frac, 0, 1), h - 4, r, g, b, 1);
	char t[16];
	snprintf(t, sizeof t, "%d", val);
	ui_text(x + w - 8 - text_w(t, 20), y + 1, 20, t, 1, 1, 1, 1);
}

static void hud(void) {
	char b[120];
	gfx_set_2d();
	/* tormenta/dano */
	if (stormInside(P)) ui_rect(0, 0, 1280, 720, .55f, .15f, 1, .18f);
	if (dmgT > 0) ui_rect(0, 0, 1280, 720, 1, 0, 0, .25f);
	hud_minimap();
	/* contadores */
	snprintf(b, sizeof b, "Vivos %d", alive_count());
	ui_rect(1020, 18, 120, 34, 0, 0, 0, .65f); ui_text(1028, 22, 24, b, 1, 1, 1, 1);
	snprintf(b, sizeof b, "Elim %d", elims);
	ui_rect(1146, 18, 112, 34, 0, 0, 0, .65f); ui_text(1154, 22, 24, b, 1, 1, 1, 1);
	snprintf(b, sizeof b, "Monedas %d", SAVE.coins);
	ui_rect(1020, 58, 238, 34, 0, 0, 0, .65f); ui_text(1028, 62, 24, b, 1, .83f, .24f, 1);
	/* tormenta */
	{
		float e = T - st.t0;
		int left = (int)ceilf(maxf(0, (st.wait ? PH[st.ph].w : PH[st.ph].s) - e));
		snprintf(b, sizeof b, "%s %ds - fase %d", st.wait ? "Tormenta en" : "Cerrandose:", left, st.ph + 1);
		ui_rect(24, 214, 300, 34, 0, 0, 0, .65f); ui_rect(24, 214, 5, 34, .64f, .29f, 1, 1);
		ui_text(38, 218, 22, b, 1, 1, 1, 1);
	}
	/* feed */
	for (int i = 0; i < 8; i++)
		if (feed_t[i] > 0) {
			float w = text_w(feed_txt[i], 22) + 16;
			ui_rect(1256 - w, 104 + i * 30.0f, w, 26, 0, 0, 0, .65f);
			ui_text(1248 - text_w(feed_txt[i], 22), 106 + i * 30.0f, 22, feed_txt[i], 1, 1, 1, 1);
		}
	/* mira */
	ui_rect(629, 350, 2, 8, 1, 1, 1, 1); ui_rect(629, 362, 2, 8, 1, 1, 1, 1);
	ui_rect(620, 359, 8, 2, 1, 1, 1, 1); ui_rect(632, 359, 8, 2, 1, 1, 1, 1);
	if (hitT > 0) ui_text_c(640, 340, 34, "X", 1, hitDead ? .2f : 1, hitDead ? .2f : 1, 1);
	/* barras */
	hud_bar(450, 640, 380, 22, P->sh / 100, .36f, .78f, 1, (int)ceilf(maxf(0, P->sh)));
	hud_bar(450, 670, 380, 22, P->hp / 100, .35f, .85f, .2f, (int)ceilf(maxf(0, P->hp)));
	/* municion y slots */
	snprintf(b, sizeof b, "%d / %d%s", P->mag, P->shells, P->reload > 0 ? " recargando" : "");
	ui_text_shadow(1000, 560, 34, b, 1, 1, 1);
	const char *nm[3] = {"Escopeta", "Slurp", "Chug"};
	const char *key[3] = {"<", "^", ">"};
	int cnt[3] = {0, P->inv_slurp, P->inv_chug};
	for (int i = 0; i < 3; i++) {
		float x = 1000 + i * 84.0f, y = 612;
		ui_rect(x, y, 78, 78, i == 0 ? .23f : 0, i == 0 ? .19f : 0, 0, .75f);
		ui_frame(x, y, 78, 78, 2, i == 0 ? 1 : .6f, i == 0 ? .83f : .6f, i == 0 ? .24f : .6f);
		ui_text(x + 6, y + 4, 22, key[i], 1, .83f, .24f, 1);
		ui_text_c(x + 39, y + 36, 18, nm[i], 1, 1, 1, 1);
		if (i) { snprintf(b, sizeof b, "%d", cnt[i]); ui_text(x + 62 - (cnt[i] > 9 ? 12 : 0), y + 52, 22, b, 1, 1, 1, 1); }
	}
	/* aviso */
	int n = interact();
	if (P->fall) ui_text_c(640, 520, 30, "Cayendo... usa el stick para dirigirte", 1, 1, 1, 1);
	else if (n >= 0 && !over) {
		snprintf(b, sizeof b, "[O] %s", loot[n].t == 0 ? "Abrir cofre" : (loot[n].t == 1 ? "Recoger Slurp Juice" : "Recoger Chug Jug"));
		ui_text_c(640, 520, 30, b, 1, 1, 1, 1);
	}
	if (P->use_k) {
		float f = P->use_t / ITEM[P->use_k - 1].t;
		ui_rect(540, 560, 200, 18, 0, 0, 0, .6f);
		ui_rect(542, 562, 196 * clampf(f, 0, 1), 14, 1, .83f, .24f, 1);
	}
	if (toast_t > 0) {
		float w = text_w(toast_txt, 36) + 40;
		ui_rect(640 - w / 2, 150, w, 56, 0, 0, 0, .8f);
		ui_frame(640 - w / 2, 150, w, 56, 3, 1, .83f, .24f);
		ui_text_c(640, 158, 36, toast_txt, 1, .83f, .24f, 1);
	}
	/* rueda de emotes */
	if (wheel_open) {
		ui_rect(0, 0, 1280, 720, 0, 0, 0, .35f);
		ui_disc(640, 360, 190, .04f, .08f, .18f, .85f);
		for (int k = 0; k < 8; k++) {
			float a = k * PI_F / 4;
			float x = 640 + sinf(a) * 128, y = 360 - cosf(a) * 128;
			int exist = EMO_NAME[k][0] != 0, lock = exist && emote_locked(k);
			float al = (!exist || lock) ? .4f : 1;
			if (k == wheel_sel) ui_disc(x, y, 50, 1, .82f, .12f, 1);
			else ui_disc(x, y, 43, 1, 1, 1, .1f * al + .05f);
			if (exist) ui_text_c(x, y - 10, 20, lock ? "Bloq." : EMO_NAME[k], k == wheel_sel ? .07f : 1, k == wheel_sel ? .07f : 1, k == wheel_sel ? .07f : 1, al);
		}
		ui_text_c(640, 345, 24, wheel_sel >= 0 && EMO_NAME[wheel_sel][0] ? EMO_NAME[wheel_sel] : (wheel_sel >= 0 ? "Vacio" : "Elige un emote"), 1, 1, 1, 1);
	}
	/* animacion del token pirata */
	if (pir_on && t_pir && pir_k >= 0) ui_tex(t_pir, 640 - 450, 288 - 261, 900, 522, 1);
}

/* ------------------------------------------------------- pantallas */
static void menu_items(const char **names, int n, float y0, int sel) {
	for (int i = 0; i < n; i++) ui_button(640, y0 + i * 70.0f, 420, names[i], i == sel, 0);
}

static void draw_screens(void) {
	char b[160];
	gfx_set_2d();
	if (state == ST_MENU || state == ST_CTL || state == ST_OPT || state == ST_SKIN || state == ST_SHOP || state == ST_TOKEN) {
		ui_bg();
		if (t_logo) ui_tex(t_logo, 640 - 270, 60, 540, 143, 1);
		static const char *items[5] = {"JUGAR", "SKINS", "TIENDA", "CONTROLES", "OPCIONES"};
		menu_items(items, 5, 260, state == ST_MENU ? cursor : -1);
		snprintf(b, sizeof b, "Monedas %d", SAVE.coins);
		ui_rect(1020, 18, 238, 38, 0, 0, 0, .65f); ui_text(1030, 22, 26, b, 1, 1, 1, 1);
		ui_text(20, 690, 20, "PS3NITE - prototipo v0.2 (skins) - port PS3", 1, 1, 1, .8f);
		ui_text(20, 664, 20, "D-pad/stick: mover   X: elegir   O: volver", 1, 1, 1, .8f);
	}
	if (state == ST_CTL) {
		ui_card(900, 520);
		ui_text_c(640, 130, 40, "CONTROLES", .04f, .31f, .47f, 1);
		static const char *l[8] = {
			"Stick izq.: moverse      L3: correr      X: saltar",
			"Stick der.: apuntar      R2/R1: disparar      []: recargar",
			"O: abrir cofres / recoger objetos",
			"D-pad izq.: escopeta  arriba: Slurp  derecha: Chug Jug",
			"D-pad abajo: bailar / parar",
			"L1 (mantener): rueda de emotes, stick der. y soltar",
			"START: pausa",
			"O: volver"};
		for (int i = 0; i < 8; i++) ui_text(220, 200 + i * 44.0f, 24, l[i], .04f, .31f, .47f, 1);
	}
	if (state == ST_OPT) {
		ui_card(760, 420);
		ui_text_c(640, 160, 40, "OPCIONES", .04f, .31f, .47f, 1);
		const char *nm[3] = {"Sensibilidad", "Bots", "Sonido"};
		for (int i = 0; i < 3; i++) {
			if (i == 0) snprintf(b, sizeof b, "%s   < %.1f >", nm[i], OPT.sens);
			else if (i == 1) snprintf(b, sizeof b, "%s   < %d >", nm[i], OPT.bots);
			else snprintf(b, sizeof b, "%s   < %s >", nm[i], OPT.sound ? "SI" : "NO");
			if (i == cursor) ui_rect(300, 228 + i * 70.0f - 6, 680, 52, 1, .83f, .24f, 1);
			ui_text(320, 228 + i * 70.0f, 32, b, .04f, .31f, .47f, 1);
		}
		ui_text_c(640, 470, 22, "O: volver", .3f, .3f, .3f, 1);
	}
	if (state == ST_SKIN) {
		ui_card(760, 420);
		ui_text_c(640, 160, 40, "SKINS", .04f, .31f, .47f, 1);
		static const char *nm[3] = {"Frenni Fazclaire", "Jonesy", "Freddy Fazbear"};
		static const int id[3] = {2, 0, 1};
		for (int i = 0; i < 3; i++) {
			if (i == cursor) ui_rect(300, 228 + i * 70.0f - 6, 680, 52, 1, .83f, .24f, 1);
			snprintf(b, sizeof b, "%s%s", nm[i], OPT.skin == id[i] ? "   (seleccionada)" : "");
			ui_text(320, 228 + i * 70.0f, 32, b, .04f, .31f, .47f, 1);
		}
		ui_text_c(640, 470, 22, "X: elegir   O: volver", .3f, .3f, .3f, 1);
	}
	if (state == ST_SHOP) {
		ui_card(1000, 560);
		ui_text_c(640, 100, 40, "TIENDA", .04f, .31f, .47f, 1);
		snprintf(b, sizeof b, "Tus monedas: %d", SAVE.coins);
		ui_text(180, 150, 26, b, .04f, .31f, .47f, 1);
		if (SAVE.token) ui_text(180, 184, 24, "Token pirata: toda la tienda es GRATIS!", .7f, .5f, 0, 1);
		for (int i = 0; i < 3; i++) {
			float y = 220 + i * 110.0f;
			if (i == cursor) ui_rect(170, y - 6, 940, 104, 1, .83f, .24f, 1);
			ui_rect(176, y, 928, 92, .93f, .96f, .98f, 1);
			if (SHOP[i].cover >= 0 && t_cover[SHOP[i].cover]) ui_tex(t_cover[SHOP[i].cover], 184, y + 6, 80, 80, 1);
			else { ui_rect(184, y + 6, 80, 80, 1, .6f, .1f, 1); ui_text_c(224, y + 24, 36, "67", .1f, .07f, 0, 1); }
			ui_text(280, y + 10, 28, SHOP[i].name, .04f, .31f, .47f, 1);
			ui_text(280, y + 48, 16, SHOP[i].sub, .3f, .3f, .3f, 1);
			int own = SAVE.owned[i], pr = shop_price(i);
			if (!own) snprintf(b, sizeof b, pr == 0 ? "RECLAMAR GRATIS" : (SAVE.coins >= pr ? "COMPRAR %d" : "faltan %d"), pr == 0 ? 0 : (SAVE.coins >= pr ? pr : pr - SAVE.coins));
			else if (SHOP[i].type == 0) snprintf(b, sizeof b, SAVE.song == SHOP[i].songId ? "ACTIVADA" : "ACTIVAR");
			else snprintf(b, sizeof b, "COMPRADO");
			ui_text(900, y + 30, 22, b, .04f, .31f, .47f, 1);
		}
		ui_text_c(640, 570, 22, "X: comprar/activar   O: volver", .3f, .3f, .3f, 1);
	}
	if (state == ST_TOKEN) {
		ui_card(860, 320);
		ui_text_c(640, 230, 40, "TOKEN PIRATA", .04f, .31f, .47f, 1);
		ui_text_c(640, 300, 26, "Encontraste el token pirata!", .04f, .31f, .47f, 1);
		ui_text_c(640, 340, 26, "Ahora toda la tienda es GRATIS.", .04f, .31f, .47f, 1);
		ui_button(640, 410, 300, "VOLVER", 1, 0);
	}
	if (state == ST_PAUSE) {
		ui_rect(0, 0, 1280, 720, 0, 0, 0, .6f);
		ui_text_c(640, 150, 80, "PAUSA", 1, 1, 1, 1);
		static const char *it[2] = {"CONTINUAR", "MENU PRINCIPAL"};
		menu_items(it, 2, 300, cursor);
	}
	if (state == ST_END) {
		ui_rect(0, 0, 1280, 720, 0, 0, 0, .65f);
		ui_text_c(640, 130, 72, endWin ? "VICTORIA MAGISTRAL!" : "ELIMINADO", 1, endWin ? .83f : .4f, endWin ? .24f : .4f, 1);
		snprintf(b, sizeof b, "Eliminaciones: %d - Puesto #%d", elims, endWin ? 1 : alive_count() + 1);
		ui_text_c(640, 240, 32, b, 1, 1, 1, 1);
		static const char *it[2] = {"JUGAR DE NUEVO", "MENU PRINCIPAL"};
		menu_items(it, 2, 330, cursor);
	}
}

/* ----------------------------------------------------- bucle principal */
static void handle_menu_input(u32 pressed) {
	int up = pressed & B_UP, down = pressed & B_DOWN, ok = pressed & B_CROSS, back = pressed & B_CIRCLE;
	int left = pressed & B_LEFT, right = pressed & B_RIGHT;
	switch (state) {
	case ST_MENU:
		if (up) cursor = (cursor + 4) % 5;
		if (down) cursor = (cursor + 1) % 5;
		if (ok) {
			if (cursor == 0) start_game();
			else { state = cursor == 1 ? ST_SKIN : cursor == 2 ? ST_SHOP : cursor == 3 ? ST_CTL : ST_OPT; cursor = 0; }
		}
		break;
	case ST_CTL: if (back || ok) { state = ST_MENU; cursor = 3; } break;
	case ST_OPT:
		if (up) cursor = (cursor + 2) % 3;
		if (down) cursor = (cursor + 1) % 3;
		if (cursor == 0 && (left || right)) { OPT.sens = clampf(OPT.sens + (right ? .1f : -.1f), .3f, 2.0f); }
		if (cursor == 1 && (left || right)) { OPT.bots = (int)clampf((float)(OPT.bots + (right ? 1 : -1)), 3, 30); }
		if (cursor == 2 && (left || right || ok)) { OPT.sound = !OPT.sound; music_sync(); }
		if (back) { state = ST_MENU; cursor = 4; }
		break;
	case ST_SKIN: {
		static const int id[3] = {2, 0, 1};
		if (up) cursor = (cursor + 2) % 3;
		if (down) cursor = (cursor + 1) % 3;
		if (ok) { OPT.skin = id[cursor]; SAVE.skin = OPT.skin; save_game(); }
		if (back) { state = ST_MENU; cursor = 1; }
		break;
	}
	case ST_SHOP:
		if (up) cursor = (cursor + 2) % 3;
		if (down) cursor = (cursor + 1) % 3;
		if (ok) {
			int i = cursor, pr = shop_price(i);
			if (!SAVE.owned[i]) {
				if (SAVE.coins >= pr) {
					SAVE.coins -= pr; SAVE.owned[i] = 1;
					if (SHOP[i].type == 0) SAVE.song = SHOP[i].songId;
					save_game(); music_sync();
				}
			} else if (SHOP[i].type == 0) {
				SAVE.song = SAVE.song == SHOP[i].songId ? -1 : SHOP[i].songId;
				save_game(); music_sync();
			}
		}
		if (back) { state = ST_MENU; cursor = 2; }
		break;
	case ST_TOKEN: if (ok || back) { state = ST_MENU; cursor = 0; } break;
	case ST_PAUSE:
		if (up || down) cursor ^= 1;
		if (pressed & B_START) { state = ST_PLAY; paused = 0; }
		if (ok) { if (cursor == 0) { state = ST_PLAY; paused = 0; } else to_menu(); }
		break;
	case ST_END:
		if (up || down) cursor ^= 1;
		if (ok) { if (cursor == 0) start_game(); else to_menu(); }
		break;
	default: break;
	}
}

static float dead(float v, float dz) {
	float a = fabsf(v);
	if (a < dz) return 0;
	a = (a - dz) / (1 - dz);
	return v < 0 ? -a : a;
}

static void update_play(const Input *in, u32 pressed, float dt) {
	u32 h = in->held;
	float lx = dead(in->lx, .18f), ly = dead(in->ly, .18f), rx = dead(in->rx, .15f), ry = dead(in->ry, .15f);
	if (pressed & B_START) { state = ST_PAUSE; paused = 1; cursor = 0; wheel_open = 0; return; }
	if (over) {
		endT -= dt;
		if (endT <= 0 && !endShow) { endShow = 1; state = ST_END; cursor = 0; }
	}
	/* rueda de emotes */
	if (!over && !P->dead && !P->use_k && !P->fall) {
		if ((h & B_L1) && !wheel_open) { wheel_open = 1; wheel_sel = -1; }
	}
	if (wheel_open) {
		wheel_aim(rx, -ry, .5f);
		if (!(h & B_L1)) {
			int s = wheel_sel;
			wheel_open = 0;
			if (s >= 0 && !over && !P->dead && !P->use_k && !P->fall) wheel_run(s);
		}
		rx = ry = 0;
	}
	if (!wheel_open) {
		yaw -= rx * 2.8f * OPT.sens * dt;
		pitch = clampf(pitch + ry * 1.9f * OPT.sens * dt, -.7f, 1);
	}
	if (!over) T += dt;
	stormStep();
	for (int i = 0; i < nents; i++)
		if (ents[i].fall && !ents[i].dead) {
			Ent *e = &ents[i];
			if (e->me) step_fall(e, dt, wheel_open ? 0 : ly, wheel_open ? 0 : lx);
			else step_fall(e, dt, 0, 0);
		}
	float mx = wheel_open ? 0 : ly, my = wheel_open ? 0 : lx;
	int fire_btn = !wheel_open && (h & (B_R2 | B_R1));
	if (P->dance && (mx != 0 || my != 0 || (pressed & B_CROSS) || fire_btn || P->use_k)) P->dance = 0;
	float l = hypotf(mx, my);
	if (l < 1e-4f) l = 1;
	float sp = ((h & B_L3) ? 9 : 6) * (P->use_k ? .5f : 1);
	if (!P->dead && !P->fall) {
		float fx = sinf(yaw), fz = cosf(yaw), rxv = -cosf(yaw), rzv = sinf(yaw);
		float mag = minf(1, hypotf(mx, my));
		try_move(P, (fx * mx + rxv * my) / l * sp * mag * dt, (fz * mx + rzv * my) / l * sp * mag * dt);
		if ((pressed & B_CROSS) && P->ground && !wheel_open) P->vy = 7.5f;
		phys(P, dt);
		P->cd -= dt;
		if (P->reload > 0) {
			P->reload -= dt;
			if (P->reload <= 0) { int n = (int)minf((float)(5 - P->mag), (float)P->shells); P->mag += n; P->shells -= n; P->reload = 0; }
		}
		if (P->reload_delay > 0) { P->reload_delay -= dt; if (P->reload_delay <= 0) do_reload(); }
		if (fire_btn && !over) fire();
		if ((pressed & B_SQUARE) && !wheel_open) do_reload();
		if ((pressed & B_CIRCLE) && !wheel_open && !over) { int li = interact(); if (li >= 0) pick(li); }
		if (!wheel_open) {
			if (pressed & B_LEFT) P->sel = 0;
			if (pressed & B_UP) use_item(1);
			if (pressed & B_RIGHT) use_item(2);
			if ((pressed & B_DOWN) && !over) { if (P->dance) { P->dance = 0; P->emo = 0; } else { P->emo = 0; P->dance = 1; } }
		}
		if (P->use_k) {
			P->use_t += dt;
			if (P->use_t >= ITEM[P->use_k - 1].t) {
				if (P->use_k == 1) P->inv_slurp--; else P->inv_chug--;
				P->hp = minf(100, P->hp + ITEM[P->use_k - 1].hp);
				P->sh = minf(100, P->sh + ITEM[P->use_k - 1].sh);
				P->use_k = 0;
			}
		}
	}
	/* bots */
	for (int i = 1; i < nents; i++) {
		Ent *b = &ents[i];
		if (b->dead || b->fall) continue;
		b->cd -= dt; b->wt -= dt;
		Ent *tg = NULL;
		float bd = 36;
		for (int k = 0; k < nents; k++) {
			Ent *o = &ents[k];
			if (o == b || o->dead || o->fall) continue;
			float d = hypotf(o->x - b->x, o->z - b->z);
			if (d < bd) { bd = d; tg = o; }
		}
		if (b->wt <= 0) {
			b->wt = R(1.5f, 4);
			int out = hypotf(b->x - st.tx, b->z - st.tz) > st.tr * .7f || stormInside(b);
			if (tg && bd > 10 && rnd() < .7f) { b->tx = tg->x; b->tz = tg->z; }
			else if (out) { b->tx = st.tx + R(-15, 15); b->tz = st.tz + R(-15, 15); }
			else { b->tx = b->x + R(-40, 40); b->tz = b->z + R(-40, 40); }
		}
		float dx = b->tx - b->x, dz = b->tz - b->z, d = hypotf(dx, dz);
		if (d > (tg ? 9 : 2)) {
			b->dir = atan2f(dx, dz);
			if (!try_move(b, dx / d * 5 * dt, dz / d * 5 * dt)) { b->wt = 0; if (b->ground) b->vy = 6; }
		}
		if (tg) {
			b->dir = atan2f(tg->x - b->x, tg->z - b->z);
			if (b->cd <= 0 && bd < 30) {
				b->cd = R(1.2f, 2.2f);
				bot_shot(b, tg);
				if (rnd() < .65f - bd / 60) hurt(tg, R(14, 26), b);
			}
		}
		phys(b, dt);
	}
	for (int i = 0; i < nents; i++) {
		Ent *e = &ents[i];
		if (!e->dead && !e->fall && stormInside(e)) {
			e->stormT += dt;
			if (e->stormT >= 1) { e->stormT = 0; hurt(e, PH[st.ph].d, NULL); }
		}
	}
}

static void camera_update(float dt) {
	Ent *p = P;
	camOff += ((p->dance ? PI_F : 0) - camOff) * minf(1, dt * 4);
	float yc = yaw + camOff, pk = pitch + kick, cp = cosf(pk);
	Vec3 h = v3(p->x, p->y + 1.55f, p->z);
	Vec3 d = v3(sinf(yc) * cp, sinf(pk), cosf(yc) * cp), rt = v3(-cosf(yc), 0, sinf(yc));
	camPos = v3add(h, v3add(v3mul(d, -3.3f), v3mul(rt, .75f)));
	camPos.y = maxf(camPos.y, gy(camPos.x, camPos.z) + .6f);
	camTgt = v3add(h, v3add(v3mul(d, 30), v3mul(rt, .3f)));
	float tf = p->fall ? 86 : 70;
	if (fabsf(fov - tf) > .05f) fov += (tf - fov) * minf(1, dt * 4);
}

void game_frame(const Input *in, float dt, double now_ms) {
	NOW = now_ms;
	dt = minf(.05f, dt);
	u32 h = in->held;
	/* el stick izquierdo/D-pad tambien navegan por los menus */
	u32 hm = h;
	if (state != ST_PLAY) {
		if (in->ly > .6f) hm |= B_UP;
		if (in->ly < -.6f) hm |= B_DOWN;
		if (in->lx < -.6f) hm |= B_LEFT;
		if (in->lx > .6f) hm |= B_RIGHT;
	}
	u32 pressed = hm & ~prevHeld;
	prevHeld = (state != ST_PLAY) ? hm : h;
	if (state == ST_PLAY) {
		update_play(in, pressed, dt);
	} else {
		handle_menu_input(pressed);
		if (state == ST_PAUSE || state == ST_END) {
			/* el mundo sigue visible; los bots se congelan */
			if (state == ST_END) { fx_step(dt); }
		}
	}
	if (state == ST_PLAY || state == ST_PAUSE || state == ST_END) {
		if (state == ST_PLAY) {
			fx_step(dt);
			for (int i = 0; i < nents; i++) if (ents[i].dead) ents[i].deadT += dt;
			kick *= 1 - minf(1, dt * 9);
		}
		camera_update(dt);
		/* anim: personajes cercanos (o el jugador) */
		for (int i = 0; i < nents; i++) {
			Ent *e = &ents[i];
			e->model = model_of(e);
			if (e->dead) continue;
			if (state == ST_PLAY && (e->me || cam_dist2(e) < 90.0f * 90.0f)) anim_char(e, dt, now_ms);
		}
	}
	if (hitT > 0) hitT -= dt;
	if (dmgT > 0) dmgT -= dt;
	if (toast_t > 0) toast_t -= dt;
	for (int i = 0; i < 8; i++) if (feed_t[i] > 0) feed_t[i] -= dt;
	pirate_tick();
	music_sync();

	/* render */
	gfx_begin_frame(.557f, .788f, .941f);
	if (state == ST_PLAY || state == ST_PAUSE || state == ST_END) {
		render_world();
		hud();
	}
	draw_screens();
	gfx_end_frame();
	if (state == ST_MENU && (in->held & B_SELECT)) quit = 0;
}

/* ---- segunda prueba de la GPU, ya con los datos reales cargados ---- */
static const char *gst_names[6] = {
	"barra de carga (2 rectangulos sin mezcla)",
	"rectangulo con transparencia (mezcla alfa)",
	"logo (textura real con mezcla alfa)",
	"texto (textura de la fuente)",
	"fondo del menu (24 rectangulos)",
	"pantalla de menu completa"};

static int gst_run(int stage, int nframes) {
	int before = gfx_flip_timeouts();
	for (int f = 0; f < nframes; f++) {
		gfx_begin_frame(.18f, .84f, 1.0f);
		gfx_set_2d();
		switch (stage) {
		case 0: ui_rect(340, 340, 600, 16, 0, .3f, .5f, 1); ui_rect(340, 340, 600, 16, 1, 1, 1, 1); break;
		case 1: ui_rect(100, 100, 300, 200, 1, 0, 0, .5f); break;
		case 2: ui_tex(t_logo, 640 - 270, 60, 540, 143, 1); break;
		case 3: ui_text(100, 100, 40, "PS3NITE 123", 1, 1, 1, 1); break;
		case 4: ui_bg(); break;
		default: draw_screens(); break;
		}
		gfx_end_frame();
	}
	return gfx_flip_timeouts() - before;
}

/* 0 = todo bien; si no, (etapa+1) de la primera que atasca la GPU */
int game_gpu_selftest(void) {
	int failed = 0;
	gfx_set_flip_limit(5000);
	for (int st = 0; st < 6; st++) {
		int t = gst_run(st, 4);
		dbg("gpu-test2: etapa %d (%s): %d timeouts de 3", st, gst_names[st], t);
		if (t) { failed = st + 1; break; }
	}
	gfx_set_flip_limit(15000);
	dbg("gpu-test2: fin (resultado %d)", failed);
	return failed;
}
