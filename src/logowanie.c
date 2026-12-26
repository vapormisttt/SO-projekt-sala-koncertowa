#include "logowanie.h"
#include "bledy.h"
#include "stale.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define KOLOR_RESET "\033[0m"
#define KOLOR_DYREKTOR "\033[1;31m"
#define KOLOR_REZERWACJA "\033[1;34m"
#define KOLOR_KASA "\033[1;32m"
#define KOLOR_KONTROLA "\033[1;33m"
#define KOLOR_SZATNIA "\033[1;36m"
#define KOLOR_POSREDNIK "\033[1;35m"
#define KOLOR_KLIENT "\033[0;37m"

static pthread_mutex_t muteks_logu = PTHREAD_MUTEX_INITIALIZER;
static int deskryptor_logu = -1;
static int tryb_stdout = 1;
static int tryb_kolorow = -1;

static const char *kolor_dla_roli(const char *rola)
{
    if (strcmp(rola, "DYREKTOR") == 0) {
        return KOLOR_DYREKTOR;
    }
    if (strcmp(rola, "REZERWACJA") == 0) {
        return KOLOR_REZERWACJA;
    }
    if (strcmp(rola, "KASA") == 0) {
        return KOLOR_KASA;
    }
    if (strcmp(rola, "KONTROLA") == 0) {
        return KOLOR_KONTROLA;
    }
    if (strcmp(rola, "SZATNIA") == 0) {
        return KOLOR_SZATNIA;
    }
    if (strcmp(rola, "POSREDNIK") == 0) {
        return KOLOR_POSREDNIK;
    }
    if (strcmp(rola, "KLIENT") == 0) {
        return KOLOR_KLIENT;
    }
    return KOLOR_RESET;
}

static int zapisz_calosc(int fd, const char *bufor, size_t dlugosc)
{
    size_t zapisano = 0;

    while (zapisano < dlugosc) {
        ssize_t wynik = write(fd, bufor + zapisano, dlugosc - zapisano);
        if (wynik < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        zapisano += (size_t)wynik;
    }

    return 0;
}

static void pobierz_znacznik_czasu(char *bufor, size_t rozmiar)
{
    struct timespec ts;
    struct tm czas_lokalny;

    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
        zglos_ostrzezenie_systemowe("clock_gettime(CLOCK_REALTIME)");
        snprintf(bufor, rozmiar, "0000-00-00 00:00:00.000");
        return;
    }

    if (localtime_r(&ts.tv_sec, &czas_lokalny) == NULL) {
        zglos_ostrzezenie_systemowe("localtime_r");
        snprintf(bufor, rozmiar, "0000-00-00 00:00:00.000");
        return;
    }

    snprintf(bufor, rozmiar, "%04d-%02d-%02d %02d:%02d:%02d.%03ld",
        czas_lokalny.tm_year + 1900,
        czas_lokalny.tm_mon + 1,
        czas_lokalny.tm_mday,
        czas_lokalny.tm_hour,
        czas_lokalny.tm_min,
        czas_lokalny.tm_sec,
        ts.tv_nsec / 1000000L);
}

static int zapisz_log_v(const char *rola, pid_t pid, const char *format, va_list arg)
{
    const char *bezpieczna_rola = (rola != NULL && rola[0] != '\0') ? rola : "NIEZNANY";
    char czas_tekst[32];
    char tresc[ROZMIAR_BUFORA_LOGU];
    char linia[ROZMIAR_BUFORA_LOGU];
    char linia_kolor[ROZMIAR_BUFORA_LOGU + 64];
    int dl_linii;
    int wynik_plik = BLAD_BRAK;
    int kod_blokady;
    int uzyj_kolor;

    if (format == NULL) {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "pusty format komunikatu logu");
    }

    pobierz_znacznik_czasu(czas_tekst, sizeof(czas_tekst));
    vsnprintf(tresc, sizeof(tresc), format, arg);

    dl_linii = snprintf(linia, sizeof(linia), "[%s] [%s] [PID %ld] %s\n",
        czas_tekst, bezpieczna_rola, (long)pid, tresc);
    if (dl_linii < 0) {
        return zglos_wyjatek(BLAD_IO, "blad formatowania wpisu logu");
    }
    if ((size_t)dl_linii >= sizeof(linia)) {
        dl_linii = (int)(sizeof(linia) - 1);
        linia[dl_linii - 1] = '\n';
        linia[dl_linii] = '\0';
    }

    kod_blokady = pthread_mutex_lock(&muteks_logu);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(muteks_logu)");
        return BLAD_SYSTEMOWY;
    }

    if (deskryptor_logu < 0) {
        wynik_plik = zglos_wyjatek(BLAD_IO, "plik logow nie jest otwarty");
    } else if (zapisz_calosc(deskryptor_logu, linia, (size_t)dl_linii) != 0) {
        zglos_blad_systemowy("write(plik_logow)");
        wynik_plik = BLAD_IO;
    }

    if (tryb_stdout) {
        uzyj_kolor = (tryb_kolorow < 0) ? isatty(STDOUT_FILENO) : tryb_kolorow;
        if (uzyj_kolor) {
            int dl_kolor = snprintf(linia_kolor, sizeof(linia_kolor), "%s%s%s",
                kolor_dla_roli(bezpieczna_rola), linia, KOLOR_RESET);
            if (dl_kolor > 0 && (size_t)dl_kolor < sizeof(linia_kolor)) {
                if (zapisz_calosc(STDOUT_FILENO, linia_kolor, (size_t)dl_kolor) != 0) {
                    zglos_ostrzezenie_systemowe("write(stdout)");
                }
            } else if (zapisz_calosc(STDOUT_FILENO, linia, (size_t)dl_linii) != 0) {
                zglos_ostrzezenie_systemowe("write(stdout)");
            }
        } else if (zapisz_calosc(STDOUT_FILENO, linia, (size_t)dl_linii) != 0) {
            zglos_ostrzezenie_systemowe("write(stdout)");
        }
    }

    kod_blokady = pthread_mutex_unlock(&muteks_logu);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(muteks_logu)");
        return BLAD_SYSTEMOWY;
    }

    return wynik_plik;
}

void ustaw_wyjscie_logow(int wypisuj_stdout, int uzywaj_kolorow)
{
    int kod_blokady = pthread_mutex_lock(&muteks_logu);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(muteks_logu)");
        return;
    }

    tryb_stdout = wypisuj_stdout ? 1 : 0;
    if (uzywaj_kolorow < 0) {
        tryb_kolorow = -1;
    } else {
        tryb_kolorow = uzywaj_kolorow ? 1 : 0;
    }

    kod_blokady = pthread_mutex_unlock(&muteks_logu);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(muteks_logu)");
    }
}

int otworz_plik_logow(const char *sciezka)
{
    int nowy_fd;
    int kod_blokady;

    if (sciezka == NULL || sciezka[0] == '\0') {
        return zglos_wyjatek(BLAD_NIEPRAWIDLOWY_ARGUMENT, "niepoprawna sciezka pliku logow");
    }

    kod_blokady = pthread_mutex_lock(&muteks_logu);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(muteks_logu)");
        return BLAD_SYSTEMOWY;
    }

    if (deskryptor_logu >= 0) {
        if (close(deskryptor_logu) != 0) {
            zglos_ostrzezenie_systemowe("close(poprzedni_plik_logow)");
        }
        deskryptor_logu = -1;
    }

    nowy_fd = open(sciezka, O_CREAT | O_WRONLY | O_APPEND, UPRAWNIENIA_IPC);
    if (nowy_fd < 0) {
        zglos_blad_systemowy(sciezka);
        kod_blokady = pthread_mutex_unlock(&muteks_logu);
        if (kod_blokady != 0) {
            errno = kod_blokady;
            zglos_blad_systemowy("pthread_mutex_unlock(muteks_logu)");
        }
        return BLAD_IO;
    }

    deskryptor_logu = nowy_fd;

    kod_blokady = pthread_mutex_unlock(&muteks_logu);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(muteks_logu)");
        return BLAD_SYSTEMOWY;
    }

    return BLAD_BRAK;
}

int zamknij_plik_logow(void)
{
    int wynik = BLAD_BRAK;
    int kod_blokady = pthread_mutex_lock(&muteks_logu);

    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_lock(muteks_logu)");
        return BLAD_SYSTEMOWY;
    }

    if (deskryptor_logu >= 0) {
        if (close(deskryptor_logu) != 0) {
            zglos_blad_systemowy("close(plik_logow)");
            wynik = BLAD_IO;
        }
        deskryptor_logu = -1;
    }

    kod_blokady = pthread_mutex_unlock(&muteks_logu);
    if (kod_blokady != 0) {
        errno = kod_blokady;
        zglos_blad_systemowy("pthread_mutex_unlock(muteks_logu)");
        return BLAD_SYSTEMOWY;
    }

    return wynik;
}

int zapisz_log(const char *rola, const char *format, ...)
{
    va_list arg;
    int wynik;

    va_start(arg, format);
    wynik = zapisz_log_v(rola, getpid(), format, arg);
    va_end(arg);

    return wynik;
}

int zapisz_log_procesu(const char *rola, pid_t pid, const char *format, ...)
{
    va_list arg;
    int wynik;

    va_start(arg, format);
    wynik = zapisz_log_v(rola, pid, format, arg);
    va_end(arg);

    return wynik;
}
