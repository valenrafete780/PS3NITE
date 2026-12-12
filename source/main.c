/* PS3NITE - punto de entrada PSL1GHT: video, mando, bucle principal. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <ppu-lv2.h>
#include <sys/process.h>
#include <sys/time.h>
#include <sysutil/sysutil.h>
#include <io/pad.h>
#include "gfx.h"
#include "game.h"
#include "dbg.h"

#define APPID "PS3NITE01"
#define ROOT "/dev_hdd0/game/" APPID "/USRDIR/"

SYS_PROCESS_PARAM(1001, 0x100000)

static volatile int running = 1;
static void sysutil_cb(u64 status, u64 param, void *usrdata) {
	(void)param; (void)usrdata;
	if (status == SYSUTIL_EXIT_GAME) running = 0;
}

static u64 now_us(void) {
	struct timeval tv;
	gettimeofday(&tv, NULL);
	return (u64)tv.tv_sec * 1000000ULL + (u64)tv.tv_usec;
}

/* Con la GPU atascada NO se sale del programa (dejaba la consola bloqueada).
 * Se queda vivo atendiendo al sistema; apaga la consola con el boton de encendido (pulsacion normal). */
static void halt_alive(void) {
	dbg("main: modo espera (GPU atascada). Apaga la consola con su boton.");
	while (running) {
		sysUtilCheckCallback();
		usleep(100000);
	}
}

static float axis(u8 v) { return (v - 128) / 128.0f; }

static void read_pad(Input *in) {
	static padInfo pi;
	static padData pd;
	memset(in, 0, sizeof *in);
	ioPadGetInfo(&pi);
	if (!pi.status[0]) return;
	ioPadGetData(0, &pd);
	if (!pd.len) return;
	u32 h = 0;
	if (pd.BTN_CROSS) h |= B_CROSS;
	if (pd.BTN_CIRCLE) h |= B_CIRCLE;
	if (pd.BTN_SQUARE) h |= B_SQUARE;
	if (pd.BTN_TRIANGLE) h |= B_TRIANGLE;
	if (pd.BTN_L1) h |= B_L1;
	if (pd.BTN_R1) h |= B_R1;
	if (pd.BTN_L2) h |= B_L2;
	if (pd.BTN_R2) h |= B_R2;
	if (pd.BTN_L3) h |= B_L3;
	if (pd.BTN_R3) h |= B_R3;
	if (pd.BTN_UP) h |= B_UP;
	if (pd.BTN_DOWN) h |= B_DOWN;
	if (pd.BTN_LEFT) h |= B_LEFT;
	if (pd.BTN_RIGHT) h |= B_RIGHT;
	if (pd.BTN_START) h |= B_START;
	if (pd.BTN_SELECT) h |= B_SELECT;
	in->held = h;
	in->lx = axis(pd.ANA_L_H);
	in->ly = -axis(pd.ANA_L_V);
	in->rx = axis(pd.ANA_R_H);
	in->ry = -axis(pd.ANA_R_V);
}

/* barra de carga muy simple (antes de que exista la fuente) */
static void draw_loading(int pct) {
	u32 hd;
	gfx_begin_frame(.18f, .84f, 1.0f);
	gfx_set_2d();
	Vtx *v = (Vtx *)gfx_dyn_alloc(12, &hd);
	if (v) {
		float rect[2][4] = {{340, 340, 600, 16}, {340, 340, 6 * pct, 16}};
		float col[2][4] = {{0, .3f, .5f, 1}, {1, 1, 1, 1}};
		for (int r = 0; r < 2; r++) {
			float x = rect[r][0], y = rect[r][1], w = rect[r][2], h = rect[r][3];
			float qx[4] = {x, x + w, x, x + w}, qy[4] = {y, y, y + h, y + h};
			int o[6] = {0, 2, 1, 1, 2, 3};
			for (int i = 0; i < 6; i++) {
				memset(&v[r * 6 + i], 0, sizeof(Vtx));
				v[r * 6 + i].p[0] = qx[o[i]]; v[r * 6 + i].p[1] = qy[o[i]]; v[r * 6 + i].n[2] = 1;
			}
		}
		for (int r = 0; r < 2; r++) {
			GfxMat m;
			memset(&m, 0, sizeof m);
			m.tint[0] = col[r][0]; m.tint[1] = col[r][1]; m.tint[2] = col[r][2]; m.tint[3] = 1;
			gfx_set_mat(&m);
			gfx_set_model(NULL);
			gfx_draw_verts(hd, r * 6, 6);
		}
	}
	gfx_end_frame();
}

/* Dibuja la pantalla de carga durante `ms` milisegundos, atendiendo al sistema, para ver si la GPU aguanta.
 * Devuelve 1 si el flip deja de completarse. */
static int soak(int ms, const char *label) {
	u64 t0 = now_us(), tlog = t0;
	unsigned f = 0;
	int to0 = gfx_flip_timeouts();
	gfx_set_flip_limit(5000);
	while (running && (now_us() - t0) < (u64)ms * 1000ULL) {
		sysUtilCheckCallback();
		draw_loading((int)((f * 2) % 101));
		f++;
		if (gfx_flip_timeouts() != to0) {
			dbg("soak %s: GPU ATASCADA tras %u fotogramas (%lu ms)", label, f, (unsigned long)((now_us() - t0) / 1000));
			gfx_set_flip_limit(15000);
			return 1;
		}
		if (now_us() - tlog > 1000000ULL) {
			dbg("soak %s: %u fotogramas, %lu ms, sigue bien", label, f, (unsigned long)((now_us() - t0) / 1000));
			tlog = now_us();
		}
	}
	gfx_set_flip_limit(15000);
	dbg("soak %s: OK, %u fotogramas", label, f);
	return 0;
}

int main(int argc, char *argv[]) {
	(void)argc; (void)argv;
	dbg("main: inicio");
	sysUtilRegisterCallback(0, sysutil_cb, NULL);
	ioPadInit(7);
	dbg("main: ioPadInit ok");
	int gr = gfx_init();
	dbg("main: gfx_init = %d", gr);
	if (gr != 0) return 1;
	int stf = gfx_selftest();
	dbg("main: selftest terminado (%d)", stf);
	if (stf) {
		dbg("main: la GPU se atasco en la etapa %d", stf - 1);
		halt_alive();
		return 0;
	}

	if (soak(8000, "previo a la carga")) {
		halt_alive();
		return 0;
	}
	int pct = 0;
	while (running && pct < 100) {
		sysUtilCheckCallback();
		pct = game_load_step(ROOT);
		dbg("main: carga %d%%", pct);
		draw_loading(pct);
		dbg("main: draw_loading ok");
	}

	dbg("main: carga terminada");
	if (soak(4000, "posterior a la carga")) {
		halt_alive();
		return 0;
	}
	int gf = game_gpu_selftest();
	if (gf) {
		dbg("main: la GPU se atasco en la etapa %d de la prueba con datos reales", gf - 1);
		halt_alive();
		return 0;
	}
	dbg("main: entrando al bucle");
	Input in;
	u64 last = now_us();
	unsigned long nf = 0;
	while (running && !game_wants_quit()) {
		sysUtilCheckCallback();
		u64 now = now_us();
		float dt = (now - last) / 1000000.0f;
		last = now;
		read_pad(&in);
		game_frame(&in, dt, now / 1000.0);
		if (++nf <= 5 || nf % 600 == 0) dbg("main: frame %lu dt=%.4f held=%u", nf, dt, (unsigned)in.held);
	}
	gfx_shutdown();
	ioPadEnd();
	return 0;
}
