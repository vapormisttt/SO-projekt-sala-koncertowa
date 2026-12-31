#include "lista_rezerwacji.h"
#include "bledy.h"

#include <errno.h>
#include <string.h>
#include <unistd.h>

static void wyczysc_wpis(WpisRezerwacji *wpis)
{
    wpis->id_miejsca = -1;
    wpis->czy_loza = 0;
    wpis->pid_klienta = 0;
    wpis->czas_wygasniecia.tv_sec = 0;
    wpis->czas_wygasniecia.tv_nsec = 0;
    wpis->aktywna = 0;
}

static void obudz_przez_fd(int fd)
{
    char bajt = 1;

    if (fd < 0) {
        return;
    }

    for (;;) {
        ssize_t zapisano = write(fd, &bajt, sizeof(bajt));
        if (zapisano >= 0) {
            break;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == EAGAIN) {
            break;
        }
        zglos_ostrzezenie_systemowe("write(fd_powiadomienia)");
        break;
    }
}

static int powiadom_bez_blokady(ListaRezerwacji *lista, int czy_wszystkie)
{
    int kod_blokady;

    if (lista->uzyj_fd_powiadomienia) {
        obudz_przez_fd(lista->fd_powiadomienia);
        return BLAD_BRAK;
    }

    if (czy_wszystkie) {
        kod_blokady = pthread_cond_broadcast(&lista->warunek);
    } else {
        kod_blokady = pthread_cond_signal(&lista->warunek);
    }

    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_ostrzezenie_systemowe(czy_wszystkie ? "pthread_cond_broadcast(lista_rezerwacji)" : "pthread_cond_signal(lista_rezerwacji)");
        return BLAD_SYSTEMOWY;
    }

    return BLAD_BRAK;
}

static int znajdz_najblizszy_indeks(const ListaRezerwacji *lista)
{
    int i;
    int indeks_min = -1;

    for (i = 0; i < MAKS_LICZBA_MIEJSC; i++) {
        if (!lista->wpisy[i].aktywna) {
            continue;
        }
        if (indeks_min < 0
            || porownaj_czasy_rezerwacji(&lista->wpisy[i].czas_wygasniecia, &lista->wpisy[indeks_min].czas_wygasniecia) < 0) {
            indeks_min = i;
        }
    }

    return indeks_min;
}

int porownaj_czasy_rezerwacji(const struct timespec *a, const struct timespec *b)
{
    if (a->tv_sec < b->tv_sec) {
        return -1;
    }
    if (a->tv_sec > b->tv_sec) {
        return 1;
    }
    if (a->tv_nsec < b->tv_nsec) {
        return -1;
    }
    if (a->tv_nsec > b->tv_nsec) {
        return 1;
    }
    return 0;
}

int oblicz_czas_wygasniecia_rezerwacji(int timeout_s, struct timespec *wynik)
{
    if (wynik == NULL || timeout_s <= 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawny timeout lub wskaznik czasu wygasniecia");
    }

    if (clock_gettime(CLOCK_MONOTONIC, wynik) == -1) {
        zglos_blad_systemowy("clock_gettime(CLOCK_MONOTONIC)");
        return BLAD_SYSTEMOWY;
    }

    wynik->tv_sec += (time_t)timeout_s;
    return BLAD_BRAK;
}

int inicjalizuj_liste_rezerwacji(ListaRezerwacji *lista, int fd_powiadomienia)
{
    pthread_condattr_t atrybuty;
    int kod;
    int i;

    if (lista == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "wskaznik ListaRezerwacji jest NULL");
    }

    memset(lista, 0, sizeof(*lista));
    for (i = 0; i < MAKS_LICZBA_MIEJSC; i++) {
        wyczysc_wpis(&lista->wpisy[i]);
    }
    lista->fd_powiadomienia = fd_powiadomienia;
    lista->uzyj_fd_powiadomienia = (fd_powiadomienia >= 0) ? 1 : 0;

    kod = pthread_mutex_init(&lista->blokada, NULL);
    if (kod != 0) {
        errno = kod;
        zglos_blad_systemowy("pthread_mutex_init(lista_rezerwacji)");
        return BLAD_SYSTEMOWY;
    }
    lista->blokada_zainicjalizowana = 1;

    if (!lista->uzyj_fd_powiadomienia) {
        kod = pthread_condattr_init(&atrybuty);
        if (kod != 0) {
            errno = kod;
            zglos_blad_systemowy("pthread_condattr_init(lista_rezerwacji)");
            zniszcz_liste_rezerwacji(lista);
            return BLAD_SYSTEMOWY;
        }

        kod = pthread_condattr_setclock(&atrybuty, CLOCK_MONOTONIC);
        if (kod != 0) {
            errno = kod;
            zglos_blad_systemowy("pthread_condattr_setclock(CLOCK_MONOTONIC)");
            if (pthread_condattr_destroy(&atrybuty) != 0) {
                zglos_ostrzezenie_systemowe("pthread_condattr_destroy");
            }
            zniszcz_liste_rezerwacji(lista);
            return BLAD_SYSTEMOWY;
        }

        kod = pthread_cond_init(&lista->warunek, &atrybuty);
        if (kod != 0) {
            errno = kod;
            zglos_blad_systemowy("pthread_cond_init(lista_rezerwacji)");
            if (pthread_condattr_destroy(&atrybuty) != 0) {
                zglos_ostrzezenie_systemowe("pthread_condattr_destroy");
            }
            zniszcz_liste_rezerwacji(lista);
            return BLAD_SYSTEMOWY;
        }
        lista->warunek_zainicjalizowany = 1;

        kod = pthread_condattr_destroy(&atrybuty);
        if (kod != 0) {
            errno = kod;
            zglos_ostrzezenie_systemowe("pthread_condattr_destroy");
        }
    }

    return BLAD_BRAK;
}

int zniszcz_liste_rezerwacji(ListaRezerwacji *lista)
{
    int wynik = BLAD_BRAK;
    int kod;

    if (lista == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "wskaznik ListaRezerwacji jest NULL");
    }

    if (lista->warunek_zainicjalizowany) {
        kod = pthread_cond_destroy(&lista->warunek);
        lista->warunek_zainicjalizowany = 0;
        if (kod != 0) {
            errno = kod;
            zglos_blad_systemowy("pthread_cond_destroy(lista_rezerwacji)");
            wynik = BLAD_SYSTEMOWY;
        }
    }

    if (lista->blokada_zainicjalizowana) {
        kod = pthread_mutex_destroy(&lista->blokada);
        lista->blokada_zainicjalizowana = 0;
        if (kod != 0) {
            errno = kod;
            zglos_blad_systemowy("pthread_mutex_destroy(lista_rezerwacji)");
            wynik = BLAD_SYSTEMOWY;
        }
    }

    return wynik;
}

int dodaj_rezerwacje_tymczasowa(ListaRezerwacji *lista, int id_miejsca, int czy_loza, pid_t pid_klienta, const struct timespec *czas_wygasniecia)
{
    int i;
    int wolny_indeks = -1;
    int indeks_przed;
    int czy_sygnalizowac = 0;
    int kod_blokady;
    int wynik = BLAD_BRAK;
    int znormalizowana_loza = czy_loza ? 1 : 0;

    if (lista == NULL || id_miejsca < 0 || pid_klienta <= 0 || czas_wygasniecia == NULL
        || czas_wygasniecia->tv_nsec < 0 || czas_wygasniecia->tv_nsec >= 1000000000L) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawne dane rezerwacji tymczasowej");
    }

    kod_blokady = pthread_mutex_lock(&lista->blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(lista_rezerwacji)");
        return BLAD_SYSTEMOWY;
    }

    indeks_przed = znajdz_najblizszy_indeks(lista);

    for (i = 0; i < MAKS_LICZBA_MIEJSC; i++) {
        if (lista->wpisy[i].aktywna
            && lista->wpisy[i].id_miejsca == id_miejsca
            && lista->wpisy[i].czy_loza == znormalizowana_loza) {
            wolny_indeks = i;
            break;
        }
        if (!lista->wpisy[i].aktywna && wolny_indeks < 0) {
            wolny_indeks = i;
        }
    }

    if (wolny_indeks < 0) {
        wynik = zglos_wyjatek(BLAD_LIMIT_PRZEKROCZONY, "brak wolnego miejsca na liscie aktywnych rezerwacji");
    } else {
        if (indeks_przed < 0
            || wolny_indeks == indeks_przed
            || porownaj_czasy_rezerwacji(czas_wygasniecia, &lista->wpisy[indeks_przed].czas_wygasniecia) < 0) {
            czy_sygnalizowac = 1;
        }

        lista->wpisy[wolny_indeks].id_miejsca = id_miejsca;
        lista->wpisy[wolny_indeks].czy_loza = znormalizowana_loza;
        lista->wpisy[wolny_indeks].pid_klienta = pid_klienta;
        lista->wpisy[wolny_indeks].czas_wygasniecia = *czas_wygasniecia;
        lista->wpisy[wolny_indeks].aktywna = 1;

        if (czy_sygnalizowac) {
            powiadom_bez_blokady(lista, 0);
        }
    }

    kod_blokady = pthread_mutex_unlock(&lista->blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(lista_rezerwacji)");
        return BLAD_SYSTEMOWY;
    }

    return wynik;
}

int usun_rezerwacje_tymczasowa(ListaRezerwacji *lista, int id_miejsca, int czy_loza, pid_t pid_klienta)
{
    int i;
    int kod_blokady;
    int wynik = BLAD_REZERWACJA_WYGASLA;
    int znormalizowana_loza = czy_loza ? 1 : 0;

    if (lista == NULL || id_miejsca < 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawny wskaznik listy lub id_miejsca przy usuwaniu rezerwacji");
    }

    kod_blokady = pthread_mutex_lock(&lista->blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(lista_rezerwacji)");
        return BLAD_SYSTEMOWY;
    }

    for (i = 0; i < MAKS_LICZBA_MIEJSC; i++) {
        if (lista->wpisy[i].aktywna
            && lista->wpisy[i].id_miejsca == id_miejsca
            && lista->wpisy[i].czy_loza == znormalizowana_loza
            && (pid_klienta <= 0 || lista->wpisy[i].pid_klienta == pid_klienta)) {
            wyczysc_wpis(&lista->wpisy[i]);
            wynik = BLAD_BRAK;
            powiadom_bez_blokady(lista, 0);
            break;
        }
    }

    kod_blokady = pthread_mutex_unlock(&lista->blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(lista_rezerwacji)");
        return BLAD_SYSTEMOWY;
    }

    return wynik;
}

int pobierz_najblizszy_timeout(ListaRezerwacji *lista, struct timespec *najblizszy_wyj, int *id_miejsca_wyj, int *czy_loza_wyj, pid_t *pid_wyj)
{
    int indeks_min;
    int kod_blokady;

    if (lista == NULL || najblizszy_wyj == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawny wskaznik listy lub najblizszy_wyj");
    }

    kod_blokady = pthread_mutex_lock(&lista->blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(lista_rezerwacji)");
        return BLAD_SYSTEMOWY;
    }

    indeks_min = znajdz_najblizszy_indeks(lista);
    if (indeks_min >= 0) {
        *najblizszy_wyj = lista->wpisy[indeks_min].czas_wygasniecia;
        if (id_miejsca_wyj != NULL) {
            *id_miejsca_wyj = lista->wpisy[indeks_min].id_miejsca;
        }
        if (czy_loza_wyj != NULL) {
            *czy_loza_wyj = lista->wpisy[indeks_min].czy_loza;
        }
        if (pid_wyj != NULL) {
            *pid_wyj = lista->wpisy[indeks_min].pid_klienta;
        }
    }

    kod_blokady = pthread_mutex_unlock(&lista->blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(lista_rezerwacji)");
        return BLAD_SYSTEMOWY;
    }

    return (indeks_min >= 0) ? BLAD_BRAK : BLAD_REZERWACJA_WYGASLA;
}

int pobierz_wygasla_rezerwacje(ListaRezerwacji *lista, const struct timespec *teraz, WpisRezerwacji *wpis_wyj)
{
    int indeks;
    int kod_blokady;
    int wynik = BLAD_REZERWACJA_WYGASLA;

    if (lista == NULL || teraz == NULL || wpis_wyj == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawne argumenty pobierz_wygasla_rezerwacje");
    }

    kod_blokady = pthread_mutex_lock(&lista->blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(lista_rezerwacji)");
        return BLAD_SYSTEMOWY;
    }

    indeks = znajdz_najblizszy_indeks(lista);
    if (indeks >= 0 && porownaj_czasy_rezerwacji(teraz, &lista->wpisy[indeks].czas_wygasniecia) >= 0) {
        *wpis_wyj = lista->wpisy[indeks];
        wyczysc_wpis(&lista->wpisy[indeks]);
        wynik = BLAD_BRAK;
    }

    kod_blokady = pthread_mutex_unlock(&lista->blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(lista_rezerwacji)");
        return BLAD_SYSTEMOWY;
    }

    return wynik;
}

int czekaj_na_najblizsza_wygasla(ListaRezerwacji *lista, WpisRezerwacji *wpis_wyj, int *zakonczono_wyj)
{
    int kod_blokady;
    int wynik = BLAD_SYSTEMOWY;

    if (lista == NULL || wpis_wyj == NULL || zakonczono_wyj == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawne argumenty czekaj_na_najblizsza_wygasla");
    }

    *zakonczono_wyj = 0;

    kod_blokady = pthread_mutex_lock(&lista->blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(lista_rezerwacji)");
        return BLAD_SYSTEMOWY;
    }

    while (!lista->zakonczono) {
        int indeks;
        struct timespec teraz;
        struct timespec termin;

        while (!lista->zakonczono && (indeks = znajdz_najblizszy_indeks(lista)) < 0) {
            kod_blokady = pthread_cond_wait(&lista->warunek, &lista->blokada);
            if (kod_blokady != 0) {
                errno = kod_blokady;
                zglos_blad_systemowy("pthread_cond_wait(lista_rezerwacji)");
                goto koniec;
            }
        }

        if (lista->zakonczono) {
            break;
        }

        if (clock_gettime(CLOCK_MONOTONIC, &teraz) == -1) {
            zglos_blad_systemowy("clock_gettime(CLOCK_MONOTONIC)");
            goto koniec;
        }

        termin = lista->wpisy[indeks].czas_wygasniecia;
        if (porownaj_czasy_rezerwacji(&teraz, &termin) < 0) {
            kod_blokady = pthread_cond_timedwait(&lista->warunek, &lista->blokada, &termin);
            if (kod_blokady == 0 || kod_blokady == ETIMEDOUT) {
                continue;
            }
            errno = kod_blokady;
            zglos_blad_systemowy("pthread_cond_timedwait(lista_rezerwacji)");
            goto koniec;
        }

        *wpis_wyj = lista->wpisy[indeks];
        wyczysc_wpis(&lista->wpisy[indeks]);
        wynik = BLAD_BRAK;
        goto koniec;
    }

    *zakonczono_wyj = 1;
    wynik = BLAD_BRAK;

koniec:
    kod_blokady = pthread_mutex_unlock(&lista->blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(lista_rezerwacji)");
        return BLAD_SYSTEMOWY;
    }

    return wynik;
}

int zakoncz_liste_rezerwacji(ListaRezerwacji *lista)
{
    int wynik = BLAD_BRAK;
    int kod_blokady;

    if (lista == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "wskaznik ListaRezerwacji jest NULL");
    }

    kod_blokady = pthread_mutex_lock(&lista->blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(lista_rezerwacji)");
        return BLAD_SYSTEMOWY;
    }

    lista->zakonczono = 1;
    if (powiadom_bez_blokady(lista, 1) != BLAD_BRAK) {
        wynik = BLAD_SYSTEMOWY;
    }

    kod_blokady = pthread_mutex_unlock(&lista->blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(lista_rezerwacji)");
        return BLAD_SYSTEMOWY;
    }

    return wynik;
}

int czy_lista_rezerwacji_zakonczona(ListaRezerwacji *lista, int *zakonczono_wyj)
{
    int kod_blokady;

    if (lista == NULL || zakonczono_wyj == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawne argumenty czy_lista_rezerwacji_zakonczona");
    }

    kod_blokady = pthread_mutex_lock(&lista->blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(lista_rezerwacji)");
        return BLAD_SYSTEMOWY;
    }

    *zakonczono_wyj = lista->zakonczono;

    kod_blokady = pthread_mutex_unlock(&lista->blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(lista_rezerwacji)");
        return BLAD_SYSTEMOWY;
    }

    return BLAD_BRAK;
}
