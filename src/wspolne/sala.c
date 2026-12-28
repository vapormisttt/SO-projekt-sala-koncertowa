#include "sala.h"
#include "bledy.h"
#include "stale.h"

#include <errno.h>
#include <pthread.h>

static int sprawdz_zakresy(const PamiecDzielona *pam)
{
    if (pam == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "wskaznik PamiecDzielona jest NULL");
    }

    if (pam->liczba_miejsc < 0 || pam->liczba_miejsc > MAKS_LICZBA_MIEJSC) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawna liczba_miejsc w pamieci dzielonej");
    }

    if (pam->liczba_loz < 0 || pam->liczba_loz > LICZBA_LOZ) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawna liczba_loz w pamieci dzielonej");
    }

    return BLAD_BRAK;
}

static int sprawdz_indeks_miejsca(const PamiecDzielona *pam, int id_miejsca)
{
    if (pam == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "wskaznik PamiecDzielona jest NULL");
    }

    if (pam->liczba_miejsc < 0 || pam->liczba_miejsc > MAKS_LICZBA_MIEJSC) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawna liczba_miejsc w pamieci dzielonej");
    }

    if (id_miejsca < 0 || id_miejsca >= pam->liczba_miejsc) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawny id_miejsca");
    }

    return BLAD_BRAK;
}

static int sprawdz_indeks_lozy(const PamiecDzielona *pam, int id_lozy)
{
    if (pam == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "wskaznik PamiecDzielona jest NULL");
    }

    if (pam->liczba_loz < 0 || pam->liczba_loz > LICZBA_LOZ) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawna liczba_loz w pamieci dzielonej");
    }

    if (id_lozy < 0 || id_lozy >= pam->liczba_loz) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawny id_lozy");
    }

    return BLAD_BRAK;
}

static int sprobuj_zablokowac_muteks(pthread_mutex_t *muteks, const char *kontekst)
{
    int kod = pthread_mutex_trylock(muteks);

    if (kod == 0) {
        return BLAD_BRAK;
    }

    if (kod == EBUSY) {
        return BLAD_MIEJSCE_NIEDOSTEPNE;
    }

    errno = kod;
    zglos_blad_systemowy(kontekst);
    return BLAD_SYSTEMOWY;
}

static int odblokuj_muteks(pthread_mutex_t *muteks, const char *kontekst)
{
    int kod = pthread_mutex_unlock(muteks);

    if (kod != 0) {
        errno = kod;
        zglos_blad_systemowy(kontekst);
        return BLAD_SYSTEMOWY;
    }

    return BLAD_BRAK;
}

int inicjalizuj_blokady_miejsc(PamiecDzielona *pam)
{
    pthread_mutexattr_t atrybuty;
    int kod;
    int i;
    int zainicjalizowane_miejsca = 0;
    int zainicjalizowane_loze = 0;
    int blad = sprawdz_zakresy(pam);

    if (blad != BLAD_BRAK) {
        return blad;
    }

    kod = pthread_mutexattr_init(&atrybuty);
    if (kod != 0) {
        errno = kod;
        zglos_blad_systemowy("pthread_mutexattr_init");
        return BLAD_SYSTEMOWY;
    }

    kod = pthread_mutexattr_setpshared(&atrybuty, PTHREAD_PROCESS_SHARED);
    if (kod != 0) {
        errno = kod;
        zglos_blad_systemowy("pthread_mutexattr_setpshared");
        kod = pthread_mutexattr_destroy(&atrybuty);
        if (kod != 0) {
            errno = kod;
            zglos_ostrzezenie_systemowe("pthread_mutexattr_destroy");
        }
        return BLAD_SYSTEMOWY;
    }

    for (i = 0; i < pam->liczba_miejsc; i++) {
        kod = pthread_mutex_init(&pam->miejsca[i].blokada, &atrybuty);
        if (kod != 0) {
            errno = kod;
            zglos_blad_systemowy("pthread_mutex_init(miejsce)");
            goto wycofaj;
        }
        zainicjalizowane_miejsca++;
    }

    for (i = 0; i < pam->liczba_loz; i++) {
        kod = pthread_mutex_init(&pam->loze[i].blokada, &atrybuty);
        if (kod != 0) {
            errno = kod;
            zglos_blad_systemowy("pthread_mutex_init(loza)");
            goto wycofaj;
        }
        zainicjalizowane_loze++;
    }

    kod = pthread_mutexattr_destroy(&atrybuty);
    if (kod != 0) {
        errno = kod;
        zglos_blad_systemowy("pthread_mutexattr_destroy");
        return BLAD_SYSTEMOWY;
    }

    return BLAD_BRAK;

wycofaj:
    for (i = 0; i < zainicjalizowane_loze; i++) {
        kod = pthread_mutex_destroy(&pam->loze[i].blokada);
        if (kod != 0) {
            errno = kod;
            zglos_ostrzezenie_systemowe("pthread_mutex_destroy(loza)");
        }
    }
    for (i = 0; i < zainicjalizowane_miejsca; i++) {
        kod = pthread_mutex_destroy(&pam->miejsca[i].blokada);
        if (kod != 0) {
            errno = kod;
            zglos_ostrzezenie_systemowe("pthread_mutex_destroy(miejsce)");
        }
    }
    kod = pthread_mutexattr_destroy(&atrybuty);
    if (kod != 0) {
        errno = kod;
        zglos_ostrzezenie_systemowe("pthread_mutexattr_destroy");
    }
    return BLAD_SYSTEMOWY;
}

int zniszcz_blokady_miejsc(PamiecDzielona *pam)
{
    int wynik = BLAD_BRAK;
    int kod;
    int i;
    int blad = sprawdz_zakresy(pam);

    if (blad != BLAD_BRAK) {
        return blad;
    }

    for (i = 0; i < pam->liczba_miejsc; i++) {
        kod = pthread_mutex_destroy(&pam->miejsca[i].blokada);
        if (kod != 0) {
            errno = kod;
            zglos_blad_systemowy("pthread_mutex_destroy(miejsce)");
            wynik = BLAD_SYSTEMOWY;
        }
    }

    for (i = 0; i < pam->liczba_loz; i++) {
        kod = pthread_mutex_destroy(&pam->loze[i].blokada);
        if (kod != 0) {
            errno = kod;
            zglos_blad_systemowy("pthread_mutex_destroy(loza)");
            wynik = BLAD_SYSTEMOWY;
        }
    }

    return wynik;
}

int sprobuj_zablokowac_fotel(PamiecDzielona *pam, int id_miejsca)
{
    int blad = sprawdz_indeks_miejsca(pam, id_miejsca);

    if (blad != BLAD_BRAK) {
        return blad;
    }

    return sprobuj_zablokowac_muteks(&pam->miejsca[id_miejsca].blokada, "pthread_mutex_trylock(fotel)");
}

int zablokuj_fotel(PamiecDzielona *pam, int id_miejsca)
{
    int kod;
    int blad = sprawdz_indeks_miejsca(pam, id_miejsca);

    if (blad != BLAD_BRAK) {
        return blad;
    }

    kod = pthread_mutex_lock(&pam->miejsca[id_miejsca].blokada);
    if (kod != 0) {
        errno = kod;
        zglos_blad_systemowy("pthread_mutex_lock(fotel)");
        return BLAD_SYSTEMOWY;
    }

    return BLAD_BRAK;
}

int odblokuj_fotel(PamiecDzielona *pam, int id_miejsca)
{
    int blad = sprawdz_indeks_miejsca(pam, id_miejsca);

    if (blad != BLAD_BRAK) {
        return blad;
    }

    return odblokuj_muteks(&pam->miejsca[id_miejsca].blokada, "pthread_mutex_unlock(fotel)");
}

int sprobuj_zablokowac_loze(PamiecDzielona *pam, int id_lozy)
{
    int blad = sprawdz_indeks_lozy(pam, id_lozy);

    if (blad != BLAD_BRAK) {
        return blad;
    }

    return sprobuj_zablokowac_muteks(&pam->loze[id_lozy].blokada, "pthread_mutex_trylock(loza)");
}

int odblokuj_loze(PamiecDzielona *pam, int id_lozy)
{
    int blad = sprawdz_indeks_lozy(pam, id_lozy);

    if (blad != BLAD_BRAK) {
        return blad;
    }

    return odblokuj_muteks(&pam->loze[id_lozy].blokada, "pthread_mutex_unlock(loza)");
}
