#include <stdarg.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/time.h>
#include "dbg.h"

#define LOGPATH "/dev_hdd0/game/PS3NITE01/USRDIR/log.txt"
#pragma weak fsync /* si el SDK no lo trae, no pasa nada */

static int started;
static long t0_ms;

static long now_ms(void) {
	struct timeval tv;
	gettimeofday(&tv, NULL);
	return (long)(tv.tv_sec * 1000L + tv.tv_usec / 1000L);
}

/* Abre, escribe, sincroniza y cierra en cada llamada: asi lo escrito queda en disco aunque la consola se cuelgue. */
void dbg(const char *fmt, ...) {
	va_list ap;
	long t;
	FILE *f;
	if (!started) t0_ms = now_ms();
	t = now_ms() - t0_ms;
	f = fopen(LOGPATH, started ? "a" : "w");
	started = 1;
	if (f) {
		fprintf(f, "[%4ld.%03ld] ", t / 1000, t % 1000);
		va_start(ap, fmt);
		vfprintf(f, fmt, ap);
		va_end(ap);
		fputc('\n', f);
		fflush(f);
		if (fsync) fsync(fileno(f));
		fclose(f);
	}
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
}
