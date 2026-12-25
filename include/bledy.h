#ifndef BLEDY_H
#define BLEDY_H

void zglos_blad_systemowy(const char *kontekst);
_Noreturn void zglos_blad_krytyczny(const char *kontekst, int kod_wyjscia);
void zglos_ostrzezenie_systemowe(const char *kontekst);
int zglos_wyjatek(int kod, const char *komunikat);
void sprawdz_wskaznik(const void *wsk, const char *kontekst);
void wypisz_ostrzezenie(const char *komunikat);

#endif
