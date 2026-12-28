#ifndef CZAS_SYMULACJI_H
#define CZAS_SYMULACJI_H

int inicjalizuj_zegar(int skala_czasu_ms, double poczatkowy_czas_do_koncertu_min);
double pobierz_czas_do_koncertu_s(void);
long przelicz_sekundy_sym_na_ms(double sekundy_sym);
int uspij_bez_blokowania(long czas_ms);

#endif
