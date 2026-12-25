#ifndef KONFIGURACJA_H
#define KONFIGURACJA_H

#include "stale.h"

#define DOMYSLNA_SCIEZKA_KONFIGURACJI "config/domyslna.conf"

typedef struct {
    int liczba_miejsc_parteru;
    int liczba_miejsc_balkonu;
    int liczba_loz;
    int liczba_miejsc_w_lozy;
    int liczba_klientow;
    int timeout_rezerwacji_s;
    int prog_duzej_puli_posrednika;
    int skala_czasu_ms;
    double cena_parter;
    double cena_balkon;
    double cena_loza;
    double procent_zwrotow_kasa;
    double procent_odsprzedazy_posrednik;
    double procent_szukajacych_posrednika;
    double procent_gong_1;
    double procent_gong_2;
    double procent_gong_3;
    char sciezka_logu[ROZMIAR_BUFORA_SCIEZKI];
} KonfiguracjaSymulacji;

#endif
