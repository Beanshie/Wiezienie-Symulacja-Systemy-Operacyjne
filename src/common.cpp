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

// Wykonuje operację na semaforze (-1 zajęcie, +1 zwolnienie); przy przerwaniu sygnałem (EINTR) zwraca false
bool semafor_op(int sem_id, int nr_semafora, short operacja)
{
    struct sembuf sb;
    sb.sem_num = static_cast<unsigned short>(nr_semafora);
    sb.sem_op = operacja;
    sb.sem_flg = 0;

    if (semop(sem_id, &sb, 1) == -1)
    {
        if (errno = EINTR)
        {
            return false;
        }
        sprawdz_blad(-1, "Blad semop");
    }
    return true;
}