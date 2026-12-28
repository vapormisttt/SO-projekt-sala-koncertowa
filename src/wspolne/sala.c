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

double pobierz_cene_bazowa_strefy(const KonfiguracjaSymulacji *konf, StrefaSali strefa)
{
    if (konf == NULL) {
        zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "wskaznik konfiguracji jest NULL");
        return -1.0;
    }

    switch (strefa) {
    case PARTER:
        return konf->cena_parter;
    case BALKON:
        return konf->cena_balkon;
    case LOZA:
        return konf->cena_loza;
    default:
        zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "nieznana strefa sali");
        return -1.0;
    }
}

int oblicz_rzad_i_numer_miejsca(int indeks_parteru, int miejsca_na_rzad, int *rzad, int *numer)
{
    if (rzad == NULL || numer == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "wskaznik rzad lub numer jest NULL");
    }

    if (indeks_parteru < 0 || miejsca_na_rzad <= 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawny indeks_parteru lub miejsca_na_rzad");
    }

    if (indeks_parteru / miejsca_na_rzad >= LICZBA_RZEDOW_PARTERU) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "indeks_parteru wykracza poza zakres rzedow 1..12");
    }

    *rzad = (indeks_parteru / miejsca_na_rzad) + 1;
    *numer = (indeks_parteru % miejsca_na_rzad) + 1;

    return BLAD_BRAK;
}

int inicjalizuj_sale(PamiecDzielona *pam, const KonfiguracjaSymulacji *konf)
{
    long long miejsca_razem;
    int miejsca_na_rzad;
    int idx = 0;
    int i;
    int l;
    int s;
    double cena_parter;
    double cena_balkon;
    double cena_loza;

    if (pam == NULL || konf == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "wskaznik pamieci lub konfiguracji jest NULL");
    }

    if (konf->liczba_miejsc_parteru <= 0 || konf->liczba_miejsc_parteru % LICZBA_RZEDOW_PARTERU != 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "liczba_miejsc_parteru musi byc dodatnia i podzielna przez 12");
    }

    if (konf->liczba_miejsc_balkonu < 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "liczba_miejsc_balkonu nie moze byc ujemna");
    }

    if (konf->liczba_loz <= 0 || konf->liczba_loz > LICZBA_LOZ) {
        return zglos_wyjatek(BLAD_LIMIT_PRZEKROCZONY, "liczba_loz musi miescic sie w zakresie [1, LICZBA_LOZ]");
    }

    if (konf->liczba_miejsc_w_lozy <= 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "liczba_miejsc_w_lozy musi byc dodatnia");
    }

    miejsca_razem = (long long)konf->liczba_miejsc_parteru
        + (long long)konf->liczba_miejsc_balkonu
        + (long long)konf->liczba_loz * (long long)konf->liczba_miejsc_w_lozy;
    if (miejsca_razem <= 0 || miejsca_razem > MAKS_LICZBA_MIEJSC) {
        return zglos_wyjatek(BLAD_LIMIT_PRZEKROCZONY, "laczna liczba miejsc przekracza MAKS_LICZBA_MIEJSC");
    }

    cena_parter = pobierz_cene_bazowa_strefy(konf, PARTER);
    cena_balkon = pobierz_cene_bazowa_strefy(konf, BALKON);
    cena_loza = pobierz_cene_bazowa_strefy(konf, LOZA);
    if (cena_parter <= 0.0 || cena_balkon <= 0.0 || cena_loza <= 0.0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "ceny bazowe stref musza byc dodatnie");
    }

    pam->konfiguracja = *konf;
    pam->liczba_miejsc = (int)miejsca_razem;
    pam->liczba_loz = konf->liczba_loz;

    miejsca_na_rzad = konf->liczba_miejsc_parteru / LICZBA_RZEDOW_PARTERU;
    for (i = 0; i < konf->liczba_miejsc_parteru; i++) {
        int rzad = 0;
        int numer = 0;
        int blad = oblicz_rzad_i_numer_miejsca(i, miejsca_na_rzad, &rzad, &numer);

        if (blad != BLAD_BRAK) {
            return blad;
        }

        pam->miejsca[idx].id = idx;
        pam->miejsca[idx].strefa = PARTER;
        pam->miejsca[idx].rzad = rzad;
        pam->miejsca[idx].numer_w_rzedzie = numer;
        pam->miejsca[idx].status = WOLNE;
        pam->miejsca[idx].wlasciciel_pid = 0;
        pam->miejsca[idx].cena_nominalna = cena_parter;
        idx++;
    }

    for (i = 0; i < konf->liczba_miejsc_balkonu; i++) {
        pam->miejsca[idx].id = idx;
        pam->miejsca[idx].strefa = BALKON;
        pam->miejsca[idx].rzad = 1;
        pam->miejsca[idx].numer_w_rzedzie = i + 1;
        pam->miejsca[idx].status = WOLNE;
        pam->miejsca[idx].wlasciciel_pid = 0;
        pam->miejsca[idx].cena_nominalna = cena_balkon;
        idx++;
    }

    for (l = 0; l < konf->liczba_loz; l++) {
        pam->loze[l].id_lozy = l;
        pam->loze[l].id_pierwszego_miejsca = idx;
        pam->loze[l].liczba_miejsc = konf->liczba_miejsc_w_lozy;

        for (s = 0; s < konf->liczba_miejsc_w_lozy; s++) {
            pam->miejsca[idx].id = idx;
            pam->miejsca[idx].strefa = LOZA;
            pam->miejsca[idx].rzad = l + 1;
            pam->miejsca[idx].numer_w_rzedzie = s + 1;
            pam->miejsca[idx].status = WOLNE;
            pam->miejsca[idx].wlasciciel_pid = 0;
            pam->miejsca[idx].cena_nominalna = cena_loza;
            idx++;
        }
    }

    return inicjalizuj_blokady_miejsc(pam);
}

int oblicz_liczbe_wolnych_miejsc(const PamiecDzielona *pam)
{
    int wolne = 0;
    int i;

    if (pam == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "wskaznik PamiecDzielona jest NULL");
    }

    if (pam->liczba_miejsc < 0 || pam->liczba_miejsc > MAKS_LICZBA_MIEJSC) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawna liczba_miejsc w pamieci dzielonej");
    }

    for (i = 0; i < pam->liczba_miejsc; i++) {
        if (pam->miejsca[i].status == WOLNE) {
            wolne++;
        }
    }

    return wolne;
}

int czy_sala_pelna(const PamiecDzielona *pam)
{
    int wolne = oblicz_liczbe_wolnych_miejsc(pam);

    if (wolne < 0) {
        return wolne;
    }

    return (wolne == 0) ? 1 : 0;
}

int znajdz_wolne_miejsce_w_strefie(const PamiecDzielona *pam, StrefaSali strefa)
{
    int i;

    if (pam == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "wskaznik PamiecDzielona jest NULL");
    }

    if (pam->liczba_miejsc < 0 || pam->liczba_miejsc > MAKS_LICZBA_MIEJSC) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawna liczba_miejsc w pamieci dzielonej");
    }

    if (strefa != PARTER && strefa != BALKON && strefa != LOZA) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "nieznana strefa sali");
    }

    for (i = 0; i < pam->liczba_miejsc; i++) {
        if (pam->miejsca[i].strefa == strefa && pam->miejsca[i].status == WOLNE) {
            return pam->miejsca[i].id;
        }
    }

    return BLAD_BRAK_BILETOW;
}
