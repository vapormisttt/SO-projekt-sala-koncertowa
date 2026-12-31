#ifndef LISTA_REZERWACJI_H
#define LISTA_REZERWACJI_H

#include "stale.h"

#include <pthread.h>
#include <sys/types.h>
#include <time.h>

typedef struct {
    int id_miejsca;
    int czy_loza;
    pid_t pid_klienta;
    struct timespec czas_wygasniecia;
    int aktywna;
} WpisRezerwacji;

typedef struct {
    WpisRezerwacji wpisy[MAKS_LICZBA_MIEJSC];
    pthread_mutex_t blokada;
    pthread_cond_t warunek;
    int blokada_zainicjalizowana;
    int warunek_zainicjalizowany;
    int zakonczono;
    int fd_powiadomienia;
    int uzyj_fd_powiadomienia;
} ListaRezerwacji;

int inicjalizuj_liste_rezerwacji(ListaRezerwacji *lista, int fd_powiadomienia);
int zniszcz_liste_rezerwacji(ListaRezerwacji *lista);
int porownaj_czasy_rezerwacji(const struct timespec *a, const struct timespec *b);
int oblicz_czas_wygasniecia_rezerwacji(int timeout_s, struct timespec *wynik);
int dodaj_rezerwacje_tymczasowa(ListaRezerwacji *lista, int id_miejsca, int czy_loza, pid_t pid_klienta, const struct timespec *czas_wygasniecia);
int usun_rezerwacje_tymczasowa(ListaRezerwacji *lista, int id_miejsca, int czy_loza, pid_t pid_klienta);
int pobierz_najblizszy_timeout(ListaRezerwacji *lista, struct timespec *najblizszy_wyj, int *id_miejsca_wyj, int *czy_loza_wyj, pid_t *pid_wyj);
int pobierz_wygasla_rezerwacje(ListaRezerwacji *lista, const struct timespec *teraz, WpisRezerwacji *wpis_wyj);
int czekaj_na_najblizsza_wygasla(ListaRezerwacji *lista, WpisRezerwacji *wpis_wyj, int *zakonczono_wyj);
int zakoncz_liste_rezerwacji(ListaRezerwacji *lista);
int czy_lista_rezerwacji_zakonczona(ListaRezerwacji *lista, int *zakonczono_wyj);

#endif
