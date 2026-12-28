#include "common.h"

// Domyślne ustawienia symulacji (używane, gdy flaga nie została podana)
struct Konfiguracja
{
    int days = 3;
    int tick = 1000000;
    int max_inmates = MAX_WIEZNIOW;
    int test = 0; // 0 = tryb normalny, 1..5 = scenariusz testowy
};

// Bezpieczna konwersja C-stringa z argv na int (wyłapuje śmieci i przepełnienia)
int parsuj_liczbe(const char *tekst, const char *nazwa_flagi)
{
    char *koniec = nullptr;
    errno = 0;                                 // reset przed strtol, bo sukces nie czyści errno
    long wartosc = strtol(tekst, &koniec, 10); // podstawa 10 = system dziesiętny

    // Błąd: poza zakresem long/int, brak cyfr (np. "abc" / "") lub śmieci po liczbie (np. "5a")
    if (errno != 0 || koniec == tekst || *koniec != '\0' ||
        wartosc < INT_MIN || wartosc > INT_MAX)
    {
        fprintf(stderr, "Blad: niepoprawna liczba '%s' dla parametru %s\n", tekst, nazwa_flagi);
        exit(EXIT_FAILURE);
    }
    return static_cast<int>(wartosc);
}

// Wczytuje i waliduje argumenty linii poleceń
Konfiguracja parsuj_argumenty(int argc, char *argv[])
{
    Konfiguracja konf;

    // Start od i = 1, bo argv[0] to nazwa samego programu
    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "--days") == 0)
        {
            if (i + 1 >= argc)
            {
                fprintf(stderr, "Blad: brak wartosci po fladze --days\n");
                exit(EXIT_FAILURE);
            }
            konf.days = parsuj_liczbe(argv[i + 1], "--days");
            if (konf.days < 1)
            {
                fprintf(stderr, "Blad: --days musi byc >= 1\n");
                exit(EXIT_FAILURE);
            }
            i++; // pomijamy wczytaną wartość w kolejnym obrocie pętli
        }
        else if (strcmp(argv[i], "--tick") == 0)
        {
            if (i + 1 >= argc)
            {
                fprintf(stderr, "Blad: brak wartosci po fladze --tick\n");
                exit(EXIT_FAILURE);
            }
            konf.tick = parsuj_liczbe(argv[i + 1], "--tick");
            if (konf.tick < 1000)
            {
                fprintf(stderr, "Blad: --tick musi byc >= 1000 us\n");
                exit(EXIT_FAILURE);
            }
            i++;
        }
        else if (strcmp(argv[i], "--max-inmates") == 0)
        {
            if (i + 1 >= argc)
            {
                fprintf(stderr, "Blad: brak wartosci po fladze --max-inmates\n");
                exit(EXIT_FAILURE);
            }
            konf.max_inmates = parsuj_liczbe(argv[i + 1], "--max-inmates");
            if (konf.max_inmates < 1 || konf.max_inmates > MAX_WIEZNIOW)
            {
                fprintf(stderr, "Blad: --max-inmates musi byc w zakresie 1..%d\n", MAX_WIEZNIOW);
                exit(EXIT_FAILURE);
            }
            i++;
        }
        else if (strcmp(argv[i], "--test") == 0)
        {
            if (i + 1 >= argc)
            {
                fprintf(stderr, "Blad: brak wartosci po fladze --test\n");
                exit(EXIT_FAILURE);
            }
            if (konf.test != 0) // blokada podania np. --test 1 --test 2 naraz
            {
                fprintf(stderr, "Blad: mozna podac tylko jeden parametr --test\n");
                exit(EXIT_FAILURE);
            }
            konf.test = parsuj_liczbe(argv[i + 1], "--test");
            if (konf.test < 1 || konf.test > 5)
            {
                fprintf(stderr, "Blad: --test musi byc w zakresie 1..5\n");
                exit(EXIT_FAILURE);
            }
            i++;
        }
        else
        {
            fprintf(stderr, "Blad: nieznana flaga '%s'\n", argv[i]);
            exit(EXIT_FAILURE);
        }
    }

    return konf;
}

// Deklaracja senum (na Linuxie nie ma gotowej takiej unii)
union semun
{
    int val;
    struct semid_ds *buf;
    unsigned short *array;
};

// Paczka identyfikatorów IPC; domyślnie -1 oznacza „jeszcze nie utworzono”
struct ZasobyIPC
{
    int shm_id = -1;
    int sem_id = -1;
    int msg_kontrola_id = -1;
    int msg_magazyn_id = -1;
    int msg_kucharz_id = -1;
    PamiecDzielona *shm = nullptr;
};

// Pomocnicza funkcja do nadawania wartości startowej jednemu semaforowi
void ustaw_semafor(int sem_id, int nr_semafora, int wartosc)
{
    semun arg;
    arg.val = wartosc;
    sprawdz_blad(semctl(sem_id, nr_semafora, SETVAL, arg), "semctl SETVAL");
}

// Wypełnia tablice cel zgodnie ze specyfikacją:
// piętra 1 i 2: najpierw 6-os., potem 4-os.; piętro 3: najpierw 2-os., potem 1-os.
void inicjalizuj_cele(PamiecDzielona *shm)
{
    for (int i = 0; i < P1_LICZBA_CEL; i++)
        shm->cele_p1[i] = {(i < P1_CELE_6OS) ? 6 : 4, 0};

    for (int i = 0; i < P2_LICZBA_CEL; i++)
        shm->cele_p2[i] = {(i < P2_CELE_6OS) ? 6 : 4, 0};

    for (int i = 0; i < P3_LICZBA_CEL; i++)
        shm->cele_p3[i] = {(i < P3_CELE_2OS) ? 2 : 1, 0};
}

// Tworzy i konfiguruje wszystkie zasoby IPC w jądrze
ZasobyIPC inicjalizuj_ipc()
{
    ZasobyIPC ipc;
    // IPC_CREAT | IPC_EXCL: utwórz nowe zasoby; jeśli stare zostały w jądrze -> błąd EEXIST
    // 0600: dostęp wyłącznie dla właściciela
    constexpr int FLAGI = IPC_CREAT | IPC_EXCL | 0600;

    // 1. Pamięć dzielona: utwórz segment i podepnij go do pamięci Dyrektora
    ipc.shm_id = shmget(generuj_klucz(FTOK_SHM), sizeof(PamiecDzielona), FLAGI);
    sprawdz_blad(ipc.shm_id, "shmget");

    void *wsk = shmat(ipc.shm_id, nullptr, 0);
    if (wsk == reinterpret_cast<void *>(-1)) // shmat zwraca (void*)-1 przy błędzie, nie nullptr
        sprawdz_blad(-1, "shmat");
    ipc.shm = static_cast<PamiecDzielona *>(wsk);

    // Wyzeruj cały segment (zeruje zajętość cel, flagi, tablicę wiezniowie[])
    memset(ipc.shm, 0, sizeof(PamiecDzielona));
    ipc.shm->dzien_symulacji = 1;
    ipc.shm->dzien_tygodnia = 0; // 0 = Poniedziałek
    ipc.shm->godzina = 6;        // start w dniu 1 o 06:00 (apel poranny)
    ipc.shm->minuta = 0;
    ipc.shm->symulacja_trwa = true;
    ipc.shm->pid_dyrektor = getpid();
    ipc.shm->aktywne_procesy = 1; // liczymy samego Dyrektora
    inicjalizuj_cele(ipc.shm);

    // 2. Tablica 7 semaforów + wartości początkowe
    ipc.sem_id = semget(generuj_klucz(FTOK_SEM), LICZBA_SEMAFOROW, FLAGI);
    sprawdz_blad(ipc.sem_id, "semget");

    ustaw_semafor(ipc.sem_id, SEM_SHM, 1);                             // muteks pamięci dzielonej
    ustaw_semafor(ipc.sem_id, SEM_LOG, 1);                             // muteks pliku raportu
    ustaw_semafor(ipc.sem_id, SEM_SALA_WIDZEN, POJEMNOSC_SALI_WIDZEN); // 10 miejsc w sali widzeń
    ustaw_semafor(ipc.sem_id, SEM_TEL_P1, 1);                          // 1 telefon na 1. piętrze
    ustaw_semafor(ipc.sem_id, SEM_TEL_P2, 1);                          // 1 telefon na 2. piętrze
    ustaw_semafor(ipc.sem_id, SEM_EWAK_P2, 0);                         // zamknięta bramka ewakuacji 2. piętra
    ustaw_semafor(ipc.sem_id, SEM_EWAK_P3, 0);                         // zamknięta bramka ewakuacji 3. piętra

    // 3. Trzy kolejki komunikatów
    ipc.msg_kontrola_id = msgget(generuj_klucz(FTOK_MSG_KONTROLA), FLAGI);
    sprawdz_blad(ipc.msg_kontrola_id, "msgget kontrola");

    ipc.msg_magazyn_id = msgget(generuj_klucz(FTOK_MSG_MAGAZYN), FLAGI);
    sprawdz_blad(ipc.msg_magazyn_id, "msgget magazyn");

    ipc.msg_kucharz_id = msgget(generuj_klucz(FTOK_MSG_KUCHARZ), FLAGI);
    sprawdz_blad(ipc.msg_kucharz_id, "msgget kucharz");

    return ipc;
}

// Bezpieczne sprzątanie: nie używamy sprawdz_blad (exit), żeby błąd w 1 kroku nie zablokował reszty
void sprzataj_ipc(ZasobyIPC &ipc)
{
    if (ipc.shm != nullptr && ipc.shm != reinterpret_cast<PamiecDzielona *>(-1))
    {
        if (shmdt(ipc.shm) == -1)
            perror("Blad shmdt");
        ipc.shm = nullptr;
    }
    if (ipc.shm_id != -1)
    {
        if (shmctl(ipc.shm_id, IPC_RMID, nullptr) == -1)
            perror("Blad shmctl IPC_RMID");
        ipc.shm_id = -1;
    }
    if (ipc.sem_id != -1)
    {
        if (semctl(ipc.sem_id, 0, IPC_RMID) == -1)
            perror("Blad semctl IPC_RMID");
        ipc.sem_id = -1;
    }
    if (ipc.msg_kontrola_id != -1)
    {
        if (msgctl(ipc.msg_kontrola_id, IPC_RMID, nullptr) == -1)
            perror("Blad msgctl kontrola IPC_RMID");
        ipc.msg_kontrola_id = -1;
    }
    if (ipc.msg_magazyn_id != -1)
    {
        if (msgctl(ipc.msg_magazyn_id, IPC_RMID, nullptr) == -1)
            perror("Blad msgctl magazyn IPC_RMID");
        ipc.msg_magazyn_id = -1;
    }
    if (ipc.msg_kucharz_id != -1)
    {
        if (msgctl(ipc.msg_kucharz_id, IPC_RMID, nullptr) == -1)
            perror("Blad msgctl kucharz IPC_RMID");
        ipc.msg_kucharz_id = -1;
    }
}

// Flagi ustawiane wyłącznie w handlerze:
// volatile - kompilator nie może cachować wartości w rejestrze CPU (zawsze czyta z RAMu)
// sig_atomic_t - odczyt/zapis typu jest niepodzielny względem przerwania sygnałem
volatile sig_atomic_t g_koniec_symulacji = 0;  // SIGINT
volatile sig_atomic_t g_dzieci_zakonczone = 0; // SIGCHLD
volatile sig_atomic_t g_blokada_odwiedzin = 0; // SIGUSR1
volatile sig_atomic_t g_blokada_kantyny = 0;   // SIGUSR2
volatile sig_atomic_t g_ewakuacja = 0;         // SIGRTMIN

// Handler musi być async-signal-safe
void obsluz_sygnal(int sig)
{
    if (sig == SIGINT)
        g_koniec_symulacji = 1;
    else if (sig == SIGCHLD)
        g_dzieci_zakonczone = 1;
    else if (sig == SIGUSR1)
        g_blokada_odwiedzin = 1;
    else if (sig == SIGUSR2)
        g_blokada_kantyny = 1;
    else if (sig == SIGRTMIN) // if zamiast switch — na Linuksie SIGRTMIN nie jest stałą czasu kompilacji
        g_ewakuacja = 1;
}

// Rejestruje jeden sygnał przez sigaction() (bezpieczniejsze i przenośniejsze niż signal())
void ustaw_handler(int sig, void (*handler)(int), int flagi = 0)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handler;
    sigemptyset(&sa.sa_mask); // brak dodatkowych sygnałów blokowanych w trakcie handlera
    sa.sa_flags = flagi;      // BEZ SA_RESTART -> semop()/msgrcv() przerwą sen z EINTR
    sprawdz_blad(sigaction(sig, &sa, nullptr), "sigaction");
}

void rejestruj_sygnaly()
{
    ustaw_handler(SIGINT, obsluz_sygnal);
    // SA_NOCLDSTOP: brak SIGCHLD przy zwykłym zatrzymaniu/wznowieniu dziecka (tylko przy zakończeniu)
    ustaw_handler(SIGCHLD, obsluz_sygnal, SA_NOCLDSTOP);
    ustaw_handler(SIGUSR1, obsluz_sygnal);
    ustaw_handler(SIGUSR2, obsluz_sygnal);
    ustaw_handler(SIGRTMIN, obsluz_sygnal);
}

// Zbiera wszystkie zakończone procesy potomne bez blokowania
void zbierz_zombie()
{
    int status = 0;
    pid_t pid;
    // Pętla while — zwykłe sygnały (jak SIGCHLD) nie kolejkują się w jądrze!
    while ((pid = waitpid(-1, &status, WNOHANG)) > 0)
    {
        printf("[SIGCHLD] Zebrano potomka PID=%d\n", pid);
    }
    // ECHILD (brak potomków) i EINTR (przerwanie) to normalne stany, nie błąd
    if (pid == -1 && errno != ECHILD && errno != EINTR)
        perror("Blad waitpid");
}

pid_t uruchom_proces(const char *sciezka, const char *nazwa)
{
    pid_t pid = fork();
    sprawdz_blad(pid, "fork");

    if (pid == 0)
    {
        // SIG_IGN dla SIGINT przetrwa exec(), Ctrl+C obsluzy tylko dyrektor
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_handler = SIG_IGN;
        sigemptyset(&sa.sa_mask);
        if (sigaction(SIGINT, &sa, nullptr) == -1)
        {
            perror("sigaction dziecko");
            _exit(EXIT_FAILURE);
        }

        execl(sciezka, nazwa, static_cast<char *>(nullptr));
        // tutaj dojdzie tylko przy bledzie exec
        perror("execl");
        _exit(EXIT_FAILURE);
    }

    return pid;
}

void uruchom_obsluge(ZasobyIPC &ipc)
{
    ipc.shm->pid_kontrola = uruchom_proces("./bin/kontrola", "kontrola");
    ipc.shm->pid_magazyn = uruchom_proces("./bin/magazyn", "magazyn");
    ipc.shm->pid_kucharz = uruchom_proces("./bin/kucharz", "kucharz");
    ipc.shm->aktywne_procesy += 3;
}

void odblokuj_semafory(int sem_id)
{
    if (sem_id == -1)
        return;

    int lista[] = {SEM_SALA_WIDZEN, SEM_EWAK_P2, SEM_EWAK_P3};
    for (int nr : lista)
    {
        struct sembuf op;
        op.sem_num = static_cast<unsigned short>(nr);
        op.sem_op = MAX_WIEZNIOW;
        op.sem_flg = 0;

        while (semop(sem_id, &op, 1) == -1)
        {
            if (errno == EINTR)
                continue;
            if (errno != EIDRM && errno != EINVAL)
                perror("semop odblokuj");
            break;
        }
    }
}

void cleanup(ZasobyIPC &ipc)
{
    if (ipc.shm != nullptr && ipc.shm != reinterpret_cast<PamiecDzielona *>(-1))
    {
        ipc.shm->symulacja_trwa = false;
        odblokuj_semafory(ipc.sem_id);

        pid_t obsluga[] = {ipc.shm->pid_kontrola, ipc.shm->pid_magazyn, ipc.shm->pid_kucharz};
        for (pid_t pid : obsluga)
        {
            // bez pid > 0: kill(0, ...) lub kill(-1, ...) zabije tez dyrektora / inne procesy
            if (pid > 0 && kill(pid, SIGTERM) == -1 && errno != ESRCH)
                perror("kill SIGTERM");
        }
    }

    int status = 0;
    pid_t pid;
    while (true)
    {
        pid = waitpid(-1, &status, 0);
        if (pid > 0)
            printf("Zebrano potomka PID=%d\n", pid);
        else if (pid == -1 && errno == EINTR)
            continue;
        else
            break;
    }
    if (pid == -1 && errno != ECHILD)
        perror("waitpid cleanup");

    sprzataj_ipc(ipc);
}

int main(int argc, char *argv[])
{
    Konfiguracja konf = parsuj_argumenty(argc, argv);
    rejestruj_sygnaly();
    ZasobyIPC ipc = inicjalizuj_ipc();

    loguj(ipc.sem_id, ipc.shm, "DYREKTOR",
          "Start IPC (days=%d, tick=%d, max_inmates=%d, test=%d)",
          konf.days, konf.tick, konf.max_inmates, konf.test);

    uruchom_obsluge(ipc);

    printf("Dyrektor PID=%d | kontrola=%d magazyn=%d kucharz=%d | aktywne=%d\n",
           getpid(), ipc.shm->pid_kontrola, ipc.shm->pid_magazyn,
           ipc.shm->pid_kucharz, ipc.shm->aktywne_procesy);

    // petla testowa
    while (!g_koniec_symulacji)
    {
        if (g_blokada_odwiedzin)
        {
            g_blokada_odwiedzin = 0;
            printf("Flaga: SIGUSR1\n");
        }
        if (g_blokada_kantyny)
        {
            g_blokada_kantyny = 0;
            printf("Flaga: SIGUSR2\n");
        }
        if (g_ewakuacja)
        {
            g_ewakuacja = 0;
            printf("Flaga: SIGRTMIN\n");
        }
        if (g_dzieci_zakonczone)
        {
            g_dzieci_zakonczone = 0;
            zbierz_zombie();
        }

        if (!g_koniec_symulacji && !g_blokada_odwiedzin && !g_blokada_kantyny &&
            !g_ewakuacja && !g_dzieci_zakonczone)
            pause();
    }

    loguj(ipc.sem_id, ipc.shm, "DYREKTOR", "Zamykanie i usuwanie zasobow IPC (SIGINT)");
    cleanup(ipc);
    printf("Po cleanup: shm_id=%d sem_id=%d\n", ipc.shm_id, ipc.sem_id);
    return 0;
}