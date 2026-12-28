#include "czas_symulacji.h"
#include "bledy.h"
#include "stale.h"

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <time.h>

#define SEKUND_W_MINUCIE 60.0
#define MS_W_SEKUNDZIE 1000L
#define NS_W_MS 1000000L

static pthread_mutex_t muteks_zegara = PTHREAD_MUTEX_INITIALIZER;
static struct timespec czas_startu = {0, 0};
static int aktywna_skala_ms = 0;
static double poczatkowy_czas_s = 0.0;
static int zegar_zainicjalizowany = 0;

int inicjalizuj_zegar(int skala_czasu_ms, double poczatkowy_czas_do_koncertu_min)
{
    struct timespec teraz;
    int kod_blokady;

    if (skala_czasu_ms <= 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "skala_czasu_ms musi byc wieksza od 0");
    }

    if (!isfinite(poczatkowy_czas_do_koncertu_min) || poczatkowy_czas_do_koncertu_min < 0.0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "poczatkowy czas do koncertu musi byc nieujemna liczba skonczona");
    }

    if (clock_gettime(CLOCK_MONOTONIC, &teraz) != 0) {
        zglos_blad_systemowy("clock_gettime(CLOCK_MONOTONIC)");
        return BLAD_SYSTEMOWY;
    }

    kod_blokady = pthread_mutex_lock(&muteks_zegara);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(muteks_zegara)");
        return BLAD_SYSTEMOWY;
    }

    czas_startu = teraz;
    aktywna_skala_ms = skala_czasu_ms;
    poczatkowy_czas_s = poczatkowy_czas_do_koncertu_min * SEKUND_W_MINUCIE;
    zegar_zainicjalizowany = 1;

    kod_blokady = pthread_mutex_unlock(&muteks_zegara);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(muteks_zegara)");
        return BLAD_SYSTEMOWY;
    }

    return BLAD_BRAK;
}

double pobierz_czas_do_koncertu_s(void)
{
    struct timespec teraz;
    struct timespec start;
    int skala;
    double start_s;
    int zainicjalizowany;
    int kod_blokady;
    double roznica_ms;
    double uplynelo_sym_s;

    if (clock_gettime(CLOCK_MONOTONIC, &teraz) != 0) {
        zglos_blad_systemowy("clock_gettime(CLOCK_MONOTONIC)");
        return 0.0;
    }

    kod_blokady = pthread_mutex_lock(&muteks_zegara);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(muteks_zegara)");
        return 0.0;
    }

    zainicjalizowany = zegar_zainicjalizowany;
    start = czas_startu;
    skala = aktywna_skala_ms;
    start_s = poczatkowy_czas_s;

    kod_blokady = pthread_mutex_unlock(&muteks_zegara);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(muteks_zegara)");
        return 0.0;
    }

    if (!zainicjalizowany || skala <= 0) {
        zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "zegar symulacji nie zostal zainicjalizowany");
        return 0.0;
    }

    roznica_ms = (double)(teraz.tv_sec - start.tv_sec) * (double)MS_W_SEKUNDZIE
        + (double)(teraz.tv_nsec - start.tv_nsec) / (double)NS_W_MS;
    uplynelo_sym_s = (roznica_ms / (double)skala) * SEKUND_W_MINUCIE;

    return start_s - uplynelo_sym_s;
}

long przelicz_sekundy_sym_na_ms(double sekundy_sym)
{
    int skala;
    int zainicjalizowany;
    int kod_blokady;
    double ms;
    long wynik;

    if (!isfinite(sekundy_sym) || sekundy_sym < 0.0) {
        zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "liczba sekund symulowanych musi byc nieujemna liczba skonczona");
        return -1L;
    }

    kod_blokady = pthread_mutex_lock(&muteks_zegara);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(muteks_zegara)");
        return -1L;
    }

    zainicjalizowany = zegar_zainicjalizowany;
    skala = aktywna_skala_ms;

    kod_blokady = pthread_mutex_unlock(&muteks_zegara);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(muteks_zegara)");
        return -1L;
    }

    if (!zainicjalizowany || skala <= 0) {
        zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "zegar symulacji nie zostal zainicjalizowany");
        return -1L;
    }

    if (sekundy_sym == 0.0) {
        return 0L;
    }

    ms = (sekundy_sym / SEKUND_W_MINUCIE) * (double)skala;
    if (!isfinite(ms) || ms >= (double)LONG_MAX) {
        return LONG_MAX;
    }

    wynik = (long)ms;
    if (ms > (double)wynik) {
        wynik++;
    }

    return wynik;
}

int uspij_bez_blokowania(long czas_ms)
{
    struct timespec zadanie;
    struct timespec pozostalo;

    if (czas_ms <= 0) {
        return BLAD_BRAK;
    }

    zadanie.tv_sec = (time_t)(czas_ms / MS_W_SEKUNDZIE);
    zadanie.tv_nsec = (czas_ms % MS_W_SEKUNDZIE) * NS_W_MS;

    while (nanosleep(&zadanie, &pozostalo) == -1) {
        if (errno == EINTR) {
            zadanie = pozostalo;
            continue;
        }
        zglos_blad_systemowy("nanosleep");
        return BLAD_SYSTEMOWY;
    }

    return BLAD_BRAK;
}
