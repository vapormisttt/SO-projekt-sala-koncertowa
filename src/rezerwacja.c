#include "bledy.h"
#include "ipc_pomocnicze.h"
#include "komunikaty.h"
#include "lista_rezerwacji.h"
#include "logowanie.h"
#include "sala.h"
#include "stale.h"
#include "struktury_ipc.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    PamiecDzielona *pam;
    int msqid;
} KontekstCzyszczenia;

static volatile sig_atomic_t zakoncz_prace = 0;
static int tryb_epoll_timerfd = 0;
static int fd_sygnal_epoll[2] = {-1, -1};
static ListaRezerwacji lista_rezerwacji;

static int ustaw_nieblokujacy(int fd)
{
    int flagi = fcntl(fd, F_GETFL, 0);

    if (flagi == -1) {
        zglos_blad_systemowy("fcntl(F_GETFL)");
        return BLAD_SYSTEMOWY;
    }

    if (fcntl(fd, F_SETFL, flagi | O_NONBLOCK) == -1) {
        zglos_blad_systemowy("fcntl(F_SETFL, O_NONBLOCK)");
        return BLAD_SYSTEMOWY;
    }

    return BLAD_BRAK;
}

static int inicjalizuj_kanal_epoll(void)
{
    if (pipe(fd_sygnal_epoll) == -1) {
        zglos_blad_systemowy("pipe(epoll_sygnal)");
        fd_sygnal_epoll[0] = -1;
        fd_sygnal_epoll[1] = -1;
        return BLAD_IPC;
    }

    if (ustaw_nieblokujacy(fd_sygnal_epoll[0]) != BLAD_BRAK
        || ustaw_nieblokujacy(fd_sygnal_epoll[1]) != BLAD_BRAK) {
        if (close(fd_sygnal_epoll[0]) == -1) {
            zglos_ostrzezenie_systemowe("close(epoll_sygnal[0])");
        }
        if (close(fd_sygnal_epoll[1]) == -1) {
            zglos_ostrzezenie_systemowe("close(epoll_sygnal[1])");
        }
        fd_sygnal_epoll[0] = -1;
        fd_sygnal_epoll[1] = -1;
        return BLAD_SYSTEMOWY;
    }

    return BLAD_BRAK;
}

static int zamknij_kanal_epoll(void)
{
    int wynik = BLAD_BRAK;

    if (fd_sygnal_epoll[0] >= 0) {
        if (close(fd_sygnal_epoll[0]) == -1) {
            zglos_blad_systemowy("close(epoll_sygnal[0])");
            wynik = BLAD_IO;
        }
        fd_sygnal_epoll[0] = -1;
    }

    if (fd_sygnal_epoll[1] >= 0) {
        if (close(fd_sygnal_epoll[1]) == -1) {
            zglos_blad_systemowy("close(epoll_sygnal[1])");
            wynik = BLAD_IO;
        }
        fd_sygnal_epoll[1] = -1;
    }

    return wynik;
}

static void oproznij_kanal_epoll(int fd)
{
    char bufor[64];

    for (;;) {
        ssize_t odczytano = read(fd, bufor, sizeof(bufor));
        if (odczytano > 0) {
            continue;
        }
        if (odczytano == 0) {
            break;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == EAGAIN) {
            break;
        }
        zglos_ostrzezenie_systemowe("read(epoll_sygnal)");
        break;
    }
}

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
                struct timespec termin;
                struct timespec najblizszy;
                int id_najblizszy = -1;
                int loza_najblizszy = 0;

                if (oblicz_czas_wygasniecia_rezerwacji(pam->konfiguracja.timeout_rezerwacji_s, &termin) == BLAD_BRAK) {
                    dodaj_rezerwacje_tymczasowa(&lista_rezerwacji, komunikat->id_miejsca, 0, komunikat->nadawca_pid, &termin);
                }
                if (pobierz_najblizszy_timeout(&lista_rezerwacji, &najblizszy, &id_najblizszy, &loza_najblizszy, NULL) == BLAD_BRAK) {
                    zapisz_log("REZERWACJA", "tymczasowo zarezerwowano fotel id=%d dla PID %ld (cena=%.2f, najblizszy_timeout=%s:%d)",
                        komunikat->id_miejsca, (long)komunikat->nadawca_pid, cena, loza_najblizszy ? "loza" : "fotel", id_najblizszy);
                } else {
                    zapisz_log("REZERWACJA", "tymczasowo zarezerwowano fotel id=%d dla PID %ld (cena=%.2f)",
                        komunikat->id_miejsca, (long)komunikat->nadawca_pid, cena);
                }
                wyslij_odpowiedz(msqid, komunikat, status, cena, "fotel zarezerwowany");
            } else {
                zapisz_log("REZERWACJA", "odmowa rezerwacji fotela id=%d dla PID %ld (kod=%d)",
                    komunikat->id_miejsca, (long)komunikat->nadawca_pid, status);
                wyslij_odpowiedz(msqid, komunikat, status, 0.0, "fotel niedostepny");
            }
        } else if (komunikat->id_lozy >= 0) {
            status = zarezerwuj_tymczasowo_loze(pam, komunikat->id_lozy, komunikat->nadawca_pid, &cena);
            if (status == BLAD_BRAK) {
                struct timespec termin;

                if (oblicz_czas_wygasniecia_rezerwacji(pam->konfiguracja.timeout_rezerwacji_s, &termin) == BLAD_BRAK) {
                    dodaj_rezerwacje_tymczasowa(&lista_rezerwacji, komunikat->id_lozy, 1, komunikat->nadawca_pid, &termin);
                }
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
            usun_rezerwacje_tymczasowa(&lista_rezerwacji, komunikat->id_miejsca, 0, komunikat->nadawca_pid);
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

static void wyslij_powiadomienie_wygasniecia(int msqid, const WpisRezerwacji *wpis)
{
    KomunikatIPC komunikat;

    if (wpis->pid_klienta <= 0) {
        return;
    }

    memset(&komunikat, 0, sizeof(komunikat));
    komunikat.typ = (long)wpis->pid_klienta;
    komunikat.nadawca_pid = getpid();
    komunikat.typ_zlecenia = ZLECENIE_ODPOWIEDZ;
    komunikat.id_miejsca = wpis->czy_loza ? -1 : wpis->id_miejsca;
    komunikat.id_lozy = wpis->czy_loza ? wpis->id_miejsca : -1;
    komunikat.status_odpowiedzi = BLAD_REZERWACJA_WYGASLA;
    snprintf(komunikat.opis, sizeof(komunikat.opis), "%s",
        wpis->czy_loza ? "rezerwacja lozy wygasla" : "rezerwacja fotela wygasla");

    if (wyslij_komunikat(msqid, &komunikat, IPC_NOWAIT) != BLAD_BRAK) {
        zapisz_log("REZERWACJA", "nie udalo sie wyslac powiadomienia o wygasnieciu do PID %ld",
            (long)wpis->pid_klienta);
    }
}

static void zwolnij_wygasla_rezerwacje(PamiecDzielona *pam, int msqid, const WpisRezerwacji *wpis)
{
    int zwolniono = 0;
    int kod_blokady;

    if (pam == NULL || wpis == NULL) {
        return;
    }

    if (!wpis->czy_loza) {
        if (zablokuj_fotel(pam, wpis->id_miejsca) != BLAD_BRAK) {
            return;
        }
        if (pam->miejsca[wpis->id_miejsca].status == TYMCZASOWO_ZAREZERWOWANE
            && pam->miejsca[wpis->id_miejsca].wlasciciel_pid == wpis->pid_klienta) {
            pam->miejsca[wpis->id_miejsca].status = WOLNE;
            pam->miejsca[wpis->id_miejsca].wlasciciel_pid = 0;
            zwolniono = 1;
        }
        odblokuj_fotel(pam, wpis->id_miejsca);
    } else if (wpis->id_miejsca >= 0 && wpis->id_miejsca < pam->liczba_loz) {
        int id_lozy = wpis->id_miejsca;
        int pierwszy;
        int liczba;
        int zablokowane = 0;
        int i;

        kod_blokady = pthread_mutex_lock(&pam->loze[id_lozy].blokada);
        if (kod_blokady != 0) {
            errno = kod_blokady;
            zglos_blad_systemowy("pthread_mutex_lock(loza)");
            return;
        }

        pierwszy = pam->loze[id_lozy].id_pierwszego_miejsca;
        liczba = pam->loze[id_lozy].liczba_miejsc;
        if (pierwszy >= 0 && liczba > 0 && pierwszy <= pam->liczba_miejsc && liczba <= pam->liczba_miejsc - pierwszy) {
            for (i = 0; i < liczba; i++) {
                if (zablokuj_fotel(pam, pierwszy + i) != BLAD_BRAK) {
                    break;
                }
                zablokowane++;
            }
            if (zablokowane == liczba) {
                for (i = 0; i < liczba; i++) {
                    if (pam->miejsca[pierwszy + i].status == TYMCZASOWO_ZAREZERWOWANE
                        && pam->miejsca[pierwszy + i].wlasciciel_pid == wpis->pid_klienta) {
                        pam->miejsca[pierwszy + i].status = WOLNE;
                        pam->miejsca[pierwszy + i].wlasciciel_pid = 0;
                        zwolniono++;
                    }
                }
            }
            for (i = zablokowane - 1; i >= 0; i--) {
                odblokuj_fotel(pam, pierwszy + i);
            }
        }
        odblokuj_loze(pam, id_lozy);
    }

    if (zwolniono <= 0) {
        return;
    }

    kod_blokady = pthread_mutex_lock(&pam->statystyki.blokada);
    if (kod_blokady == 0) {
        pam->statystyki.wygasle_rezerwacje += zwolniono;
        kod_blokady = pthread_mutex_unlock(&pam->statystyki.blokada);
        if (kod_blokady != 0) {
            errno = kod_blokady;
            zglos_ostrzezenie_systemowe("pthread_mutex_unlock(statystyki)");
        }
    } else {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(statystyki)");
    }

    if (wpis->czy_loza) {
        zapisz_log("REZERWACJA", "wygasla rezerwacja lozy id=%d dla PID %ld - przywrocono WOLNE (%d miejsc)",
            wpis->id_miejsca, (long)wpis->pid_klienta, zwolniono);
    } else {
        zapisz_log("REZERWACJA", "wygasla rezerwacja fotela id=%d dla PID %ld - przywrocono WOLNE",
            wpis->id_miejsca, (long)wpis->pid_klienta);
    }

    wyslij_powiadomienie_wygasniecia(msqid, wpis);
}

static void *watek_czyszczacy_rezerwacje(void *arg)
{
    KontekstCzyszczenia *kontekst = (KontekstCzyszczenia *)arg;

    if (kontekst == NULL || kontekst->pam == NULL) {
        zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawny kontekst watku czyszczacego");
        return NULL;
    }

    for (;;) {
        WpisRezerwacji wygasla;
        int zakonczono = 0;

        if (czekaj_na_najblizsza_wygasla(&lista_rezerwacji, &wygasla, &zakonczono) != BLAD_BRAK) {
            break;
        }
        if (zakonczono) {
            break;
        }

        zwolnij_wygasla_rezerwacje(kontekst->pam, kontekst->msqid, &wygasla);
    }

    return NULL;
}

static int ustaw_timerfd_na_najblizszy(int fd_timer)
{
    struct itimerspec ustawienie;
    struct timespec termin;

    memset(&ustawienie, 0, sizeof(ustawienie));
    if (pobierz_najblizszy_timeout(&lista_rezerwacji, &termin, NULL, NULL, NULL) == BLAD_BRAK) {
        ustawienie.it_value = termin;
    }

    if (timerfd_settime(fd_timer, TFD_TIMER_ABSTIME, &ustawienie, NULL) == -1) {
        zglos_blad_systemowy("timerfd_settime");
        return BLAD_SYSTEMOWY;
    }

    return BLAD_BRAK;
}

static void oproznij_timerfd(int fd_timer)
{
    uint64_t wygasniec = 0;

    for (;;) {
        ssize_t odczytano = read(fd_timer, &wygasniec, sizeof(wygasniec));
        if (odczytano >= 0) {
            continue;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == EAGAIN) {
            break;
        }
        zglos_ostrzezenie_systemowe("read(timerfd)");
        break;
    }
}

static void *uruchom_monitor_timerfd_epoll(void *arg)
{
    KontekstCzyszczenia *kontekst = (KontekstCzyszczenia *)arg;
    struct epoll_event rej_timer;
    struct epoll_event rej_sygnal;
    struct epoll_event zdarzenia[2];
    int fd_timer = -1;
    int fd_epoll = -1;

    if (kontekst == NULL || kontekst->pam == NULL) {
        zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawny kontekst monitora epoll/timerfd");
        return NULL;
    }

    fd_timer = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (fd_timer == -1) {
        zglos_blad_systemowy("timerfd_create(CLOCK_MONOTONIC)");
        goto koniec_monitora;
    }

    fd_epoll = epoll_create1(EPOLL_CLOEXEC);
    if (fd_epoll == -1) {
        zglos_blad_systemowy("epoll_create1");
        goto koniec_monitora;
    }

    memset(&rej_timer, 0, sizeof(rej_timer));
    rej_timer.events = EPOLLIN;
    rej_timer.data.fd = fd_timer;
    if (epoll_ctl(fd_epoll, EPOLL_CTL_ADD, fd_timer, &rej_timer) == -1) {
        zglos_blad_systemowy("epoll_ctl(ADD, fd_timer)");
        goto koniec_monitora;
    }

    memset(&rej_sygnal, 0, sizeof(rej_sygnal));
    rej_sygnal.events = EPOLLIN;
    rej_sygnal.data.fd = fd_sygnal_epoll[0];
    if (epoll_ctl(fd_epoll, EPOLL_CTL_ADD, fd_sygnal_epoll[0], &rej_sygnal) == -1) {
        zglos_blad_systemowy("epoll_ctl(ADD, fd_sygnal)");
        goto koniec_monitora;
    }

    for (;;) {
        int liczba_zdarzen;
        int zakonczono = 0;
        int i;

        for (;;) {
            struct timespec teraz;
            WpisRezerwacji wygasla;
            int wynik_pobrania;

            if (czy_lista_rezerwacji_zakonczona(&lista_rezerwacji, &zakonczono) != BLAD_BRAK || zakonczono) {
                goto koniec_monitora;
            }
            if (clock_gettime(CLOCK_MONOTONIC, &teraz) == -1) {
                zglos_blad_systemowy("clock_gettime(CLOCK_MONOTONIC)");
                goto koniec_monitora;
            }

            wynik_pobrania = pobierz_wygasla_rezerwacje(&lista_rezerwacji, &teraz, &wygasla);
            if (wynik_pobrania == BLAD_REZERWACJA_WYGASLA) {
                break;
            }
            if (wynik_pobrania != BLAD_BRAK) {
                goto koniec_monitora;
            }

            zwolnij_wygasla_rezerwacje(kontekst->pam, kontekst->msqid, &wygasla);
        }

        if (ustaw_timerfd_na_najblizszy(fd_timer) != BLAD_BRAK) {
            break;
        }

        liczba_zdarzen = epoll_wait(fd_epoll, zdarzenia, 2, -1);
        if (liczba_zdarzen == -1) {
            if (errno == EINTR) {
                continue;
            }
            zglos_blad_systemowy("epoll_wait");
            break;
        }

        for (i = 0; i < liczba_zdarzen; i++) {
            if (zdarzenia[i].data.fd == fd_timer) {
                oproznij_timerfd(fd_timer);
            } else if (zdarzenia[i].data.fd == fd_sygnal_epoll[0]) {
                oproznij_kanal_epoll(fd_sygnal_epoll[0]);
            }
        }
    }

koniec_monitora:
    if (fd_epoll >= 0) {
        if (close(fd_epoll) == -1) {
            zglos_ostrzezenie_systemowe("close(fd_epoll)");
        }
    }
    if (fd_timer >= 0) {
        if (close(fd_timer) == -1) {
            zglos_ostrzezenie_systemowe("close(fd_timer)");
        }
    }

    return NULL;
}

static int zatrzymaj_watek_czyszczacy(pthread_t watek)
{
    int wynik = zakoncz_liste_rezerwacji(&lista_rezerwacji);
    int kod_blokady = pthread_join(watek, NULL);

    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_join(watek_czyszczacy)");
        wynik = BLAD_SYSTEMOWY;
    }

    return wynik;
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
    KontekstCzyszczenia kontekst;
    pthread_t watek_czyszczacy;
    int lista_gotowa = 0;
    int watek_uruchomiony = 0;
    int kod_watku;
    int log_otwarty = 0;
    int kod_wyjscia = KOD_WYJSCIA_SUKCES;

    if (skonfiguruj_sygnaly_rezerwacji() != BLAD_BRAK) {
        return KOD_WYJSCIA_BLAD_SYGNALU;
    }

    if (argc < 5 || argc > 7) {
        zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "uzycie: rezerwacja <shmid> <msqid> <semid> <fd_gotowosci> [sciezka_logu] [--epoll-timerfd]");
        return KOD_WYJSCIA_BLAD_ARGUMENTOW;
    }

    if (parsuj_parametr_int(argv[1], 0, &shmid, "shmid") != BLAD_BRAK
        || parsuj_parametr_int(argv[2], 0, &msqid, "msqid") != BLAD_BRAK
        || parsuj_parametr_int(argv[3], 0, &semid, "semid") != BLAD_BRAK
        || parsuj_parametr_int(argv[4], -1, &fd_gotowosci, "fd_gotowosci") != BLAD_BRAK) {
        return KOD_WYJSCIA_BLAD_ARGUMENTOW;
    }

    if (argc >= 6) {
        if (strcmp(argv[5], "--epoll-timerfd") == 0) {
            tryb_epoll_timerfd = 1;
            if (argc == 7) {
                zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "nieoczekiwany argument po --epoll-timerfd");
                return KOD_WYJSCIA_BLAD_ARGUMENTOW;
            }
        } else {
            if (argv[5][0] != '\0') {
                sciezka_logu = argv[5];
            }
            if (argc == 7) {
                if (strcmp(argv[6], "--epoll-timerfd") == 0) {
                    tryb_epoll_timerfd = 1;
                } else {
                    zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "nieznana flaga trybu procesu rezerwacja");
                    return KOD_WYJSCIA_BLAD_ARGUMENTOW;
                }
            }
        }
    }

    pam = (PamiecDzielona *)dolacz_pamiec_dzielona(shmid, 0);
    if (pam == NULL) {
        kod_wyjscia = KOD_WYJSCIA_BLAD_IPC;
        goto sprzatanie;
    }

    if (sciezka_logu == NULL) {
        if (pam->konfiguracja.sciezka_logu[0] != '\0') {
            sciezka_logu = pam->konfiguracja.sciezka_logu;
        } else {
            sciezka_logu = DOMYSLNA_SCIEZKA_LOGU;
        }
    }

    if (otworz_plik_logow(sciezka_logu) != BLAD_BRAK) {
        kod_wyjscia = KOD_WYJSCIA_BLAD_IO;
        goto sprzatanie;
    }
    log_otwarty = 1;

    zapisz_log("REZERWACJA", "proces uruchomiony (shmid=%d, msqid=%d, semid=%d, tryb=%s)",
        shmid, msqid, semid, tryb_epoll_timerfd ? "epoll_timerfd" : "cond_timedwait");

    kontekst.pam = pam;
    kontekst.msqid = msqid;
    if (tryb_epoll_timerfd) {
        if (inicjalizuj_kanal_epoll() != BLAD_BRAK) {
            kod_wyjscia = KOD_WYJSCIA_BLAD_IPC;
            goto sprzatanie;
        }
        if (inicjalizuj_liste_rezerwacji(&lista_rezerwacji, fd_sygnal_epoll[1]) != BLAD_BRAK) {
            kod_wyjscia = KOD_WYJSCIA_BLAD_WATKU;
            goto sprzatanie;
        }
        lista_gotowa = 1;
        kod_watku = pthread_create(&watek_czyszczacy, NULL, uruchom_monitor_timerfd_epoll, &kontekst);
    } else {
        if (inicjalizuj_liste_rezerwacji(&lista_rezerwacji, -1) != BLAD_BRAK) {
            kod_wyjscia = KOD_WYJSCIA_BLAD_WATKU;
            goto sprzatanie;
        }
        lista_gotowa = 1;
        kod_watku = pthread_create(&watek_czyszczacy, NULL, watek_czyszczacy_rezerwacje, &kontekst);
    }
    if (kod_watku != 0) {
        errno = kod_watku;
        zglos_blad_systemowy("pthread_create(watek_czyszczacy)");
        kod_wyjscia = KOD_WYJSCIA_BLAD_WATKU;
        goto sprzatanie;
    }
    watek_uruchomiony = 1;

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
    if (watek_uruchomiony) {
        if (zatrzymaj_watek_czyszczacy(watek_czyszczacy) != BLAD_BRAK && kod_wyjscia == KOD_WYJSCIA_SUKCES) {
            kod_wyjscia = KOD_WYJSCIA_BLAD_WATKU;
        }
    }
    if (lista_gotowa) {
        if (zniszcz_liste_rezerwacji(&lista_rezerwacji) != BLAD_BRAK && kod_wyjscia == KOD_WYJSCIA_SUKCES) {
            kod_wyjscia = KOD_WYJSCIA_BLAD_WATKU;
        }
    }
    if (zamknij_kanal_epoll() != BLAD_BRAK && kod_wyjscia == KOD_WYJSCIA_SUKCES) {
        kod_wyjscia = KOD_WYJSCIA_BLAD_IO;
    }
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
