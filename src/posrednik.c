#include "bledy.h"
#include "ipc_pomocnicze.h"
#include "komunikaty.h"
#include "logowanie.h"
#include "sala.h"
#include "stale.h"
#include "struktury_ipc.h"

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define INDEKS_SEM_LOGU 0

typedef struct {
    int id_miejsca;
    double cena_nominalna;
    int aktywny;
} BiletPosrednika;

static volatile sig_atomic_t zakoncz_prace = 0;
static BiletPosrednika pula_biletow[MAKS_LICZBA_MIEJSC];
static int liczba_w_puli = 0;

static void obsluz_sygnal_zakonczenia(int sygnal)
{
    (void)sygnal;
    zakoncz_prace = 1;
}

static int skonfiguruj_sygnaly_posrednika(void)
{
    struct sigaction akcja;

    memset(&akcja, 0, sizeof(akcja));
    akcja.sa_handler = obsluz_sygnal_zakonczenia;
    if (sigemptyset(&akcja.sa_mask) == -1) {
        zglos_blad_systemowy("sigemptyset");
        return BLAD_SYSTEMOWY;
    }
    akcja.sa_flags = 0;

    if (sigaction(SIGTERM, &akcja, NULL) == -1) {
        zglos_blad_systemowy("sigaction(SIGTERM)");
        return BLAD_SYSTEMOWY;
    }

    if (sigaction(SIGINT, &akcja, NULL) == -1) {
        zglos_blad_systemowy("sigaction(SIGINT)");
        return BLAD_SYSTEMOWY;
    }

    return BLAD_BRAK;
}

static int parsuj_parametr_int(const char *tekst, int min_wartosc, int *wynik, const char *nazwa)
{
    char *koniec = NULL;
    long wartosc;
    char komunikat[ROZMIAR_BUFORA_KOMUNIKATU];

    if (tekst == NULL || tekst[0] == '\0' || wynik == NULL) {
        snprintf(komunikat, sizeof(komunikat), "niepoprawny parametr %s", nazwa);
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, komunikat);
    }

    errno = 0;
    wartosc = strtol(tekst, &koniec, 10);
    if (errno != 0 || koniec == tekst || *koniec != '\0' || wartosc < min_wartosc || wartosc > INT_MAX) {
        snprintf(komunikat, sizeof(komunikat), "niepoprawna wartosc '%s' dla parametru %s", tekst, nazwa);
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, komunikat);
    }

    *wynik = (int)wartosc;
    return BLAD_BRAK;
}

static void zaloguj_posrednik(int semid, const char *format, ...)
{
    char bufor[ROZMIAR_BUFORA_LOGU];
    va_list arg;
    int zablokowany = 0;

    va_start(arg, format);
    vsnprintf(bufor, sizeof(bufor), format, arg);
    va_end(arg);

    if (semid >= 0) {
        if (operuj_semaforem(semid, INDEKS_SEM_LOGU, -1, 0) == BLAD_BRAK) {
            zablokowany = 1;
        }
    }

    zapisz_log("POSREDNIK", "%s", bufor);

    if (zablokowany) {
        operuj_semaforem(semid, INDEKS_SEM_LOGU, 1, 0);
    }
}

static int dodaj_bilet_do_puli(int id_miejsca, double cena_nominalna)
{
    int i;

    for (i = 0; i < MAKS_LICZBA_MIEJSC; i++) {
        if (!pula_biletow[i].aktywny) {
            pula_biletow[i].id_miejsca = id_miejsca;
            pula_biletow[i].cena_nominalna = cena_nominalna;
            pula_biletow[i].aktywny = 1;
            liczba_w_puli++;
            return BLAD_BRAK;
        }
    }

    return BLAD_LIMIT_PRZEKROCZONY;
}

static int aktualizuj_stan_posrednika(PamiecDzielona *pam, double mnoznik)
{
    int kod_blokady = pthread_mutex_lock(&pam->posrednik.blokada);

    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(posrednik)");
        return BLAD_SYSTEMOWY;
    }

    pam->posrednik.liczba_biletow = liczba_w_puli;
    pam->posrednik.czy_duza_pula = (liczba_w_puli >= pam->konfiguracja.prog_duzej_puli_posrednika) ? 1 : 0;
    pam->posrednik.mnoznik_ceny = mnoznik;

    kod_blokady = pthread_mutex_unlock(&pam->posrednik.blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(posrednik)");
        return BLAD_SYSTEMOWY;
    }

    return BLAD_BRAK;
}

static int pobierz_biezacy_gong(PamiecDzielona *pam, NumerGongu *gong_wyj)
{
    int kod_blokady = pthread_mutex_lock(&pam->blokada_stanu);

    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(blokada_stanu)");
        return BLAD_SYSTEMOWY;
    }

    *gong_wyj = pam->biezacy_gong;

    kod_blokady = pthread_mutex_unlock(&pam->blokada_stanu);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(blokada_stanu)");
        return BLAD_SYSTEMOWY;
    }

    return BLAD_BRAK;
}

static double zaokraglij_do_groszy(double kwota)
{
    double wynik;

    if (!isfinite(kwota) || kwota < 0.0) {
        return 0.0;
    }

    wynik = round(kwota * 100.0) / 100.0;
    if (wynik < 0.0) {
        wynik = 0.0;
    }

    return wynik;
}

static int oblicz_cene_posrednika(PamiecDzielona *pam, double cena_nominalna, double *mnoznik_wyj, double *cena_wyj)
{
    int pelna;
    int duza_pula;
    NumerGongu gong = BRAK_GONGU;
    double mnoznik;
    double cena;
    int blad;

    if (pam == NULL || !isfinite(cena_nominalna) || cena_nominalna < 0.0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawne argumenty oblicz_cene_posrednika");
    }

    pelna = czy_sala_pelna(pam);
    if (pelna < 0) {
        return pelna;
    }

    blad = pobierz_biezacy_gong(pam, &gong);
    if (blad != BLAD_BRAK) {
        return blad;
    }

    duza_pula = (liczba_w_puli >= pam->konfiguracja.prog_duzej_puli_posrednika) ? 1 : 0;
    mnoznik = pelna ? MNOZNIK_CENY_POSREDNIK_PELNA : MNOZNIK_CENY_POSREDNIK_WOLNE;

    if (gong == GONG_3) {
        mnoznik = 0.0;
    } else if (duza_pula && gong == GONG_1) {
        mnoznik *= (1.0 - OBNIZKA_GONG_1);
    } else if (duza_pula && gong == GONG_2) {
        mnoznik *= (1.0 - OBNIZKA_GONG_1) * (1.0 - OBNIZKA_GONG_2);
    }

    if (!isfinite(mnoznik) || mnoznik < 0.0) {
        mnoznik = 0.0;
    }

    blad = aktualizuj_stan_posrednika(pam, mnoznik);
    if (blad != BLAD_BRAK) {
        return blad;
    }

    cena = cena_nominalna * mnoznik;
    if (cena < 0.0) {
        cena = 0.0;
    }
    cena = zaokraglij_do_groszy(cena);

    if (mnoznik_wyj != NULL) {
        *mnoznik_wyj = mnoznik;
    }
    if (cena_wyj != NULL) {
        *cena_wyj = cena;
    }

    return BLAD_BRAK;
}

static int znajdz_bilet_w_puli(int preferowane_id)
{
    int i;

    if (preferowane_id >= 0) {
        for (i = 0; i < MAKS_LICZBA_MIEJSC; i++) {
            if (pula_biletow[i].aktywny && pula_biletow[i].id_miejsca == preferowane_id) {
                return i;
            }
        }
        return -1;
    }

    for (i = 0; i < MAKS_LICZBA_MIEJSC; i++) {
        if (pula_biletow[i].aktywny) {
            return i;
        }
    }

    return -1;
}

static int sprzedaj_bilet_posrednika(PamiecDzielona *pam, const KomunikatIPC *zlecenie, int *id_miejsca_wyj, double *cena_wyj, int *czy_darmowy_wyj)
{
    int indeks;
    int id_miejsca;
    double cena_nominalna;
    double cena_koncowa = 0.0;
    double mnoznik = 0.0;
    int kod_blokady;
    int blad;

    if (pam == NULL || zlecenie == NULL || zlecenie->nadawca_pid <= 0
        || id_miejsca_wyj == NULL || cena_wyj == NULL || czy_darmowy_wyj == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawne argumenty sprzedaj_bilet_posrednika");
    }

    *id_miejsca_wyj = -1;
    *cena_wyj = 0.0;
    *czy_darmowy_wyj = 0;

    indeks = znajdz_bilet_w_puli(zlecenie->id_miejsca);
    if (indeks < 0) {
        return BLAD_BRAK_BILETOW;
    }

    id_miejsca = pula_biletow[indeks].id_miejsca;
    cena_nominalna = pula_biletow[indeks].cena_nominalna;

    blad = oblicz_cene_posrednika(pam, cena_nominalna, &mnoznik, &cena_koncowa);
    if (blad != BLAD_BRAK) {
        return blad;
    }

    blad = zablokuj_fotel(pam, id_miejsca);
    if (blad != BLAD_BRAK) {
        return blad;
    }

    if (pam->miejsca[id_miejsca].status != U_POSREDNIKA) {
        if (odblokuj_fotel(pam, id_miejsca) != BLAD_BRAK) {
            return BLAD_SYSTEMOWY;
        }
        return BLAD_MIEJSCE_NIEDOSTEPNE;
    }

    pam->miejsca[id_miejsca].status = SPRZEDANE;
    pam->miejsca[id_miejsca].wlasciciel_pid = zlecenie->nadawca_pid;

    blad = odblokuj_fotel(pam, id_miejsca);
    if (blad != BLAD_BRAK) {
        return blad;
    }

    pula_biletow[indeks].id_miejsca = -1;
    pula_biletow[indeks].cena_nominalna = 0.0;
    pula_biletow[indeks].aktywny = 0;
    if (liczba_w_puli > 0) {
        liczba_w_puli--;
    }

    oblicz_cene_posrednika(pam, 0.0, NULL, NULL);

    kod_blokady = pthread_mutex_lock(&pam->statystyki.blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(statystyki)");
        return BLAD_SYSTEMOWY;
    }

    if (cena_koncowa == 0.0) {
        pam->statystyki.rozdane_za_darmo++;
        *czy_darmowy_wyj = 1;
    } else {
        pam->statystyki.sprzedane_posrednik++;
        pam->statystyki.przychod_posrednik += cena_koncowa;
    }

    kod_blokady = pthread_mutex_unlock(&pam->statystyki.blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(statystyki)");
        return BLAD_SYSTEMOWY;
    }

    *id_miejsca_wyj = id_miejsca;
    *cena_wyj = cena_koncowa;
    return BLAD_BRAK;
}

static int aktualizuj_stan_po_odkupie(PamiecDzielona *pam)
{
    double mnoznik = MNOZNIK_CENY_POSREDNIK_WOLNE;
    int blad = oblicz_cene_posrednika(pam, 0.0, &mnoznik, NULL);
    int kod_blokady;

    if (blad != BLAD_BRAK) {
        return blad;
    }

    kod_blokady = pthread_mutex_lock(&pam->statystyki.blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(statystyki)");
        return BLAD_SYSTEMOWY;
    }

    pam->statystyki.odkupione_posrednik++;

    kod_blokady = pthread_mutex_unlock(&pam->statystyki.blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(statystyki)");
        return BLAD_SYSTEMOWY;
    }

    return BLAD_BRAK;
}

static void wyslij_odpowiedz_posrednik(int msqid, int semid, const KomunikatIPC *zlecenie, int status, int id_miejsca, double cena, const char *opis)
{
    KomunikatIPC odp;

    if (zlecenie->nadawca_pid <= 0) {
        return;
    }

    memset(&odp, 0, sizeof(odp));
    odp.typ = (long)zlecenie->nadawca_pid;
    odp.nadawca_pid = getpid();
    odp.typ_zlecenia = ZLECENIE_ODPOWIEDZ;
    odp.id_miejsca = id_miejsca;
    odp.id_lozy = -1;
    odp.cena = cena;
    odp.status_odpowiedzi = status;
    if (opis != NULL) {
        snprintf(odp.opis, sizeof(odp.opis), "%s", opis);
    }

    if (wyslij_komunikat(msqid, &odp, IPC_NOWAIT) != BLAD_BRAK) {
        zaloguj_posrednik(semid, "nie udalo sie wyslac odpowiedzi do PID %ld (status=%d)",
            (long)zlecenie->nadawca_pid, status);
    }
}

static int odkup_bilet_od_klienta(PamiecDzielona *pam, const KomunikatIPC *zlecenie, double *kwota_wyj, double *prowizja_wyj)
{
    double czas_do_koncertu;
    double cena_nominalna;
    double prowizja;
    double kwota_dla_klienta;
    int kod_blokady;
    int blad;
    int id_miejsca;

    if (pam == NULL || zlecenie == NULL || zlecenie->nadawca_pid <= 0
        || kwota_wyj == NULL || prowizja_wyj == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawne argumenty odkup_bilet_od_klienta");
    }

    *kwota_wyj = 0.0;
    *prowizja_wyj = 0.0;
    id_miejsca = zlecenie->id_miejsca;

    kod_blokady = pthread_mutex_lock(&pam->blokada_stanu);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(blokada_stanu)");
        return BLAD_SYSTEMOWY;
    }
    czas_do_koncertu = pam->czas_do_koncertu_s;
    kod_blokady = pthread_mutex_unlock(&pam->blokada_stanu);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(blokada_stanu)");
        return BLAD_SYSTEMOWY;
    }

    if (czas_do_koncertu >= PROG_ZWROTU_KASA_GODZINY * SEKUND_W_GODZINIE) {
        return BLAD_KASA_ZAMKNIETA;
    }

    blad = zablokuj_fotel(pam, id_miejsca);
    if (blad != BLAD_BRAK) {
        return blad;
    }

    if (pam->miejsca[id_miejsca].status != SPRZEDANE
        || pam->miejsca[id_miejsca].wlasciciel_pid != zlecenie->nadawca_pid) {
        if (odblokuj_fotel(pam, id_miejsca) != BLAD_BRAK) {
            return BLAD_SYSTEMOWY;
        }
        return BLAD_MIEJSCE_NIEDOSTEPNE;
    }

    cena_nominalna = pam->miejsca[id_miejsca].cena_nominalna;
    prowizja = zaokraglij_do_groszy(cena_nominalna * PROWIZJA_ODSPRZEDAZY_POSREDNIK);
    kwota_dla_klienta = zaokraglij_do_groszy(cena_nominalna - prowizja);

    blad = dodaj_bilet_do_puli(id_miejsca, cena_nominalna);
    if (blad != BLAD_BRAK) {
        if (odblokuj_fotel(pam, id_miejsca) != BLAD_BRAK) {
            return BLAD_SYSTEMOWY;
        }
        return blad;
    }

    pam->miejsca[id_miejsca].status = U_POSREDNIKA;
    pam->miejsca[id_miejsca].wlasciciel_pid = getpid();

    blad = odblokuj_fotel(pam, id_miejsca);
    if (blad != BLAD_BRAK) {
        return blad;
    }

    blad = aktualizuj_stan_po_odkupie(pam);
    if (blad != BLAD_BRAK) {
        return blad;
    }

    *kwota_wyj = kwota_dla_klienta;
    *prowizja_wyj = prowizja;
    return BLAD_BRAK;
}

static void obsluz_zlecenie_posrednik(PamiecDzielona *pam, int msqid, int semid, const KomunikatIPC *komunikat)
{
    double kwota = 0.0;
    double prowizja = 0.0;
    double mnoznik = 0.0;
    int id_miejsca = -1;
    int czy_darmowy = 0;
    int status;

    switch (komunikat->typ_zlecenia) {
    case ZLECENIE_ODSPRZEDAZ_POSREDNIK:
        status = odkup_bilet_od_klienta(pam, komunikat, &kwota, &prowizja);
        if (status == BLAD_BRAK) {
            zaloguj_posrednik(semid, "odkupiono bilet fotel id=%d od PID %ld (wyplacono=%.2f, prowizja=%.2f, pula=%d)",
                komunikat->id_miejsca, (long)komunikat->nadawca_pid, kwota, prowizja, liczba_w_puli);
            wyslij_odpowiedz_posrednik(msqid, semid, komunikat, status, komunikat->id_miejsca, kwota, "ODKUPIONO");
        } else if (status == BLAD_KASA_ZAMKNIETA) {
            zaloguj_posrednik(semid, "odrzucono odkup fotela id=%d od PID %ld: powyzej 24h, zwroc bilet w kasie",
                komunikat->id_miejsca, (long)komunikat->nadawca_pid);
            wyslij_odpowiedz_posrednik(msqid, semid, komunikat, status, komunikat->id_miejsca, 0.0,
                "ODKUP_ODRZUCONY: powyzej 24h, zwroc bilet w kasie");
        } else {
            zaloguj_posrednik(semid, "odrzucono odkup fotela id=%d od PID %ld (kod=%d)",
                komunikat->id_miejsca, (long)komunikat->nadawca_pid, status);
            wyslij_odpowiedz_posrednik(msqid, semid, komunikat, status, komunikat->id_miejsca, 0.0, "ODKUP_ODRZUCONY");
        }
        break;
    case ZLECENIE_ZAKUP_POSREDNIK:
        status = sprzedaj_bilet_posrednika(pam, komunikat, &id_miejsca, &kwota, &czy_darmowy);
        if (status == BLAD_BRAK) {
            if (czy_darmowy) {
                zaloguj_posrednik(semid, "rozdano za darmo bilet fotel id=%d klientowi PID %ld (cena=0.00, pula=%d)",
                    id_miejsca, (long)komunikat->nadawca_pid, liczba_w_puli);
                wyslij_odpowiedz_posrednik(msqid, semid, komunikat, status, id_miejsca, 0.0, "ROZDANO_ZA_DARMO");
            } else {
                zaloguj_posrednik(semid, "odsprzedano bilet fotel id=%d klientowi PID %ld (cena=%.2f, pula=%d)",
                    id_miejsca, (long)komunikat->nadawca_pid, kwota, liczba_w_puli);
                wyslij_odpowiedz_posrednik(msqid, semid, komunikat, status, id_miejsca, kwota, "SPRZEDANO_POSREDNIK");
            }
        } else if (status == BLAD_BRAK_BILETOW) {
            zaloguj_posrednik(semid, "brak biletow w puli dla klienta PID %ld", (long)komunikat->nadawca_pid);
            wyslij_odpowiedz_posrednik(msqid, semid, komunikat, status, -1, 0.0, "BRAK_BILETOW");
        } else {
            zaloguj_posrednik(semid, "odmowa sprzedazy biletu dla PID %ld (kod=%d)", (long)komunikat->nadawca_pid, status);
            wyslij_odpowiedz_posrednik(msqid, semid, komunikat, status, komunikat->id_miejsca, 0.0, "SPRZEDAZ_ODRZUCONA");
        }
        break;
    case ZLECENIE_GONG:
        status = oblicz_cene_posrednika(pam, 0.0, &mnoznik, NULL);
        if (status == BLAD_BRAK) {
            zaloguj_posrednik(semid, "zaktualizowano wycene po gongu (pula=%d, mnoznik=%.4f)", liczba_w_puli, mnoznik);
        }
        break;
    default:
        zaloguj_posrednik(semid, "nieobslugiwane zlecenie typ=%d od PID %ld",
            (int)komunikat->typ_zlecenia, (long)komunikat->nadawca_pid);
        wyslij_odpowiedz_posrednik(msqid, semid, komunikat, BLAD_NIEPRAWIDLOWY_ARGUMENT, komunikat->id_miejsca, 0.0, "NIEOBSLUGIWANE_ZLECENIE");
        break;
    }
}

int main(int argc, char *argv[])
{
    int shmid = -1;
    int msqid = -1;
    int semid = -1;
    int fd_gotowosci = -1;
    const char *sciezka_logu = NULL;
    PamiecDzielona *pam = NULL;
    KomunikatIPC komunikat;
    int log_otwarty = 0;
    int kod_wyjscia = KOD_WYJSCIA_SUKCES;

    if (skonfiguruj_sygnaly_posrednika() != BLAD_BRAK) {
        return KOD_WYJSCIA_BLAD_SYGNALU;
    }

    if (argc < 5 || argc > 6) {
        zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "uzycie: posrednik <shmid> <msqid> <semid> <fd_gotowosci> [sciezka_logu]");
        return KOD_WYJSCIA_BLAD_ARGUMENTOW;
    }

    if (parsuj_parametr_int(argv[1], 0, &shmid, "shmid") != BLAD_BRAK
        || parsuj_parametr_int(argv[2], 0, &msqid, "msqid") != BLAD_BRAK
        || parsuj_parametr_int(argv[3], 0, &semid, "semid") != BLAD_BRAK
        || parsuj_parametr_int(argv[4], -1, &fd_gotowosci, "fd_gotowosci") != BLAD_BRAK) {
        return KOD_WYJSCIA_BLAD_ARGUMENTOW;
    }

    pam = (PamiecDzielona *)dolacz_pamiec_dzielona(shmid, 0);
    if (pam == NULL) {
        kod_wyjscia = KOD_WYJSCIA_BLAD_IPC;
        goto sprzatanie;
    }

    if (argc == 6 && argv[5][0] != '\0') {
        sciezka_logu = argv[5];
    } else if (pam->konfiguracja.sciezka_logu[0] != '\0') {
        sciezka_logu = pam->konfiguracja.sciezka_logu;
    } else {
        sciezka_logu = DOMYSLNA_SCIEZKA_LOGU;
    }

    if (otworz_plik_logow(sciezka_logu) != BLAD_BRAK) {
        kod_wyjscia = KOD_WYJSCIA_BLAD_IO;
        goto sprzatanie;
    }
    log_otwarty = 1;

    zaloguj_posrednik(semid, "proces uruchomiony (shmid=%d, msqid=%d, semid=%d)", shmid, msqid, semid);

    {
        double mnoznik_startowy = MNOZNIK_CENY_POSREDNIK_WOLNE;
        if (oblicz_cene_posrednika(pam, 0.0, &mnoznik_startowy, NULL) == BLAD_BRAK) {
            zaloguj_posrednik(semid, "poczatkowy mnoznik ceny=%.2f", mnoznik_startowy);
        }
    }

    if (fd_gotowosci >= 0) {
        if (zglos_gotowosc_procesu(fd_gotowosci, getpid()) != BLAD_BRAK) {
            kod_wyjscia = KOD_WYJSCIA_BLAD_IPC;
            goto sprzatanie;
        }
        if (zamknij_deskryptor_kanalu(fd_gotowosci) != BLAD_BRAK) {
            fd_gotowosci = -1;
            kod_wyjscia = KOD_WYJSCIA_BLAD_IO;
            goto sprzatanie;
        }
        fd_gotowosci = -1;
    }

    while (!zakoncz_prace) {
        int wynik_odbioru;

        memset(&komunikat, 0, sizeof(komunikat));
        wynik_odbioru = odbierz_komunikat(msqid, &komunikat, MTYPE_POSREDNIK, 0);
        if (wynik_odbioru != BLAD_BRAK) {
            int kod_errno = errno;

            if (kod_errno == EINTR && zakoncz_prace) {
                break;
            }
            if (kod_errno == EINTR) {
                continue;
            }
            if (kod_errno == EIDRM) {
                zaloguj_posrednik(semid, "kolejka komunikatow usunieta - koncze prace");
                break;
            }
            kod_wyjscia = KOD_WYJSCIA_BLAD_IPC;
            break;
        }

        if (komunikat.typ_zlecenia == ZLECENIE_ZAMKNIJ) {
            zaloguj_posrednik(semid, "otrzymano ZLECENIE_ZAMKNIJ od PID %ld", (long)komunikat.nadawca_pid);
            break;
        }

        obsluz_zlecenie_posrednik(pam, msqid, semid, &komunikat);
    }

sprzatanie:
    if (fd_gotowosci >= 0) {
        if (zamknij_deskryptor_kanalu(fd_gotowosci) != BLAD_BRAK && kod_wyjscia == KOD_WYJSCIA_SUKCES) {
            kod_wyjscia = KOD_WYJSCIA_BLAD_IO;
        }
    }
    if (log_otwarty) {
        zaloguj_posrednik(semid, "zakonczenie pracy (kod=%d, pula=%d)", kod_wyjscia, liczba_w_puli);
        if (zamknij_plik_logow() != BLAD_BRAK && kod_wyjscia == KOD_WYJSCIA_SUKCES) {
            kod_wyjscia = KOD_WYJSCIA_BLAD_IO;
        }
    }
    if (pam != NULL) {
        if (odlacz_pamiec_dzielona(pam) != BLAD_BRAK && kod_wyjscia == KOD_WYJSCIA_SUKCES) {
            kod_wyjscia = KOD_WYJSCIA_BLAD_IPC;
        }
    }

    return kod_wyjscia;
}
