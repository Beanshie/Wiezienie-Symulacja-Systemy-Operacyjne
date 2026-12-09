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
        if (errno == EINTR)
        {
            return false;
        }
        sprawdz_blad(-1, "Blad semop");
    }
    return true;
}

// Zapisuje sformatowany wpis do logs/raport.txt pod osłoną semafora SEM_LOG (open/write/close)
void loguj(int sem_id, const PamiecDzielona *shm, const char *rola, const char *format, ...)
{
    char tresc[384];
    va_list args;
    va_start(args, format);
    vsnprintf(tresc, sizeof(tresc), format, args);
    va_end(args);

    char linia[512];
    int dzien = shm ? shm->dzien_symulacji : 0;
    int godz = shm ? shm->godzina : 0;
    int min = shm ? shm->minuta : 0;

    int dlugosc = snprintf(linia, sizeof(linia), "[Dzien %d %02d:%02d] [PID %d] [%s] %s\n",
                           dzien, godz, min, getpid(), rola, tresc);
    if (dlugosc < 0)
        return;
    if (dlugosc >= static_cast<int>(sizeof(linia)))
    {
        dlugosc = sizeof(linia) - 1;
    }

    // Blokujemy dostęp do pliku; jeśli przerwie nas sygnał (EINTR), próbujemy ponownie
    while (!semafor_op(sem_id, SEM_LOG, -1))
    {
    }

    int fd = open("logs/raport.txt", O_WRONLY | O_CREAT | O_APPEND, 0600);
    if (fd == -1)
    {
        semafor_op(sem_id, SEM_LOG, 1);
        sprawdz_blad(-1, "Blad open logs/raport.txt");
    }

    ssize_t zapisano = write(fd, linia, static_cast<size_t>(dlugosc));
    int blad_zapisu = (zapisano == -1) ? errno : 0;

    close(fd);
    semafor_op(sem_id, SEM_LOG, 1);

    if (zapisano == -1)
    {
        errno = blad_zapisu;
        sprawdz_blad(-1, "Blad write logs/raport.txt");
    }
}