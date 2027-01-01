#include "bledy.h"
#include "ipc_pomocnicze.h"
#include "komunikaty.h"
#include "logowanie.h"
#include "sala.h"
#include "stale.h"
#include "struktury_ipc.h"

#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define INDEKS_SEM_LOGU 0

static volatile sig_atomic_t zakoncz_prace = 0;
static volatile sig_atomic_t sprzedaz_zatrzymana = 0;

static void obsluz_sygnal_zakonczenia(int sygnal)
{
    (void)sygnal;
    zakoncz_prace = 1;
}

static void obsluz_sygnal_stop_sprzedazy(int sig)
{
    (void)sig;
    sprzedaz_zatrzymana = 1;
}

static int skonfiguruj_sygnaly_kasy(void)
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

    memset(&akcja, 0, sizeof(akcja));
    akcja.sa_handler = obsluz_sygnal_stop_sprzedazy;
    if (sigemptyset(&akcja.sa_mask) == -1) {
        zglos_blad_systemowy("sigemptyset(SIGUSR1)");
        return BLAD_SYSTEMOWY;
    }
    akcja.sa_flags = 0;

    if (sigaction(SIGUSR1, &akcja, NULL) == -1) {
        zglos_blad_systemowy("sigaction(SIGUSR1)");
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

static void zaloguj_kasa(int semid, const char *format, ...)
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

    zapisz_log("KASA", "%s", bufor);

    if (zablokowany) {
        operuj_semaforem(semid, INDEKS_SEM_LOGU, 1, 0);
    }
}

static int aktualizuj_statystyki_sprzedazy(PamiecDzielona *pam, int liczba_biletow, double kwota)
{
    int kod_blokady = pthread_mutex_lock(&pam->statystyki.blokada);

    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(statystyki)");
        return BLAD_SYSTEMOWY;
    }

    pam->statystyki.sprzedane += liczba_biletow;
    pam->statystyki.przychod_kasa += kwota;

    kod_blokady = pthread_mutex_unlock(&pam->statystyki.blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(statystyki)");
        return BLAD_SYSTEMOWY;
    }

    return BLAD_BRAK;
}

static void wyslij_odpowiedz_kasa(int msqid, int semid, const KomunikatIPC *zlecenie, int status, int id_miejsca, int id_lozy, double cena, const char *opis)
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
    odp.id_lozy = id_lozy;
    odp.cena = cena;
    odp.status_odpowiedzi = status;
    if (opis != NULL) {
        snprintf(odp.opis, sizeof(odp.opis), "%s", opis);
    }

    if (wyslij_komunikat(msqid, &odp, IPC_NOWAIT) != BLAD_BRAK) {
        zaloguj_kasa(semid, "nie udalo sie wyslac odpowiedzi do PID %ld (status=%d)",
            (long)zlecenie->nadawca_pid, status);
    }
}

static int sprzedaj_bilet_w_kasie(PamiecDzielona *pam, const KomunikatIPC *zlecenie, int *id_miejsca_wyj, int *id_lozy_wyj, double *cena_wyj)
{
    int blad;
    double cena = 0.0;

    if (pam == NULL || zlecenie == NULL || zlecenie->nadawca_pid <= 0
        || id_miejsca_wyj == NULL || id_lozy_wyj == NULL || cena_wyj == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawne argumenty sprzedaj_bilet_w_kasie");
    }

    *id_miejsca_wyj = -1;
    *id_lozy_wyj = -1;
    *cena_wyj = 0.0;

    if (zlecenie->id_miejsca < 0 && zlecenie->id_lozy >= 0) {
        int id_lozy = zlecenie->id_lozy;
        int pierwszy;
        int liczba;
        int zablokowane = 0;
        int i;
        int wynik = BLAD_BRAK;

        blad = sprobuj_zablokowac_loze(pam, id_lozy);
        if (blad != BLAD_BRAK) {
            return blad;
        }

        pierwszy = pam->loze[id_lozy].id_pierwszego_miejsca;
        liczba = pam->loze[id_lozy].liczba_miejsc;
        if (pierwszy < 0 || liczba <= 0 || pierwszy > pam->liczba_miejsc || liczba > pam->liczba_miejsc - pierwszy) {
            wynik = zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawny zakres miejsc w lozy");
            goto odblokuj_loze_koniec;
        }

        for (i = 0; i < liczba; i++) {
            blad = sprobuj_zablokowac_fotel(pam, pierwszy + i);
            if (blad != BLAD_BRAK) {
                wynik = blad;
                goto odblokuj_loze_koniec;
            }
            zablokowane++;
        }

        for (i = 0; i < liczba; i++) {
            if (pam->miejsca[pierwszy + i].status != WOLNE) {
                wynik = BLAD_MIEJSCE_NIEDOSTEPNE;
                goto odblokuj_loze_koniec;
            }
        }

        for (i = 0; i < liczba; i++) {
            pam->miejsca[pierwszy + i].status = SPRZEDANE;
            pam->miejsca[pierwszy + i].wlasciciel_pid = zlecenie->nadawca_pid;
            cena += pam->miejsca[pierwszy + i].cena_nominalna;
        }

odblokuj_loze_koniec:
        for (i = zablokowane - 1; i >= 0; i--) {
            if (odblokuj_fotel(pam, pierwszy + i) != BLAD_BRAK && wynik == BLAD_BRAK) {
                wynik = BLAD_SYSTEMOWY;
            }
        }
        if (odblokuj_loze(pam, id_lozy) != BLAD_BRAK && wynik == BLAD_BRAK) {
            wynik = BLAD_SYSTEMOWY;
        }
        if (wynik != BLAD_BRAK) {
            return wynik;
        }

        blad = aktualizuj_statystyki_sprzedazy(pam, liczba, cena);
        if (blad != BLAD_BRAK) {
            return blad;
        }

        *id_lozy_wyj = id_lozy;
        *cena_wyj = cena;
        return BLAD_BRAK;
    }

    if (zlecenie->id_miejsca >= 0) {
        int id_miejsca = zlecenie->id_miejsca;

        blad = sprobuj_zablokowac_fotel(pam, id_miejsca);
        if (blad != BLAD_BRAK) {
            return blad;
        }

        if (pam->miejsca[id_miejsca].status != WOLNE) {
            if (odblokuj_fotel(pam, id_miejsca) != BLAD_BRAK) {
                return BLAD_SYSTEMOWY;
            }
            return BLAD_MIEJSCE_NIEDOSTEPNE;
        }

        pam->miejsca[id_miejsca].status = SPRZEDANE;
        pam->miejsca[id_miejsca].wlasciciel_pid = zlecenie->nadawca_pid;
        cena = pam->miejsca[id_miejsca].cena_nominalna;

        blad = odblokuj_fotel(pam, id_miejsca);
        if (blad != BLAD_BRAK) {
            return blad;
        }

        blad = aktualizuj_statystyki_sprzedazy(pam, 1, cena);
        if (blad != BLAD_BRAK) {
            return blad;
        }

        *id_miejsca_wyj = id_miejsca;
        *cena_wyj = cena;
        return BLAD_BRAK;
    }

    for (int i = 0; i < pam->liczba_miejsc; i++) {
        blad = sprobuj_zablokowac_fotel(pam, i);
        if (blad == BLAD_MIEJSCE_NIEDOSTEPNE) {
            continue;
        }
        if (blad != BLAD_BRAK) {
            return blad;
        }

        if (pam->miejsca[i].status == WOLNE) {
            int wybrane_id = pam->miejsca[i].id;

            pam->miejsca[i].status = SPRZEDANE;
            pam->miejsca[i].wlasciciel_pid = zlecenie->nadawca_pid;
            cena = pam->miejsca[i].cena_nominalna;

            blad = odblokuj_fotel(pam, i);
            if (blad != BLAD_BRAK) {
                return blad;
            }

            blad = aktualizuj_statystyki_sprzedazy(pam, 1, cena);
            if (blad != BLAD_BRAK) {
                return blad;
            }

            *id_miejsca_wyj = wybrane_id;
            *cena_wyj = cena;
            return BLAD_BRAK;
        }

        if (odblokuj_fotel(pam, i) != BLAD_BRAK) {
            return BLAD_SYSTEMOWY;
        }
    }

    return BLAD_BRAK_BILETOW;
}

static int aktualizuj_statystyki_zwrotu(PamiecDzielona *pam, double kwota_zwrotu)
{
    int kod_blokady = pthread_mutex_lock(&pam->statystyki.blokada);

    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(statystyki)");
        return BLAD_SYSTEMOWY;
    }

    pam->statystyki.zwrocone_kasa++;
    pam->statystyki.przychod_kasa -= kwota_zwrotu;

    kod_blokady = pthread_mutex_unlock(&pam->statystyki.blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(statystyki)");
        return BLAD_SYSTEMOWY;
    }

    return BLAD_BRAK;
}

static int obsluz_zwrot_do_kasy(PamiecDzielona *pam, const KomunikatIPC *zlecenie, double *kwota_zwrotu_wyj, double *prowizja_wyj)
{
    double czas_do_koncertu;
    double cena_nominalna;
    double prowizja;
    double kwota_zwrotu;
    int kod_blokady;
    int blad;
    int id_miejsca;

    if (pam == NULL || zlecenie == NULL || zlecenie->nadawca_pid <= 0
        || kwota_zwrotu_wyj == NULL || prowizja_wyj == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawne argumenty obsluz_zwrot_do_kasy");
    }

    *kwota_zwrotu_wyj = 0.0;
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

    if (czas_do_koncertu < PROG_ZWROTU_KASA_GODZINY * SEKUND_W_GODZINIE) {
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
    prowizja = cena_nominalna * PROWIZJA_ZWROTU_KASA;
    kwota_zwrotu = cena_nominalna - prowizja;

    pam->miejsca[id_miejsca].status = WOLNE;
    pam->miejsca[id_miejsca].wlasciciel_pid = 0;

    blad = odblokuj_fotel(pam, id_miejsca);
    if (blad != BLAD_BRAK) {
        return blad;
    }

    blad = aktualizuj_statystyki_zwrotu(pam, kwota_zwrotu);
    if (blad != BLAD_BRAK) {
        return blad;
    }

    *kwota_zwrotu_wyj = kwota_zwrotu;
    *prowizja_wyj = prowizja;
    return BLAD_BRAK;
}

static int odczytaj_stan_kasy(PamiecDzielona *pam, int *zamknieta_wyj, int *ewakuacja_wyj)
{
    int kod_blokady = pthread_mutex_lock(&pam->blokada_stanu);

    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(blokada_stanu)");
        return BLAD_SYSTEMOWY;
    }

    if (zamknieta_wyj != NULL) {
        *zamknieta_wyj = pam->kasa_zamknieta;
    }
    if (ewakuacja_wyj != NULL) {
        *ewakuacja_wyj = pam->ewakuacja;
    }

    kod_blokady = pthread_mutex_unlock(&pam->blokada_stanu);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(blokada_stanu)");
        return BLAD_SYSTEMOWY;
    }

    return BLAD_BRAK;
}

static void ustaw_kase_zamknieta(PamiecDzielona *pam)
{
    int kod_blokady = pthread_mutex_lock(&pam->blokada_stanu);

    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(blokada_stanu)");
        return;
    }

    pam->kasa_zamknieta = 1;

    kod_blokady = pthread_mutex_unlock(&pam->blokada_stanu);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(blokada_stanu)");
    }
}

static void obsluz_zlecenie_kasa(PamiecDzielona *pam, int msqid, int semid, const KomunikatIPC *komunikat)
{
    int id_miejsca = -1;
    int id_lozy = -1;
    int kasa_zamknieta = 0;
    double cena = 0.0;
    double prowizja = 0.0;
    int status;

    switch (komunikat->typ_zlecenia) {
    case ZLECENIE_ZAKUP_KASA:
        if (odczytaj_stan_kasy(pam, &kasa_zamknieta, NULL) != BLAD_BRAK) {
            wyslij_odpowiedz_kasa(msqid, semid, komunikat, BLAD_SYSTEMOWY, komunikat->id_miejsca, komunikat->id_lozy, 0.0, "BLAD_SYSTEMOWY");
            break;
        }
        if (sprzedaz_zatrzymana || kasa_zamknieta) {
            zaloguj_kasa(semid, "odrzucono zakup dla klienta PID %ld: sprzedaz zatrzymana (Sygnal 1)",
                (long)komunikat->nadawca_pid);
            wyslij_odpowiedz_kasa(msqid, semid, komunikat, BLAD_KASA_ZAMKNIETA, komunikat->id_miejsca, komunikat->id_lozy, 0.0, "KASA_ZAMKNIETA");
            break;
        }
        status = sprzedaj_bilet_w_kasie(pam, komunikat, &id_miejsca, &id_lozy, &cena);
        if (status == BLAD_BRAK) {
            if (id_lozy >= 0) {
                zaloguj_kasa(semid, "sprzedano loze id=%d klientowi PID %ld (cena=%.2f)",
                    id_lozy, (long)komunikat->nadawca_pid, cena);
            } else {
                zaloguj_kasa(semid, "sprzedano fotel id=%d klientowi PID %ld (cena=%.2f)",
                    id_miejsca, (long)komunikat->nadawca_pid, cena);
            }
            wyslij_odpowiedz_kasa(msqid, semid, komunikat, status, id_miejsca, id_lozy, cena, "SPRZEDANO");
        } else if (status == BLAD_BRAK_BILETOW) {
            zaloguj_kasa(semid, "brak wolnych miejsc dla klienta PID %ld", (long)komunikat->nadawca_pid);
            wyslij_odpowiedz_kasa(msqid, semid, komunikat, status, -1, -1, 0.0, "BRAK_MIEJSC");
        } else {
            zaloguj_kasa(semid, "odmowa sprzedazy dla klienta PID %ld (kod=%d)", (long)komunikat->nadawca_pid, status);
            wyslij_odpowiedz_kasa(msqid, semid, komunikat, status, komunikat->id_miejsca, komunikat->id_lozy, 0.0, "MIEJSCE_NIEDOSTEPNE");
        }
        break;
    case ZLECENIE_ZWROT_KASA:
        status = obsluz_zwrot_do_kasy(pam, komunikat, &cena, &prowizja);
        if (status == BLAD_BRAK) {
            zaloguj_kasa(semid, "zwrot fotela id=%d przez PID %ld (zwrocono=%.2f, prowizja=%.2f)",
                komunikat->id_miejsca, (long)komunikat->nadawca_pid, cena, prowizja);
            wyslij_odpowiedz_kasa(msqid, semid, komunikat, status, komunikat->id_miejsca, -1, cena, "ZWROT_ZAAKCEPTOWANY");
        } else if (status == BLAD_KASA_ZAMKNIETA) {
            zaloguj_kasa(semid, "odrzucono zwrot fotela id=%d dla PID %ld: ponizej 24h, odsprzedaj bilet posrednikowi",
                komunikat->id_miejsca, (long)komunikat->nadawca_pid);
            wyslij_odpowiedz_kasa(msqid, semid, komunikat, status, komunikat->id_miejsca, -1, 0.0,
                "ZWROT_ODRZUCONY: ponizej 24h, odsprzedaj bilet posrednikowi");
        } else {
            zaloguj_kasa(semid, "odrzucono zwrot fotela id=%d dla PID %ld (kod=%d)",
                komunikat->id_miejsca, (long)komunikat->nadawca_pid, status);
            wyslij_odpowiedz_kasa(msqid, semid, komunikat, status, komunikat->id_miejsca, -1, 0.0, "ZWROT_ODRZUCONY");
        }
        break;
    default:
        zaloguj_kasa(semid, "nieobslugiwane zlecenie typ=%d od PID %ld",
            (int)komunikat->typ_zlecenia, (long)komunikat->nadawca_pid);
        wyslij_odpowiedz_kasa(msqid, semid, komunikat, BLAD_NIEPRAWIDLOWY_ARGUMENT, komunikat->id_miejsca, komunikat->id_lozy, 0.0, "NIEOBSLUGIWANE_ZLECENIE");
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
    int zalogowano_stop = 0;
    int kod_wyjscia = KOD_WYJSCIA_SUKCES;

    if (skonfiguruj_sygnaly_kasy() != BLAD_BRAK) {
        return KOD_WYJSCIA_BLAD_SYGNALU;
    }

    if (argc < 5 || argc > 6) {
        zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "uzycie: kasa <shmid> <msqid> <semid> <fd_gotowosci> [sciezka_logu]");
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

    zaloguj_kasa(semid, "proces uruchomiony (shmid=%d, msqid=%d, semid=%d)", shmid, msqid, semid);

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
        int ewakuacja = 0;

        if (sprzedaz_zatrzymana && !zalogowano_stop) {
            ustaw_kase_zamknieta(pam);
            zaloguj_kasa(semid, "otrzymano SIGUSR1 (Sygnal 1 Dyrektora) - wstrzymano sprzedaz biletow");
            zalogowano_stop = 1;
        }

        if (odczytaj_stan_kasy(pam, NULL, &ewakuacja) == BLAD_BRAK && ewakuacja) {
            zaloguj_kasa(semid, "wykryto ewakuacje - kasa konczy prace");
            break;
        }

        memset(&komunikat, 0, sizeof(komunikat));
        wynik_odbioru = odbierz_komunikat(msqid, &komunikat, MTYPE_KASA, 0);
        if (wynik_odbioru != BLAD_BRAK) {
            int kod_errno = errno;

            if (kod_errno == EINTR && zakoncz_prace) {
                break;
            }
            if (kod_errno == EINTR) {
                if (sprzedaz_zatrzymana && !zalogowano_stop) {
                    ustaw_kase_zamknieta(pam);
                    zaloguj_kasa(semid, "otrzymano SIGUSR1 (Sygnal 1 Dyrektora) - wstrzymano sprzedaz biletow");
                    zalogowano_stop = 1;
                }
                continue;
            }
            if (kod_errno == EIDRM) {
                zaloguj_kasa(semid, "kolejka komunikatow usunieta - koncze prace");
                break;
            }
            kod_wyjscia = KOD_WYJSCIA_BLAD_IPC;
            break;
        }

        if (odczytaj_stan_kasy(pam, NULL, &ewakuacja) == BLAD_BRAK && ewakuacja) {
            zaloguj_kasa(semid, "wykryto ewakuacje - kasa konczy prace");
            break;
        }

        if (komunikat.typ_zlecenia == ZLECENIE_ZAMKNIJ) {
            zaloguj_kasa(semid, "otrzymano ZLECENIE_ZAMKNIJ od PID %ld", (long)komunikat.nadawca_pid);
            break;
        }

        obsluz_zlecenie_kasa(pam, msqid, semid, &komunikat);
    }

sprzatanie:
    if (fd_gotowosci >= 0) {
        if (zamknij_deskryptor_kanalu(fd_gotowosci) != BLAD_BRAK && kod_wyjscia == KOD_WYJSCIA_SUKCES) {
            kod_wyjscia = KOD_WYJSCIA_BLAD_IO;
        }
    }
    if (log_otwarty) {
        zaloguj_kasa(semid, "zakonczenie pracy (kod=%d)", kod_wyjscia);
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
