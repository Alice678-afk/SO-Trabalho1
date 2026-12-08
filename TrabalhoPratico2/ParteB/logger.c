#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>
#include <pthread.h>
#include "logger.h"
 
static FILE *fp = NULL;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
 
int logger_init(const char *path) {
    fp = fopen(path, "w");
    return fp ? 0 : -1;
}
 
void log_event(const char *cat, const char *fmt, ...) {
    if (!fp) return;
 
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
 
    int ret = pthread_mutex_lock(&lock);
    if (ret != 0) {
        fprintf(stderr, "logger: pthread_mutex_lock falhou: %s\n", strerror(ret));
        return;
    }
    fprintf(fp, "[%ld.%03ld] [%s] ", ts.tv_sec, ts.tv_nsec / 1000000, cat);
 
    va_list args;
    va_start(args, fmt);
    vfprintf(fp, fmt, args);
    va_end(args);
 
    fprintf(fp, "\n");
    fflush(fp);
 
    ret = pthread_mutex_unlock(&lock);
    if (ret != 0)
        fprintf(stderr, "logger: pthread_mutex_unlock falhou: %s\n", strerror(ret));
}
 
void logger_close(void) {
    if (fp) {
        fclose(fp);
        fp = NULL;
    }
}
 
