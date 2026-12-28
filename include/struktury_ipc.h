#ifndef STRUKTURY_IPC_H
#define STRUKTURY_IPC_H

#include "konfiguracja.h"
#include "stale.h"

#include <pthread.h>
#include <sys/types.h>
#include <time.h>

typedef enum {
    PARTER = 0,
    BALKON = 1,
    LOZA = 2
} StrefaSali;

typedef enum {
    BRAK_GONGU = 0,
    GONG_1 = 1,
    GONG_2 = 2,
    GONG_3 = 3
} NumerGongu;

typedef struct {
    int id;
    StrefaSali strefa;
    int rzad;
    int numer_w_rzedzie;
    StatusMiejsca status;
    pid_t wlasciciel_pid;
    double cena_nominalna;
    pthread_mutex_t blokada;
} StanMiejsca;

typedef struct {
    int id_lozy;
    int id_pierwszego_miejsca;
    int liczba_miejsc;
    pthread_mutex_t blokada;
} StanLozy;

typedef struct {
    int wydane_zetony;
    int przyjmowanie_wstrzymane;
    int stany_zetonow[MAKS_MIEJSC_W_SZATNI];
    pthread_mutex_t blokada;
} StanSzatni;

typedef struct {
    int liczba_biletow;
    int czy_duza_pula;
    double mnoznik_ceny;
    pthread_mutex_t blokada;
} StanPosrednika;

typedef struct {
    int sprzedane;
    int zwrocone_kasa;
    int odkupione_posrednik;
    int sprzedane_posrednik;
    int rozdane_za_darmo;
    int wygasle_rezerwacje;
    int wpuszczeni_gong1;
    int wpuszczeni_gong2;
    int spoznieni_gong3;
    double przychod_kasa;
    double przychod_posrednik;
    pthread_mutex_t blokada;
} StatystykiKoncertu;

typedef struct {
    KonfiguracjaSymulacji konfiguracja;
    int liczba_miejsc;
    StanMiejsca miejsca[MAKS_LICZBA_MIEJSC];
    int liczba_loz;
    StanLozy loze[LICZBA_LOZ];
    StanSzatni szatnia;
    StanPosrednika posrednik;
    StatystykiKoncertu statystyki;
    int kasa_zamknieta;
    int ewakuacja;
    NumerGongu biezacy_gong;
    struct timespec czas_startu_symulacji;
    double czas_do_koncertu_s;
    pthread_mutex_t blokada_stanu;
} PamiecDzielona;

#endif
