/* Mezclador de audio para PS3 (libaudio). Hilo propio, 48 kHz, 2 canales, float. */
#include "audio.h"
#include "dbg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include <stdint.h>
#include <ppu-types.h>
#include <audio/audio.h>
#include <sys/thread.h>

typedef struct {
	int16_t *pcm; int frames; int ch; float rate;
	float pos; float vol; int loop; volatile int active;
} Voice;

#define NSFX 2
static Voice music_v, sfx_v[NSFX];
static char root[256];
static volatile int running = 0;
static u32 port;
static audioPortConfig cfg;
static sys_ppu_thread_t tid;
static int cur_song = -2;
static volatile int audio_on = 0;
static int16_t *song_pcm[2];
static int song_frames[2];

static int16_t *load_pcm(const char *name, int *frames) {
	char p[300];
	snprintf(p, sizeof p, "%s%s", root, name);
	FILE *f = fopen(p, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	int16_t *b = (int16_t *)malloc(n);
	if (!b) { fclose(f); return NULL; }
	if (fread(b, 1, n, f) != (size_t)n) { /* parcial: seguimos con lo leido */ }
	fclose(f);
	*frames = (int)(n / 4); /* s16 estereo */
	return b;
}

static inline float samp(const Voice *v, int i, int c) {
	int ch = v->ch == 1 ? 0 : c;
	return v->pcm[i * v->ch + ch] * (1.0f / 32768.0f);
}

static void render_block(float *out) {
	for (int f = 0; f < 256; f++) { out[f * 2] = 0; out[f * 2 + 1] = 0; }
	Voice *vs[1 + NSFX] = {&music_v, &sfx_v[0], &sfx_v[1]};
	for (int k = 0; k < 1 + NSFX; k++) {
		Voice *v = vs[k];
		if (!v->active || !v->pcm || v->frames < 2) continue;
		float step = v->rate / 48000.0f;
		for (int f = 0; f < 256; f++) {
			int i = (int)v->pos;
			if (i >= v->frames - 1) {
				if (v->loop) { v->pos -= (float)(v->frames - 1); i = (int)v->pos; }
				else { v->active = 0; break; }
			}
			float fr = v->pos - i;
			for (int c = 0; c < 2; c++) {
				float a = samp(v, i, c), b = samp(v, i + 1, c);
				out[f * 2 + c] += (a + (b - a) * fr) * v->vol;
			}
			v->pos += step;
		}
	}
	for (int f = 0; f < 512; f++) {
		if (out[f] > 1.0f) out[f] = 1.0f;
		else if (out[f] < -1.0f) out[f] = -1.0f;
	}
}

static void mixer(void) {
	float *base = (float *)(uintptr_t)cfg.audioDataStart;
	u64 nb = cfg.numBlocks;
	volatile u64 *rd = (volatile u64 *)(uintptr_t)cfg.readIndex;
	u64 wr = (*rd + 1) % nb;
	while (running) {
		u64 r = *rd;
		while (((wr + nb - r) % nb) < nb - 1) {
			render_block(base + wr * 256 * 2);
			wr = (wr + 1) % nb;
		}
		usleep(2000);
	}
}

/* Todo el arranque del audio ocurre en este hilo: si alguna llamada se bloquea, el juego sigue sin sonido. */
static void audio_thread(void *arg) {
	(void)arg;
	dbg("audio: hilo iniciado");
	/* disparo: ruido con caida exponencial (mono, 48 kHz) */
	{
		int n = (int)(48000 * 0.3f);
		int16_t *b = (int16_t *)malloc(n * 4);
		if (b) {
			for (int i = 0; i < n; i++) {
				float s = ((rand() / (float)RAND_MAX) * 2 - 1) * expf(-(float)i / n * 9.0f);
				b[i * 2] = b[i * 2 + 1] = (int16_t)(s * 30000);
			}
			sfx_v[SND_SHOT].frames = n;
			sfx_v[SND_SHOT].ch = 2;
			sfx_v[SND_SHOT].rate = 48000;
			sfx_v[SND_SHOT].pcm = b; /* pcm al final: audio_sfx() lo usa como "listo" */
		}
	}
	dbg("audio: sonido de disparo generado");
	{
		int fr = 0;
		int16_t *b = load_pcm("pirate.pcm", &fr);
		dbg("audio: pirate.pcm cargado=%p frames=%d", (void *)b, fr);
		if (b) {
			sfx_v[SND_PIRATE].frames = fr;
			sfx_v[SND_PIRATE].ch = 2;
			sfx_v[SND_PIRATE].rate = 24000;
			sfx_v[SND_PIRATE].pcm = b;
		}
	}
	audioPortParam params;
	memset(&params, 0, sizeof params);
	params.numChannels = AUDIO_PORT_2CH;
	params.numBlocks = AUDIO_BLOCK_8;
	params.attrib = 0;
	params.level = 1.0f;
	dbg("audio: audioInit...");
	int r = audioInit();
	dbg("audio: audioInit = %d", r);
	if (r != 0) sysThreadExit(0);
	dbg("audio: audioPortOpen...");
	r = audioPortOpen(&params, &port);
	dbg("audio: audioPortOpen = %d (puerto %u)", r, (unsigned)port);
	if (r != 0) sysThreadExit(0);
	r = audioGetPortConfig(port, &cfg);
	dbg("audio: audioGetPortConfig = %d bloques=%u datos=0x%x", r, (unsigned)cfg.numBlocks, (unsigned)cfg.audioDataStart);
	if (r != 0 || cfg.numBlocks == 0 || cfg.audioDataStart == 0) sysThreadExit(0);
	r = audioPortStart(port);
	dbg("audio: audioPortStart = %d", r);
	running = 1;
	audio_on = 1;
	mixer();
	sysThreadExit(0);
}

void audio_init(const char *r) {
	snprintf(root, sizeof root, "%s", r);
#ifdef PS3NITE_AUDIO
	static char name[] = "ps3nite_audio";
	int e = sysThreadCreate(&tid, audio_thread, NULL, 1500, 0x20000, THREAD_JOINABLE, name);
	dbg("audio: sysThreadCreate = %d", e);
#else
	(void)audio_thread; (void)tid;
	dbg("audio: DESACTIVADO (se activa compilando con -DPS3NITE_AUDIO)");
#endif
}

void audio_sfx(int id, float vol) {
	if (!audio_on) return;
	Voice *v = &sfx_v[id];
	if (!v->pcm) return;
	v->pos = 0;
	v->vol = vol;
	v->loop = 0;
	v->active = 1;
}

void audio_sfx_stop(int id) { sfx_v[id].active = 0; }

float audio_sfx_time(int id) {
	Voice *v = &sfx_v[id];
	if (!v->active) return -1.0f;
	return v->pos / v->rate;
}

void audio_music(int song) {
	if (!audio_on) return;
	if (song == cur_song) return;
	cur_song = song;
	music_v.active = 0;
	if (song < 0) return;
	if (!song_pcm[song]) {
		song_pcm[song] = load_pcm(song == 0 ? "song.pcm" : "song2.pcm", &song_frames[song]);
		if (!song_pcm[song]) return;
	}
	music_v.pcm = song_pcm[song];
	music_v.frames = song_frames[song];
	music_v.ch = 2;
	music_v.rate = 24000;
	music_v.pos = 0;
	music_v.vol = 0.55f;
	music_v.loop = 1;
	music_v.active = 1;
}
