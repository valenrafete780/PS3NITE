#include <stdarg.h>
#include <stdio.h>
#include "dbg.h"

static FILE *lf;
static int tried;

void dbg(const char *fmt, ...) {
	va_list ap;
	if (!tried) {
		tried = 1;
		lf = fopen("/dev_hdd0/game/PS3NITE01/USRDIR/log.txt", "w");
	}
	if (lf) {
		va_start(ap, fmt);
		vfprintf(lf, fmt, ap);
		va_end(ap);
		fputc('\n', lf);
		fflush(lf);
	}
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
}
