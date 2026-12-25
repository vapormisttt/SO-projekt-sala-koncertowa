#include "bledy.h"
#include "stale.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static void wypisz_blad_systemowy_wew(const char *poziom, const char *kontekst, int kod_errno)
{
    const char *bezpieczny_kontekst = (kontekst != NULL && kontekst[0] != '\0') ? kontekst : "blad systemowy";

    flockfile(stderr);
    fprintf(stderr, "[PID %ld] %s (errno=%d): ", (long)getpid(), poziom, kod_errno);
    errno = kod_errno;
    perror(bezpieczny_kontekst);
    fflush(stderr);
    funlockfile(stderr);
}

void zglos_blad_systemowy(const char *kontekst)
{
    int kod_errno = errno;

    wypisz_blad_systemowy_wew("BLAD SYSTEMOWY", kontekst, kod_errno);
    errno = kod_errno;
}

_Noreturn void zglos_blad_krytyczny(const char *kontekst, int kod_wyjscia)
{
    int kod_errno = errno;

    wypisz_blad_systemowy_wew("BLAD KRYTYCZNY", kontekst, kod_errno);
    exit(kod_wyjscia);
}

void zglos_ostrzezenie_systemowe(const char *kontekst)
{
    int kod_errno = errno;

    wypisz_blad_systemowy_wew("OSTRZEZENIE SYSTEMOWE", kontekst, kod_errno);
    errno = kod_errno;
}

int zglos_wyjatek(int kod, const char *komunikat)
{
    const char *bezpieczny_komunikat = (komunikat != NULL && komunikat[0] != '\0') ? komunikat : "nieznany wyjatek";

    flockfile(stderr);
    fprintf(stderr, "[PID %ld] WYJATEK (kod=%d): %s\n", (long)getpid(), kod, bezpieczny_komunikat);
    fflush(stderr);
    funlockfile(stderr);

    return kod;
}

void sprawdz_wskaznik(const void *wsk, const char *kontekst)
{
    const char *bezpieczny_kontekst = (kontekst != NULL && kontekst[0] != '\0') ? kontekst : "sprawdz_wskaznik";
    int kod_errno = errno;

    if (wsk != NULL) {
        return;
    }

    if (kod_errno != 0) {
        wypisz_blad_systemowy_wew("BLAD PAMIECI", bezpieczny_kontekst, kod_errno);
    } else {
        flockfile(stderr);
        fprintf(stderr, "[PID %ld] BLAD PAMIECI: wskaznik NULL (%s)\n", (long)getpid(), bezpieczny_kontekst);
        fflush(stderr);
        funlockfile(stderr);
    }

    exit(KOD_WYJSCIA_BLAD_PAMIECI);
}

void wypisz_ostrzezenie(const char *komunikat)
{
    const char *bezpieczny_komunikat = (komunikat != NULL && komunikat[0] != '\0') ? komunikat : "ostrzezenie";

    flockfile(stderr);
    fprintf(stderr, "[PID %ld] OSTRZEZENIE: %s\n", (long)getpid(), bezpieczny_komunikat);
    fflush(stderr);
    funlockfile(stderr);
}
