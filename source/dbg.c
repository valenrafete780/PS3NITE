#include <stdarg.h>
#include <stdio.h>
#include "dbg.h"

#define LOGPATH "/dev_hdd0/game/PS3NITE01/USRDIR/log.txt"
static int started;

/* Abre, escribe y cierra en cada llamada: asi lo escrito queda en disco aunque la consola se cuelgue. */
void dbg(const char *fmt, ...) {
	va_list ap;
	FILE *f = fopen(LOGPATH, started ? "a" : "w");
	started = 1;
	if (f) {
		va_start(ap, fmt);
		vfprintf(f, fmt, ap);
		va_end(ap);
		fputc('\n', f);
		fclose(f);
	}
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
}
