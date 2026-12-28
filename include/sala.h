#ifndef SALA_H
#define SALA_H

#include "struktury_ipc.h"

int inicjalizuj_blokady_miejsc(PamiecDzielona *pam);
int zniszcz_blokady_miejsc(PamiecDzielona *pam);
int sprobuj_zablokowac_fotel(PamiecDzielona *pam, int id_miejsca);
int zablokuj_fotel(PamiecDzielona *pam, int id_miejsca);
int odblokuj_fotel(PamiecDzielona *pam, int id_miejsca);
int sprobuj_zablokowac_loze(PamiecDzielona *pam, int id_lozy);
int odblokuj_loze(PamiecDzielona *pam, int id_lozy);

#endif
