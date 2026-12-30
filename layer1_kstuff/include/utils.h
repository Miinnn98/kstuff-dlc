#ifndef UTILS_H
#define UTILS_H

void notify(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void kstuff_klog_and_file_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#endif
