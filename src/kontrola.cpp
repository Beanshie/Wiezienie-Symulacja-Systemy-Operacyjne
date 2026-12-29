#include "common.h"

volatile sig_atomic_t g_koniec = 0;
volatile sig_atomic_t g_blokada_odwiedzin = 0;

struct ZasobyKontrola
{
    int shm_id = -1;
    int sem_id = -1;
    int msg_kontrola_id = -1;
    int msg_magazyn_id = -1;
    PamiecDzielona *shm = nullptr;
};

// Handler sygnalow POSIX - ustawia wylacznie flagi (async-signal-safe)
void obsluz_sygnal(int sig)
{
    if (sig == SIGTERM)
        g_koniec = 1;
    else if (sig == SIGUSR1)
        g_blokada_odwiedzin = 1;
}

// Rejestruje SIGTERM i SIGUSR1 bez SA_RESTART, aby msgrcv przerywalo sie z EINTR
void rejestruj_sygnaly()
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = obsluz_sygnal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sprawdz_blad(sigaction(SIGTERM, &sa, nullptr), "sigaction SIGTERM kontrola");
    sprawdz_blad(sigaction(SIGUSR1, &sa, nullptr), "sigaction SIGUSR1 kontrola");
}

// Odpina pamiec dzielona (IPC_RMID wykonuje wylacznie Dyrektor)
void odlacz_ipc(ZasobyKontrola &ipc)
{
    if (ipc.shm != nullptr && ipc.shm != reinterpret_cast<PamiecDzielona *>(-1))
    {
        if (shmdt(ipc.shm) == -1)
            perror("Blad shmdt kontrola");
        ipc.shm = nullptr;
    }
}

// Podpina sie do istniejacych zasobow IPC oraz kolejki Magazynu (bez IPC_CREAT)
ZasobyKontrola podlacz_ipc()
{
    ZasobyKontrola ipc;
    ipc.shm_id = shmget(generuj_klucz(FTOK_SHM), sizeof(PamiecDzielona), 0600);
    sprawdz_blad(ipc.shm_id, "shmget kontrola");
    void *wsk = shmat(ipc.shm_id, nullptr, 0);
    if (wsk == reinterpret_cast<void *>(-1))
        sprawdz_blad(-1, "shmat kontrola");
    ipc.shm = static_cast<PamiecDzielona *>(wsk);
    ipc.sem_id = semget(generuj_klucz(FTOK_SEM), LICZBA_SEMAFOROW, 0600);
    if (ipc.sem_id == -1)
    {
        perror("semget kontrola");
        odlacz_ipc(ipc);
        exit(EXIT_FAILURE);
    }
    ipc.msg_kontrola_id = msgget(generuj_klucz(FTOK_MSG_KONTROLA), 0600);
    if (ipc.msg_kontrola_id == -1)
    {
        perror("msgget kontrola");
        odlacz_ipc(ipc);
        exit(EXIT_FAILURE);
    }
    ipc.msg_magazyn_id = msgget(generuj_klucz(FTOK_MSG_MAGAZYN), 0600);
    if (ipc.msg_magazyn_id == -1)
    {
        perror("msgget magazyn z kontroli");
        odlacz_ipc(ipc);
        exit(EXIT_FAILURE);
    }
    return ipc;
}

// Tymczasowy punkt wejscia procesu kontroli do weryfikacji podpiecia IPC
int main()
{
    rejestruj_sygnaly();
    ZasobyKontrola ipc = podlacz_ipc();
    loguj(ipc.sem_id, ipc.shm, "KONTROLA", "Start procesu kontroli bezpieczenstwa");
    while (!g_koniec)
        pause();
    loguj(ipc.sem_id, ipc.shm, "KONTROLA", "Koniec pracy kontroli bezpieczenstwa");
    odlacz_ipc(ipc);
    return 0;
}