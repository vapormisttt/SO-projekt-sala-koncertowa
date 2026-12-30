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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static volatile sig_atomic_t zakoncz_prace = 0;

static void obsluz_sygnal_zakonczenia(int sygnal)
{
    (void)sygnal;
    zakoncz_prace = 1;
}

static int skonfiguruj_sygnaly_rezerwacji(void)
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

static int zarezerwuj_tymczasowo_fotel(PamiecDzielona *pam, int id_miejsca, pid_t pid_klienta, double *cena_wyj)
{
    int blad;

    if (pam == NULL || pid_klienta <= 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawna pamiec lub PID klienta przy rezerwacji fotela");
    }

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

    pam->miejsca[id_miejsca].status = TYMCZASOWO_ZAREZERWOWANE;
    pam->miejsca[id_miejsca].wlasciciel_pid = pid_klienta;
    if (cena_wyj != NULL) {
        *cena_wyj = pam->miejsca[id_miejsca].cena_nominalna;
    }

    return odblokuj_fotel(pam, id_miejsca);
}

static int zarezerwuj_tymczasowo_loze(PamiecDzielona *pam, int id_lozy, pid_t pid_klienta, double *cena_wyj)
{
    int pierwszy;
    int liczba;
    int zablokowane = 0;
    int i;
    int blad;
    int wynik = BLAD_BRAK;
    double suma_ceny = 0.0;

    if (pam == NULL || pid_klienta <= 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawna pamiec lub PID klienta przy rezerwacji lozy");
    }

    blad = sprobuj_zablokowac_loze(pam, id_lozy);
    if (blad != BLAD_BRAK) {
        return blad;
    }

    pierwszy = pam->loze[id_lozy].id_pierwszego_miejsca;
    liczba = pam->loze[id_lozy].liczba_miejsc;

    if (pierwszy < 0 || liczba <= 0 || pierwszy > pam->liczba_miejsc || liczba > pam->liczba_miejsc - pierwszy) {
        wynik = zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawny zakres miejsc w lozy");
        goto odblokuj;
    }

    for (i = 0; i < liczba; i++) {
        blad = sprobuj_zablokowac_fotel(pam, pierwszy + i);
        if (blad != BLAD_BRAK) {
            wynik = blad;
            goto odblokuj;
        }
        zablokowane++;
    }

    for (i = 0; i < liczba; i++) {
        if (pam->miejsca[pierwszy + i].status != WOLNE) {
            wynik = BLAD_MIEJSCE_NIEDOSTEPNE;
            goto odblokuj;
        }
    }

    for (i = 0; i < liczba; i++) {
        pam->miejsca[pierwszy + i].status = TYMCZASOWO_ZAREZERWOWANE;
        pam->miejsca[pierwszy + i].wlasciciel_pid = pid_klienta;
        suma_ceny += pam->miejsca[pierwszy + i].cena_nominalna;
    }

    if (cena_wyj != NULL) {
        *cena_wyj = suma_ceny;
    }

odblokuj:
    for (i = zablokowane - 1; i >= 0; i--) {
        if (odblokuj_fotel(pam, pierwszy + i) != BLAD_BRAK && wynik == BLAD_BRAK) {
            wynik = BLAD_SYSTEMOWY;
        }
    }
    if (odblokuj_loze(pam, id_lozy) != BLAD_BRAK && wynik == BLAD_BRAK) {
        wynik = BLAD_SYSTEMOWY;
    }

    return wynik;
}

static int oplac_rezerwacje(PamiecDzielona *pam, int id_miejsca, pid_t pid_klienta, double *cena_wyj)
{
    int blad;
    int kod_blokady;
    double cena;

    if (pam == NULL || pid_klienta <= 0) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawna pamiec lub PID klienta przy oplacie");
    }

    blad = zablokuj_fotel(pam, id_miejsca);
    if (blad != BLAD_BRAK) {
        return blad;
    }

    if (pam->miejsca[id_miejsca].status == WOLNE) {
        if (odblokuj_fotel(pam, id_miejsca) != BLAD_BRAK) {
            return BLAD_SYSTEMOWY;
        }
        return BLAD_REZERWACJA_WYGASLA;
    }

    if (pam->miejsca[id_miejsca].status != TYMCZASOWO_ZAREZERWOWANE
        || pam->miejsca[id_miejsca].wlasciciel_pid != pid_klienta) {
        if (odblokuj_fotel(pam, id_miejsca) != BLAD_BRAK) {
            return BLAD_SYSTEMOWY;
        }
        return BLAD_MIEJSCE_NIEDOSTEPNE;
    }

    pam->miejsca[id_miejsca].status = SPRZEDANE;
    cena = pam->miejsca[id_miejsca].cena_nominalna;

    blad = odblokuj_fotel(pam, id_miejsca);
    if (blad != BLAD_BRAK) {
        return blad;
    }

    kod_blokady = pthread_mutex_lock(&pam->statystyki.blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(statystyki)");
        return BLAD_SYSTEMOWY;
    }

    pam->statystyki.sprzedane++;
    pam->statystyki.przychod_kasa += cena;

    kod_blokady = pthread_mutex_unlock(&pam->statystyki.blokada);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(statystyki)");
        return BLAD_SYSTEMOWY;
    }

    if (cena_wyj != NULL) {
        *cena_wyj = cena;
    }

    return BLAD_BRAK;
}

static void wyslij_odpowiedz(int msqid, const KomunikatIPC *zlecenie, int status, double cena, const char *opis)
{
    KomunikatIPC odp;

    if (zlecenie->nadawca_pid <= 0) {
        return;
    }

    memset(&odp, 0, sizeof(odp));
    odp.typ = (long)zlecenie->nadawca_pid;
    odp.nadawca_pid = getpid();
    odp.typ_zlecenia = ZLECENIE_ODPOWIEDZ;
    odp.id_miejsca = zlecenie->id_miejsca;
    odp.id_lozy = zlecenie->id_lozy;
    odp.cena = cena;
    odp.status_odpowiedzi = status;
    if (opis != NULL) {
        snprintf(odp.opis, sizeof(odp.opis), "%s", opis);
    }

    if (wyslij_komunikat(msqid, &odp, IPC_NOWAIT) != BLAD_BRAK) {
        zapisz_log("REZERWACJA", "nie udalo sie wyslac odpowiedzi do PID %ld (status=%d)",
            (long)zlecenie->nadawca_pid, status);
    }
}

static void obsluz_zlecenie(PamiecDzielona *pam, int msqid, const KomunikatIPC *komunikat)
{
    double cena = 0.0;
    int status;

    switch (komunikat->typ_zlecenia) {
    case ZLECENIE_REZERWACJA:
        if (komunikat->id_miejsca >= 0) {
            status = zarezerwuj_tymczasowo_fotel(pam, komunikat->id_miejsca, komunikat->nadawca_pid, &cena);
            if (status == BLAD_BRAK) {
                zapisz_log("REZERWACJA", "tymczasowo zarezerwowano fotel id=%d dla PID %ld (cena=%.2f)",
                    komunikat->id_miejsca, (long)komunikat->nadawca_pid, cena);
                wyslij_odpowiedz(msqid, komunikat, status, cena, "fotel zarezerwowany");
            } else {
                zapisz_log("REZERWACJA", "odmowa rezerwacji fotela id=%d dla PID %ld (kod=%d)",
                    komunikat->id_miejsca, (long)komunikat->nadawca_pid, status);
                wyslij_odpowiedz(msqid, komunikat, status, 0.0, "fotel niedostepny");
            }
        } else if (komunikat->id_lozy >= 0) {
            status = zarezerwuj_tymczasowo_loze(pam, komunikat->id_lozy, komunikat->nadawca_pid, &cena);
            if (status == BLAD_BRAK) {
                zapisz_log("REZERWACJA", "tymczasowo zarezerwowano loze id=%d dla PID %ld (cena=%.2f)",
                    komunikat->id_lozy, (long)komunikat->nadawca_pid, cena);
                wyslij_odpowiedz(msqid, komunikat, status, cena, "loza zarezerwowana");
            } else {
                zapisz_log("REZERWACJA", "odmowa rezerwacji lozy id=%d dla PID %ld (kod=%d)",
                    komunikat->id_lozy, (long)komunikat->nadawca_pid, status);
                wyslij_odpowiedz(msqid, komunikat, status, 0.0, "loza niedostepna");
            }
        } else {
            wyslij_odpowiedz(msqid, komunikat, BLAD_NIEPRAWIDLOWY_ARGUMENT, 0.0, "brak id miejsca i lozy");
        }
        break;
    case ZLECENIE_OPLATA:
        status = oplac_rezerwacje(pam, komunikat->id_miejsca, komunikat->nadawca_pid, &cena);
        if (status == BLAD_BRAK) {
            zapisz_log("REZERWACJA", "oplacono rezerwacje fotela id=%d przez PID %ld (cena=%.2f)",
                komunikat->id_miejsca, (long)komunikat->nadawca_pid, cena);
            wyslij_odpowiedz(msqid, komunikat, status, cena, "rezerwacja oplacona");
        } else {
            zapisz_log("REZERWACJA", "odmowa oplaty fotela id=%d dla PID %ld (kod=%d)",
                komunikat->id_miejsca, (long)komunikat->nadawca_pid, status);
            wyslij_odpowiedz(msqid, komunikat, status, 0.0, "oplata odrzucona");
        }
        break;
    default:
        zapisz_log("REZERWACJA", "nieobslugiwane zlecenie typ=%d od PID %ld",
            (int)komunikat->typ_zlecenia, (long)komunikat->nadawca_pid);
        wyslij_odpowiedz(msqid, komunikat, BLAD_NIEPRAWIDLOWY_ARGUMENT, 0.0, "nieobslugiwane zlecenie");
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

    if (skonfiguruj_sygnaly_rezerwacji() != BLAD_BRAK) {
        return KOD_WYJSCIA_BLAD_SYGNALU;
    }

    if (argc < 5 || argc > 6) {
        zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "uzycie: rezerwacja <shmid> <msqid> <semid> <fd_gotowosci> [sciezka_logu]");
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

    zapisz_log("REZERWACJA", "proces uruchomiony (shmid=%d, msqid=%d, semid=%d)", shmid, msqid, semid);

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
        wynik_odbioru = odbierz_komunikat(msqid, &komunikat, MTYPE_REZERWACJA, 0);
        if (wynik_odbioru != BLAD_BRAK) {
            int kod_errno = errno;

            if (kod_errno == EINTR && zakoncz_prace) {
                break;
            }
            if (kod_errno == EINTR) {
                continue;
            }
            if (kod_errno == EIDRM) {
                zapisz_log("REZERWACJA", "kolejka komunikatow usunieta - koncze prace");
                break;
            }
            kod_wyjscia = KOD_WYJSCIA_BLAD_IPC;
            break;
        }

        if (komunikat.typ_zlecenia == ZLECENIE_ZAMKNIJ) {
            zapisz_log("REZERWACJA", "otrzymano ZLECENIE_ZAMKNIJ od PID %ld", (long)komunikat.nadawca_pid);
            break;
        }

        obsluz_zlecenie(pam, msqid, &komunikat);
    }

sprzatanie:
    if (fd_gotowosci >= 0) {
        if (zamknij_deskryptor_kanalu(fd_gotowosci) != BLAD_BRAK && kod_wyjscia == KOD_WYJSCIA_SUKCES) {
            kod_wyjscia = KOD_WYJSCIA_BLAD_IO;
        }
    }
    if (log_otwarty) {
        zapisz_log("REZERWACJA", "zakonczenie pracy (kod=%d)", kod_wyjscia);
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
