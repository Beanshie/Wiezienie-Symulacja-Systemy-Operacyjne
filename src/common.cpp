#include "common.h"

// Sprawdza wynik wywołania systemowego; przy błędzie (-1) wypisuje errno, opis z perror() i kończy proces
void sprawdz_blad(int wynik, const char *komunikat)
{
    if (wynik == -1)
    {
        fprintf(stderr, "[Blad errno=%d] ", errno);
        perror(komunikat);
        exit(EXIT_FAILURE);
    }
}