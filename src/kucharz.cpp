#include "common.h"

volatile sig_atomic_t g_koniec = 0;

struct ZasobyKucharz
{
    int shm_id = -1;
    int sem_id = -1;
    int msg_kucharz_id = -1;
    PamiecDzielona *shm = nullptr;
};

// Handler SIGTERM ustawia wylacznie flage zakonczenia
void obsluz_sygnal(int sig)
{
    if (sig == SIGTERM)
        g_koniec = 1;
}

// Rejestruje SIGTERM bez SA_RESTART, zeby przerwac blokujace wywolania z EINTR
void rejestruj_sygnaly()
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = obsluz_sygnal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sprawdz_blad(sigaction(SIGTERM, &sa, nullptr), "sigaction kucharz");
}

// Odpina pamiec dzielona (IPC_RMID wykonuje tylko Dyrektor)
void odlacz_ipc(ZasobyKucharz &ipc)
{
    if (ipc.shm != nullptr && ipc.shm != reinterpret_cast<PamiecDzielona *>(-1))
    {
        if (shmdt(ipc.shm) == -1)
            perror("Blad shmdt kucharz");
        ipc.shm = nullptr;
    }
}

// Podpina sie do istniejacych zasobow IPC utworzonych przez Dyrektora
ZasobyKucharz podlacz_ipc()
{
    ZasobyKucharz ipc;
    ipc.shm_id = shmget(generuj_klucz(FTOK_SHM), sizeof(PamiecDzielona), 0600);
    sprawdz_blad(ipc.shm_id, "shmget kucharz");
    void *wsk = shmat(ipc.shm_id, nullptr, 0);
    if (wsk == reinterpret_cast<void *>(-1))
        sprawdz_blad(-1, "shmat kucharz");
    ipc.shm = static_cast<PamiecDzielona *>(wsk);
    ipc.sem_id = semget(generuj_klucz(FTOK_SEM), LICZBA_SEMAFOROW, 0600);
    if (ipc.sem_id == -1)
    {
        perror("semget kucharz");
        odlacz_ipc(ipc);
        exit(EXIT_FAILURE);
    }
    ipc.msg_kucharz_id = msgget(generuj_klucz(FTOK_MSG_KUCHARZ), 0600);
    if (ipc.msg_kucharz_id == -1)
    {
        perror("msgget kucharz");
        odlacz_ipc(ipc);
        exit(EXIT_FAILURE);
    }
    return ipc;
}

int main()
{
    rejestruj_sygnaly();
    ZasobyKucharz ipc = podlacz_ipc();
    loguj(ipc.sem_id, ipc.shm, "KUCHARZ", "Start procesu kucharza");
    while (!g_koniec)
        pause();
    loguj(ipc.sem_id, ipc.shm, "KUCHARZ", "Koniec pracy kucharza");
    odlacz_ipc(ipc);
    return 0;
}