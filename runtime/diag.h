#pragma once
#ifdef __cplusplus
extern "C" {
#endif
void diag_open(const char *dir);
void diag(const char *cat, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
int diag_once(const char *key);
double diag_now(void);
#ifdef __cplusplus
}
#endif
