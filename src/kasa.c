#include "bledy.h"
#include "ipc_pomocnicze.h"
#include "komunikaty.h"
#include "logowanie.h"
#include "stale.h"
#include "struktury_ipc.h"

#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define INDEKS_SEM_LOGU 0

static volatile sig_atomic_t zakoncz_prace = 0;

static void obsluz_sygnal_zakonczenia(int sygnal)
{
    (void)sygnal;
    zakoncz_prace = 1;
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

        memset(&komunikat, 0, sizeof(komunikat));
        wynik_odbioru = odbierz_komunikat(msqid, &komunikat, MTYPE_KASA, 0);
        if (wynik_odbioru != BLAD_BRAK) {
            int kod_errno = errno;

            if (kod_errno == EINTR && zakoncz_prace) {
                break;
            }
            if (kod_errno == EINTR) {
                continue;
            }
            if (kod_errno == EIDRM) {
                zaloguj_kasa(semid, "kolejka komunikatow usunieta - koncze prace");
                break;
            }
            kod_wyjscia = KOD_WYJSCIA_BLAD_IPC;
            break;
        }

        if (komunikat.typ_zlecenia == ZLECENIE_ZAMKNIJ) {
            zaloguj_kasa(semid, "otrzymano ZLECENIE_ZAMKNIJ od PID %ld", (long)komunikat.nadawca_pid);
            break;
        }

        zaloguj_kasa(semid, "odebrano zlecenie typ=%d od PID %ld (id_miejsca=%d)",
            (int)komunikat.typ_zlecenia, (long)komunikat.nadawca_pid, komunikat.id_miejsca);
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
