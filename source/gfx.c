/* Backend grafico para PS3 (PSL1GHT + RSX). Un solo vertex/fragment program. */
#include "gfx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <unistd.h>

#include <ppu-lv2.h>
#include <sysutil/video.h>
#include <rsx/rsx.h>

#include "dbg.h"
#include "vertex_vpo.h"
#include "fragment_fpo.h"

#define CB_SIZE 0x100000
#define HOST_SIZE (32 * 1024 * 1024)
#define DYN_SIZE (10 * 1024 * 1024) /* por mitad (doble buffer) */

/* ultimo parametro de rsxTextureFilter: filtro de convolucion (1 = quincunx, como en el SDK oficial).
 * OJO: GCM_TEXTURE_CONVOLUTION_MAG NO es un valor valido aqui y atasca la GPU. */
#define TEX_CONV_QUINCUNX 1

typedef struct { gcmTexture t; void *mem; u32 pitch; } TexImpl;
typedef struct { void *vb; u32 vb_off; void *ib; u32 ib_off; } MeshImpl;

static gcmContextData *ctx;
static u32 sw, sh;
static u32 color_pitch, depth_pitch, depth_offset, color_offset[2];
static void *color_buf[2], *depth_buf;
static int cur_fb = 0, first_fb = 1;

static rsxVertexProgram *vpo;
static rsxFragmentProgram *fpo;
static void *vp_ucode, *fp_buf;
static u32 fp_off, tex_unit;
static rsxProgramConst *c_mv[4], *c_nm[3], *c_tint, *c_emis, *c_cfg;

static u8 *dyn_mem;
static u32 dyn_base_off;
static int dyn_half = 0;
static u32 dyn_cur = 0;

static int dbg_frames;
#define DBGF(...) do { if (dbg_frames < 2) dbg(__VA_ARGS__); } while (0)
static Mat4 g_vp;
static int g_2d = 0;
static GfxTex *white_tex;
static GfxMat cur_mat;
static int cur_mat_valid = 0;
static int tex_dirty = 0;

static int flip_timeouts, flip_limit = 15000, opt_nowait, flip_pending;
static int total_flips;

/* Registra si el buffer de comandos dio la vuelta justo DENTRO de la llamada rsx que acaba de ejecutarse. */
static const u32 *wc_prev;
static int wc_count;
static void wrap_check(const char *label) {
	if (wc_prev && ctx->current < wc_prev) {
		wc_count++;
		dbg("cmd: WRAP n.%d ocurrio DENTRO de la llamada '%s' (fotograma %d)", wc_count, label, total_flips + 1);
	}
	wc_prev = ctx->current;
}
static unsigned cmd_used(void);
static unsigned cmd_size(void);
static void cmd_guard(const char *func);
static void wait_flip(void) {
	int n = 0;
	while (gcmGetFlipStatus() != 0) {
		usleep(200);
		if (++n > flip_limit) { /* 15000 = ~3 s: la GPU no termina el flip */
			dbg("gfx: TIMEOUT esperando el flip nº%d (estado=%d, fb=%d, pendiente=%d, buffer de comandos %u/%u bytes)", total_flips, (int)gcmGetFlipStatus(), cur_fb, flip_pending, cmd_used(), cmd_size());
			flip_timeouts++;
			break;
		}
	}
	gcmResetFlipStatus();
}

static void set_surface(int fb) {
	gcmSurface sf;
	memset(&sf, 0, sizeof sf);
	sf.colorFormat = GCM_SURFACE_X8R8G8B8;
	sf.colorTarget = GCM_SURFACE_TARGET_0;
	sf.colorLocation[0] = GCM_LOCATION_RSX;
	sf.colorOffset[0] = color_offset[fb];
	sf.colorPitch[0] = color_pitch;
	for (int i = 1; i < 4; i++) {
		sf.colorLocation[i] = GCM_LOCATION_RSX;
		sf.colorOffset[i] = 0;
		sf.colorPitch[i] = 64;
	}
	sf.depthFormat = GCM_SURFACE_ZETA_Z24S8;
	sf.depthLocation = GCM_LOCATION_RSX;
	sf.depthOffset = depth_offset;
	sf.depthPitch = depth_pitch;
	sf.type = GCM_SURFACE_TYPE_LINEAR;
	sf.antiAlias = GCM_SURFACE_CENTER_1;
	sf.width = sw;
	sf.height = sh;
	sf.x = 0;
	sf.y = 0;
	rsxSetSurface(ctx, &sf); wrap_check("rsxSetSurface");
}

int gfx_width(void) { return (int)sw; }
int gfx_height(void) { return (int)sh; }

int gfx_init(void) {
	dbg("gfx: memalign host");
	void *host = memalign(1024 * 1024, HOST_SIZE);
	if (!host) return -1;
	dbg("gfx: rsxInit");
	rsxInit(&ctx, CB_SIZE, HOST_SIZE, host);
	if (!ctx) return -2;
	dbg("gfx: rsxInit ok");

	videoState state;
	videoGetState(0, 0, &state);
	u32 rid = state.displayMode.resolution;
	if (videoGetResolutionAvailability(VIDEO_PRIMARY, VIDEO_RESOLUTION_720, VIDEO_ASPECT_AUTO, 0))
		rid = VIDEO_RESOLUTION_720; /* 720p: mejor rendimiento que 1080p */
	videoResolution res;
	videoGetResolution(rid, &res);
	dbg("gfx: resolucion id=%u %ux%u", (unsigned)rid, (unsigned)res.width, (unsigned)res.height);

	videoConfiguration vconfig;
	memset(&vconfig, 0, sizeof vconfig);
	vconfig.resolution = rid;
	vconfig.format = VIDEO_BUFFER_FORMAT_XRGB;
	vconfig.pitch = res.width * 4;
	vconfig.aspect = VIDEO_ASPECT_AUTO;
	int vc = videoConfigure(0, &vconfig, NULL, 0);
	videoGetState(0, 0, &state);
	dbg("gfx: videoConfigure=%d", vc);

	gcmSetFlipMode(GCM_FLIP_VSYNC);
	sw = res.width;
	sh = res.height;
	color_pitch = sw * 4;
	depth_pitch = sw * 4;
	for (int i = 0; i < 2; i++) {
		color_buf[i] = rsxMemalign(64, sh * color_pitch);
		rsxAddressToOffset(color_buf[i], &color_offset[i]);
		gcmSetDisplayBuffer(i, color_offset[i], color_pitch, sw, sh);
	}
	depth_buf = rsxMemalign(64, sh * depth_pitch);
	rsxAddressToOffset(depth_buf, &depth_offset);
	dbg("gfx: buffers color=%p/%p depth=%p", color_buf[0], color_buf[1], depth_buf);

	/* programas */
	vpo = (rsxVertexProgram *)vertex_vpo;
	fpo = (rsxFragmentProgram *)fragment_fpo;
	u32 vps, fps;
	void *fpu;
	rsxVertexProgramGetUCode(vpo, &vp_ucode, &vps);
	rsxFragmentProgramGetUCode(fpo, &fpu, &fps);
	dbg("gfx: vp ucode=%p size=%u, fp ucode=%p size=%u", vp_ucode, (unsigned)vps, fpu, (unsigned)fps);
	fp_buf = rsxMemalign(128, fps);
	memcpy(fp_buf, fpu, fps);
	rsxAddressToOffset(fp_buf, &fp_off);
	const char *mvn[4] = {"mv0", "mv1", "mv2", "mv3"};
	const char *nmn[3] = {"nm0", "nm1", "nm2"};
	for (int i = 0; i < 4; i++) c_mv[i] = rsxVertexProgramGetConst(vpo, mvn[i]);
	for (int i = 0; i < 3; i++) c_nm[i] = rsxVertexProgramGetConst(vpo, nmn[i]);
	c_tint = rsxVertexProgramGetConst(vpo, "tint");
	c_emis = rsxVertexProgramGetConst(vpo, "emis");
	c_cfg = rsxVertexProgramGetConst(vpo, "cfg");
	{
		rsxProgramAttrib *ta = rsxFragmentProgramGetAttrib(fpo, "tex");
		dbg("gfx: consts mv0=%p mv3=%p nm0=%p tint=%p emis=%p cfg=%p texattr=%p", (void *)c_mv[0], (void *)c_mv[3], (void *)c_nm[0], (void *)c_tint, (void *)c_emis, (void *)c_cfg, (void *)ta);
		if (!ta || !c_mv[0] || !c_tint || !c_emis || !c_cfg) { dbg("gfx: FALTAN constantes del shader"); return -3; }
		tex_unit = ta->index;
	}

	/* memoria de vertices dinamicos */
	dyn_mem = (u8 *)rsxMemalign(128, DYN_SIZE * 2);
	dbg("gfx: dyn_mem=%p", (void *)dyn_mem);
	if (!dyn_mem) return -4;
	rsxAddressToOffset(dyn_mem, &dyn_base_off);

	/* textura blanca 1x1 */
	u8 w[4] = {255, 255, 255, 255};
	white_tex = gfx_tex_create(1, 1, w);
	dbg("gfx: textura blanca creada pitch=%u", (unsigned)((TexImpl *)white_tex->impl)->pitch);

	/* primer flip para inicializar el sistema de flips */
	gcmResetFlipStatus();
	gcmSetFlip(ctx, 1);
	rsxFlushBuffer(ctx);
	gcmSetWaitFlip(ctx);
	dbg("gfx: init completo");
	return 0;
}

void gfx_shutdown(void) {
	if (ctx) rsxFinish(ctx, 0);
	gcmSetWaitFlip(ctx);
}

GfxTex *gfx_tex_create(int w, int h, const u8 *argb) {
	GfxTex *t = (GfxTex *)calloc(1, sizeof(GfxTex));
	TexImpl *ti = (TexImpl *)calloc(1, sizeof(TexImpl));
	t->w = w;
	t->h = h;
	t->impl = ti;
	/* las texturas lineales de RSX exigen que cada fila ocupe un multiplo de 64 bytes */
	ti->pitch = ((u32)w * 4 + 63) & ~63u;
	ti->mem = rsxMemalign(128, (size_t)ti->pitch * h);
	memset(ti->mem, 0, (size_t)ti->pitch * h);
	for (int y = 0; y < h; y++) memcpy((u8 *)ti->mem + (size_t)y * ti->pitch, argb + (size_t)y * w * 4, (size_t)w * 4);
	u32 off;
	rsxAddressToOffset(ti->mem, &off);
	ti->t.format = (GCM_TEXTURE_FORMAT_A8R8G8B8 | GCM_TEXTURE_FORMAT_LIN);
	ti->t.mipmap = 1;
	ti->t.dimension = GCM_TEXTURE_DIMS_2D;
	ti->t.cubemap = GCM_FALSE;
	ti->t.remap = ((GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_B_SHIFT) |
	               (GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_G_SHIFT) |
	               (GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_R_SHIFT) |
	               (GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_A_SHIFT) |
	               (GCM_TEXTURE_REMAP_COLOR_B << GCM_TEXTURE_REMAP_COLOR_B_SHIFT) |
	               (GCM_TEXTURE_REMAP_COLOR_G << GCM_TEXTURE_REMAP_COLOR_G_SHIFT) |
	               (GCM_TEXTURE_REMAP_COLOR_R << GCM_TEXTURE_REMAP_COLOR_R_SHIFT) |
	               (GCM_TEXTURE_REMAP_COLOR_A << GCM_TEXTURE_REMAP_COLOR_A_SHIFT));
	ti->t.width = w;
	ti->t.height = h;
	ti->t.depth = 1;
	ti->t.location = GCM_LOCATION_RSX;
	ti->t.pitch = ti->pitch;
	ti->t.offset = off;
	return t;
}

void gfx_tex_update(GfxTex *t, const u8 *argb) {
	TexImpl *ti = (TexImpl *)t->impl;
	for (int y = 0; y < t->h; y++) memcpy((u8 *)ti->mem + (size_t)y * ti->pitch, argb + (size_t)y * t->w * 4, (size_t)t->w * 4);
	tex_dirty = 1;
	cur_mat_valid = 0;
}

GfxMesh *gfx_mesh_create(const Vtx *v, int nv, const u16 *idx, int ni) {
	GfxMesh *m = (GfxMesh *)calloc(1, sizeof(GfxMesh));
	MeshImpl *mi = (MeshImpl *)calloc(1, sizeof(MeshImpl));
	m->nv = nv;
	m->ni = ni;
	m->impl = mi;
	mi->vb = rsxMemalign(128, (size_t)nv * sizeof(Vtx));
	memcpy(mi->vb, v, (size_t)nv * sizeof(Vtx));
	rsxAddressToOffset(mi->vb, &mi->vb_off);
	if (idx && ni > 0) {
		mi->ib = rsxMemalign(128, ((size_t)ni * 2 + 15) & ~15u);
		memcpy(mi->ib, idx, (size_t)ni * 2);
		rsxAddressToOffset(mi->ib, &mi->ib_off);
	}
	return m;
}

/* ------------------------------------------------------------ por frame */
static void frame_clear(float r, float g, float b) {
	set_surface(cur_fb);
	DBGF("gfx:  surface ok (fb %d)", cur_fb);

	f32 scale[4], offset[4];
	scale[0] = sw * 0.5f;
	scale[1] = sh * -0.5f;
	scale[2] = 0.5f;
	scale[3] = 0.0f;
	offset[0] = sw * 0.5f;
	offset[1] = sh * 0.5f;
	offset[2] = 0.5f;
	offset[3] = 0.0f;
	rsxSetViewport(ctx, 0, 0, sw, sh, 0.0f, 1.0f, scale, offset); wrap_check("rsxSetViewport");
	rsxSetScissor(ctx, 0, 0, sw, sh); wrap_check("rsxSetScissor");
	for (int i = 0; i < 8; i++) { rsxSetViewportClip(ctx, i, sw, sh); wrap_check("rsxSetViewportClip"); }
	DBGF("gfx:  viewport ok");

	u32 cc = (255u << 24) | ((u32)(r * 255) << 16) | ((u32)(g * 255) << 8) | (u32)(b * 255);
	rsxSetClearColor(ctx, cc); wrap_check("rsxSetClearColor");
	rsxSetClearDepthStencil(ctx, 0xffffff00); wrap_check("rsxSetClearDepthStencil");
	rsxSetColorMask(ctx, GCM_COLOR_MASK_B | GCM_COLOR_MASK_G | GCM_COLOR_MASK_R | GCM_COLOR_MASK_A); wrap_check("rsxSetColorMask");
	rsxSetColorMaskMrt(ctx, 0); wrap_check("rsxSetColorMaskMrt");
	rsxClearSurface(ctx, GCM_CLEAR_R | GCM_CLEAR_G | GCM_CLEAR_B | GCM_CLEAR_A | GCM_CLEAR_S | GCM_CLEAR_Z); wrap_check("rsxClearSurface");
	DBGF("gfx:  clear ok");}

void gfx_begin_frame(float r, float g, float b) {
	cmd_guard("begin_frame");
	if (dbg_frames < 3) dbg("gfx: begin_frame %d", dbg_frames);
	frame_clear(r, g, b);

	rsxSetDepthFunc(ctx, GCM_LEQUAL); wrap_check("rsxSetDepthFunc");
	rsxSetDepthTestEnable(ctx, GCM_TRUE); wrap_check("rsxSetDepthTestEnable");
	rsxSetDepthWriteEnable(ctx, GCM_TRUE); wrap_check("rsxSetDepthWriteEnable");
	rsxSetShadeModel(ctx, GCM_SHADE_MODEL_SMOOTH); wrap_check("rsxSetShadeModel");
	rsxSetFrontFace(ctx, GCM_FRONTFACE_CCW); wrap_check("rsxSetFrontFace");
	rsxSetCullFaceEnable(ctx, GCM_FALSE); wrap_check("rsxSetCullFaceEnable");
	rsxSetBlendEnable(ctx, GCM_FALSE); wrap_check("rsxSetBlendEnable");
	rsxSetBlendEquation(ctx, GCM_FUNC_ADD, GCM_FUNC_ADD); wrap_check("rsxSetBlendEquation");
	rsxSetAlphaTestEnable(ctx, GCM_FALSE); wrap_check("rsxSetAlphaTestEnable");

	rsxLoadVertexProgram(ctx, vpo, vp_ucode); wrap_check("rsxLoadVertexProgram");
	rsxLoadFragmentProgramLocation(ctx, fpo, fp_off, GCM_LOCATION_RSX); wrap_check("rsxLoadFragmentProgramLocation");
	cur_mat_valid = 0;
	DBGF("gfx:  programas cargados");
}

static unsigned cmd_used(void) { return (unsigned)((unsigned long)ctx->current - (unsigned long)ctx->begin); }
static unsigned cmd_size(void) { return (unsigned)((unsigned long)ctx->end - (unsigned long)ctx->begin); }

/* Buffer de comandos pequeño (~32 KB): da la vuelta (wrap) cada pocos fotogramas. Solo se DETECTA y registra
 * donde ocurre cada wrap (forzarlo desde aqui con ctx->callback colgaba el programa). */
static const u32 *cg_last_cur;
static const char *cg_last_func = "inicio";
static int cg_inner;
static void cmd_guard(const char *func) {
	if (!ctx) return;
	if (cg_last_cur && ctx->current < cg_last_cur) {
		cg_inner++;
		if (cg_inner <= 20) dbg("cmd: WRAP entre llamadas, tras '%s' (n.%d, fotograma %d)", cg_last_func, cg_inner, total_flips + 1);
	}
	cg_last_cur = ctx->current;
	cg_last_func = func;
}

void gfx_end_frame(void) {
	cmd_guard("end_frame");
	total_flips++;
	if (total_flips <= 90) dbg("cmd: fotograma %d, buffer de comandos usado %u de %u bytes", total_flips, cmd_used(), cmd_size());
	if (dbg_frames < 3) dbg("gfx: end_frame %d (antes del flip)", dbg_frames);
	if (flip_pending) wait_flip();
	else gcmResetFlipStatus();
	int r = -1;
	for (int i = 0; i < 50; i++) { /* si la cola de flips esta llena, reintentar */
		r = gcmSetFlip(ctx, cur_fb);
		wrap_check("gcmSetFlip");
		if (r == 0) break;
		if (i == 0) dbg("gfx: gcmSetFlip devolvio %d (fb %d); reintentando", r, cur_fb);
		usleep(2000);
	}
	if (r == 0) {
		rsxFlushBuffer(ctx);
		wrap_check("rsxFlushBuffer");
		if (!opt_nowait) gcmSetWaitFlip(ctx);
		wrap_check("gcmSetWaitFlip");
		first_fb = 0;
		flip_pending = 1;
	} else {
		dbg("gfx: gcmSetFlip FALLO definitivamente (%d)", r);
		flip_pending = 0;
	}
	cur_fb ^= 1;
	dyn_half ^= 1;
	dyn_cur = 0;
	if (dbg_frames < 3) dbg("gfx: end_frame %d ok", dbg_frames);
	dbg_frames++;
}

void gfx_set_camera(const Mat4 *view, const Mat4 *proj) {
	cmd_guard("set_camera");
	g_vp = m4mul(proj, view);
	g_2d = 0;
	rsxSetDepthTestEnable(ctx, GCM_TRUE); wrap_check("rsxSetDepthTestEnable");
}

void gfx_set_2d(void) {
	cmd_guard("set_2d");
	DBGF("gfx:  set_2d");
	Mat4 m;
	memset(&m, 0, sizeof m);
	m.m[0] = 2.0f / 1280.0f;
	m.m[3] = -1.0f;
	m.m[5] = -2.0f / 720.0f;
	m.m[7] = 1.0f;
	m.m[11] = 0.0f;
	m.m[15] = 1.0f;
	g_vp = m;
	g_2d = 1;
	rsxSetDepthTestEnable(ctx, GCM_FALSE); wrap_check("rsxSetDepthTestEnable");
}

void gfx_set_mat(const GfxMat *m) {
	cmd_guard("set_mat");
	DBGF("gfx:  set_mat inicio");
	GfxTex *tex = m->tex ? m->tex : white_tex;
	TexImpl *ti = (TexImpl *)tex->impl;
	if (tex_dirty) {
		rsxInvalidateTextureCache(ctx, GCM_INVALIDATE_TEXTURE); wrap_check("rsxInvalidateTextureCache");
		tex_dirty = 0;
	}
	rsxLoadTexture(ctx, tex_unit, &ti->t); wrap_check("rsxLoadTexture");
	rsxTextureControl(ctx, tex_unit, GCM_TRUE, 0 << 8, 12 << 8, GCM_TEXTURE_MAX_ANISO_1); wrap_check("rsxTextureControl");
	rsxTextureFilter(ctx, tex_unit, 0, GCM_TEXTURE_LINEAR, GCM_TEXTURE_LINEAR, TEX_CONV_QUINCUNX); wrap_check("rsxTextureFilter");
	rsxTextureWrapMode(ctx, tex_unit, GCM_TEXTURE_CLAMP_TO_EDGE, GCM_TEXTURE_CLAMP_TO_EDGE,
	                   GCM_TEXTURE_CLAMP_TO_EDGE, 0, GCM_TEXTURE_ZFUNC_LESS, 0);
	wrap_check("rsxTextureWrapMode");

	float cfg[4] = {m->lit ? 1.0f : 0.0f, (m->fog && !g_2d) ? 1.0f : 0.0f, m->flat ? 1.0f : 0.0f, 0};
	float emis[4] = {m->emis[0], m->emis[1], m->emis[2], 0};
	rsxSetVertexProgramParameter(ctx, vpo, c_tint, (float *)m->tint); wrap_check("rsxSetVertexProgramParameter");
	rsxSetVertexProgramParameter(ctx, vpo, c_emis, emis); wrap_check("rsxSetVertexProgramParameter");
	rsxSetVertexProgramParameter(ctx, vpo, c_cfg, cfg); wrap_check("rsxSetVertexProgramParameter");

	if (m->blend == BLEND_NONE) {
		rsxSetBlendEnable(ctx, GCM_FALSE); wrap_check("rsxSetBlendEnable");
	} else {
		rsxSetBlendEnable(ctx, GCM_TRUE); wrap_check("rsxSetBlendEnable");
		if (m->blend == BLEND_ALPHA)
			rsxSetBlendFunc(ctx, GCM_SRC_ALPHA, GCM_ONE_MINUS_SRC_ALPHA, GCM_SRC_ALPHA, GCM_ONE_MINUS_SRC_ALPHA); wrap_check("rsxSetBlendFunc");
		else
			rsxSetBlendFunc(ctx, GCM_SRC_ALPHA, GCM_ONE, GCM_SRC_ALPHA, GCM_ONE); wrap_check("rsxSetBlendFunc");
	}
	rsxSetDepthWriteEnable(ctx, (m->depth_write && !g_2d) ? GCM_TRUE : GCM_FALSE); wrap_check("rsxSetDepthWriteEnable");
	if (m->alpha_test) {
		rsxSetAlphaTestEnable(ctx, GCM_TRUE); wrap_check("rsxSetAlphaTestEnable");
		rsxSetAlphaFunc(ctx, GCM_GEQUAL, 128); wrap_check("rsxSetAlphaFunc");
	} else {
		rsxSetAlphaTestEnable(ctx, GCM_FALSE); wrap_check("rsxSetAlphaTestEnable");
	}
	cur_mat = *m;
	cur_mat_valid = 1;
	DBGF("gfx:  set_mat fin");
}

void gfx_set_model(const Mat4 *model) {
	cmd_guard("set_model");
	DBGF("gfx:  set_model");
	Mat4 id = m4id();
	if (!model) model = &id;
	Mat4 mvp = m4mul(&g_vp, model);
	for (int i = 0; i < 4; i++) { rsxSetVertexProgramParameter(ctx, vpo, c_mv[i], &mvp.m[i * 4]); wrap_check("rsxSetVertexProgramParameter(mv)"); }
	for (int i = 0; i < 3; i++) {
		float r[4] = {model->m[i * 4 + 0], model->m[i * 4 + 1], model->m[i * 4 + 2], 0};
		rsxSetVertexProgramParameter(ctx, vpo, c_nm[i], r); wrap_check("rsxSetVertexProgramParameter");
	}
}

void *gfx_dyn_alloc(int nv, u32 *handle) {
	DBGF("gfx:  dyn_alloc %d", nv);
	u32 bytes = ((u32)nv * sizeof(Vtx) + 127) & ~127u;
	if (dyn_cur + bytes > DYN_SIZE) {
		*handle = 0;
		return NULL;
	}
	u32 rel = (u32)dyn_half * DYN_SIZE + dyn_cur;
	dyn_cur += bytes;
	*handle = dyn_base_off + rel + 1; /* +1: 0 significa "vertices propios" */
	return dyn_mem + rel;
}

static void bind_vb(u32 off) {
	rsxBindVertexArrayAttrib(ctx, GCM_VERTEX_ATTRIB_POS, 0, off + 0, sizeof(Vtx), 3, GCM_VERTEX_DATA_TYPE_F32,
	                         GCM_LOCATION_RSX); wrap_check("bind POS");
	rsxBindVertexArrayAttrib(ctx, GCM_VERTEX_ATTRIB_NORMAL, 0, off + 12, sizeof(Vtx), 3,
	                         GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX); wrap_check("bind NORMAL");
	rsxBindVertexArrayAttrib(ctx, GCM_VERTEX_ATTRIB_TEX0, 0, off + 24, sizeof(Vtx), 2, GCM_VERTEX_DATA_TYPE_F32,
	                         GCM_LOCATION_RSX);
	wrap_check("bind TEX0");
}

void gfx_draw_indexed(GfxMesh *m, u32 vb_handle, int first_idx, int count) {
	cmd_guard("draw_indexed");
	MeshImpl *mi = (MeshImpl *)m->impl;
	u32 voff = vb_handle ? vb_handle - 1 : mi->vb_off;
	bind_vb(voff);
	rsxDrawIndexArray(ctx, GCM_TYPE_TRIANGLES, mi->ib_off + (u32)first_idx * 2, (u32)count,
	                  GCM_INDEX_TYPE_16B, GCM_LOCATION_RSX);
	wrap_check("rsxDrawIndexArray");
}

void gfx_draw_verts(u32 vb_handle, int first, int count) {
	cmd_guard("draw_verts");
	DBGF("gfx:  draw_verts %d %d", first, count);
	if (!vb_handle) return;
	bind_vb(vb_handle - 1);
	DBGF("gfx:  bind ok");
	rsxDrawVertexArray(ctx, GCM_TYPE_TRIANGLES, (u32)first, (u32)count); wrap_check("rsxDrawVertexArray");
	DBGF("gfx:  draw ok");
}

/* ---- autodiagnostico: fases acumulativas para localizar que atasca la GPU ---- */
static const char *st_names[10] = {
	"solo borrar pantalla",
	"+ estados y carga de shaders",
	"+ set_2d (sin depth test)",
	"+ parametros del vertex shader (uniforms)",
	"+ estados de mezcla / alfa / profundidad",
	"+ rsxLoadTexture",
	"+ rsxTextureControl",
	"+ rsxTextureFilter",
	"+ rsxTextureWrapMode",
	"+ camino completo (set_mat + set_model) y dibujar un rectangulo"};

static void st_mat(int level) {
	gfx_set_2d();
	if (level >= 1) {
		float t[4] = {1, 1, 1, 1}, e[4] = {0, 0, 0, 0}, c[4] = {0, 0, 0, 0};
		rsxSetVertexProgramParameter(ctx, vpo, c_tint, t);
		rsxSetVertexProgramParameter(ctx, vpo, c_emis, e);
		rsxSetVertexProgramParameter(ctx, vpo, c_cfg, c);
		Mat4 id = m4id();
		Mat4 mvp = m4mul(&g_vp, &id);
		for (int i = 0; i < 4; i++) rsxSetVertexProgramParameter(ctx, vpo, c_mv[i], &mvp.m[i * 4]);
		for (int i = 0; i < 3; i++) {
			float r[4] = {id.m[i * 4], id.m[i * 4 + 1], id.m[i * 4 + 2], 0};
			rsxSetVertexProgramParameter(ctx, vpo, c_nm[i], r);
		}
	}
	if (level >= 2) {
		rsxSetBlendEnable(ctx, GCM_FALSE);
		rsxSetDepthWriteEnable(ctx, GCM_FALSE);
		rsxSetAlphaTestEnable(ctx, GCM_FALSE);
	}
	TexImpl *ti = (TexImpl *)white_tex->impl;
	if (level >= 3) rsxLoadTexture(ctx, tex_unit, &ti->t);
	if (level >= 4) rsxTextureControl(ctx, tex_unit, GCM_TRUE, 0 << 8, 12 << 8, GCM_TEXTURE_MAX_ANISO_1);
	if (level >= 5)
		rsxTextureFilter(ctx, tex_unit, 0, GCM_TEXTURE_LINEAR, GCM_TEXTURE_LINEAR, TEX_CONV_QUINCUNX);
	if (level >= 6)
		rsxTextureWrapMode(ctx, tex_unit, GCM_TEXTURE_CLAMP_TO_EDGE, GCM_TEXTURE_CLAMP_TO_EDGE,
		                   GCM_TEXTURE_CLAMP_TO_EDGE, 0, GCM_TEXTURE_ZFUNC_LESS, 0);
}

static int st_run(int stage, int nframes) {
	int before = flip_timeouts;
	for (int f = 0; f < nframes; f++) {
		if (stage == 0) {
			frame_clear(.2f, .4f, .8f);
		} else {
			gfx_begin_frame(.2f, .4f, .8f);
			if (stage >= 2 && stage <= 8) {
				st_mat(stage - 2);
			} else if (stage == 9) {
				GfxMat m;
				memset(&m, 0, sizeof m);
				m.tint[0] = m.tint[1] = m.tint[2] = m.tint[3] = 1;
				gfx_set_2d();
				gfx_set_mat(&m);
				gfx_set_model(NULL);
				u32 hd;
				Vtx *v = (Vtx *)gfx_dyn_alloc(6, &hd);
				if (v) {
					float qx[4] = {100, 400, 100, 400}, qy[4] = {100, 100, 300, 300};
					int o[6] = {0, 2, 1, 1, 2, 3};
					for (int i = 0; i < 6; i++) {
						memset(&v[i], 0, sizeof(Vtx));
						v[i].p[0] = qx[o[i]]; v[i].p[1] = qy[o[i]]; v[i].n[2] = 1;
					}
					gfx_draw_verts(hd, 0, 6);
				}
			}
		}
		gfx_end_frame();
	}
	return flip_timeouts - before;
}

/* devuelve 0 si todo va bien, o (etapa+1) de la primera etapa que atasca la GPU */
int gfx_selftest(void) {
	int failed = 0;
	flip_limit = 5000; /* ~1 s por espera durante el autodiagnostico */
	for (int st = 0; st < 10; st++) {
		int t = st_run(st, 4);
		dbg("selftest: etapa %d (%s): %d timeouts de 3", st, st_names[st], t);
		if (t) {
			failed = st + 1;
			if (st == 0) {
				opt_nowait = 1;
				t = st_run(0, 4);
				dbg("selftest: etapa 0b (sin gcmSetWaitFlip): %d de 3", t);
				opt_nowait = 0;
				flip_pending = 1;
				t = st_run(0, 4);
				dbg("selftest: etapa 0c (flujo del ejemplo oficial): %d de 3", t);
			}
			break;
		}
	}
	flip_limit = 15000;
	dbg("selftest: fin (resultado %d)", failed);
	return failed;
}

int gfx_flip_timeouts(void) { return flip_timeouts; }
void gfx_set_flip_limit(int n) { flip_limit = n; }
