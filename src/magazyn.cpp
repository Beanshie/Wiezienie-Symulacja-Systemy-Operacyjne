#include "common.h"

volatile sig_atomic_t g_koniec = 0;
volatile sig_atomic_t g_blokada_kantyny = 0;

struct ZasobyMagazyn
{
    int shm_id = -1;
    int sem_id = -1;
    int msg_magazyn_id = -1;
    PamiecDzielona *shm = nullptr;
};

void obsluz_sygnal(int sig)
{
    if (sig == SIGTERM)
        g_koniec = 1;
    else if (sig == SIGUSR2)
        g_blokada_kantyny = 1;
}

// Bez SA_RESTART, zeby sygnal przerwal blokujace msgrcv z EINTR
void rejestruj_sygnaly()
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = obsluz_sygnal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sprawdz_blad(sigaction(SIGTERM, &sa, nullptr), "sigaction SIGTERM magazyn");
    sprawdz_blad(sigaction(SIGUSR2, &sa, nullptr), "sigaction SIGUSR2 magazyn");
}

// Zasoby usuwa tylko Dyrektor, tu wystarczy odpiac SHM
void odlacz_ipc(ZasobyMagazyn &ipc)
{
    if (ipc.shm != nullptr && ipc.shm != reinterpret_cast<PamiecDzielona *>(-1))
    {
        if (shmdt(ipc.shm) == -1)
            perror("Blad shmdt magazyn");
        ipc.shm = nullptr;
    }
}

ZasobyMagazyn podlacz_ipc()
{
    ZasobyMagazyn ipc;
    ipc.shm_id = shmget(generuj_klucz(FTOK_SHM), sizeof(PamiecDzielona), 0600);
    sprawdz_blad(ipc.shm_id, "shmget magazyn");
    void *wsk = shmat(ipc.shm_id, nullptr, 0);
    if (wsk == reinterpret_cast<void *>(-1))
        sprawdz_blad(-1, "shmat magazyn");
    ipc.shm = static_cast<PamiecDzielona *>(wsk);
    ipc.sem_id = semget(generuj_klucz(FTOK_SEM), LICZBA_SEMAFOROW, 0600);
    if (ipc.sem_id == -1)
    {
        perror("semget magazyn");
        odlacz_ipc(ipc);
        exit(EXIT_FAILURE);
    }
    ipc.msg_magazyn_id = msgget(generuj_klucz(FTOK_MSG_MAGAZYN), 0600);
    if (ipc.msg_magazyn_id == -1)
    {
        perror("msgget magazyn");
        odlacz_ipc(ipc);
        exit(EXIT_FAILURE);
    }
    return ipc;
}

int main()
{
    rejestruj_sygnaly();
    ZasobyMagazyn ipc = podlacz_ipc();
    loguj(ipc.sem_id, ipc.shm, "MAGAZYN", "Start procesu magazynu");
    while (!g_koniec)
        pause();
    loguj(ipc.sem_id, ipc.shm, "MAGAZYN", "Koniec pracy magazynu");
    odlacz_ipc(ipc);
    return 0;
}