#include "common.h"

// Generuje unikalny klucz IPC (ftok) z pliku bazowego i znaku projektu; przy błędzie kończy proces
inline key_t generuj_klucz(char id_projektu)
{
    key_t klucz = ftok(FTOK_SCIEZKA, id_projektu);
    if (klucz == -1)
    {
        perror("Blad ftok");
        exit(EXIT_FAILURE);
    }
    return klucz;
}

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
