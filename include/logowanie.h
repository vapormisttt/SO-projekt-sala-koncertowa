#ifndef LOGOWANIE_H
#define LOGOWANIE_H

#include <sys/types.h>

void ustaw_wyjscie_logow(int wypisuj_stdout, int uzywaj_kolorow);
int otworz_plik_logow(const char *sciezka);
int zamknij_plik_logow(void);
int zapisz_log(const char *rola, const char *format, ...);
int zapisz_log_procesu(const char *rola, pid_t pid, const char *format, ...);

#endif
