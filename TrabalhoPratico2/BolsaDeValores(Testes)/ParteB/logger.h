#ifndef LOGGER_H
#define LOGGER_H

int logger_init(const char *path);
void log_event(const char *cat, const char *fmt, ...);
void logger_close(void);

#endif
