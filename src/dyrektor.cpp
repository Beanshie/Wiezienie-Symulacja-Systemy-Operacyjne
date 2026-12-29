#include "common.h"

// Domyślne parametry symulacji nadpisywane flagami z argv
struct Konfiguracja
{
    int days = 3;
    int tick = 1000000;
    int max_inmates = MAX_WIEZNIOW;
    int test = 0; // 0 = tryb normalny, 1..5 = scenariusz testowy
};

// Konwertuje tekst z argv na int z kontrolą błędów i zakresu
int parsuj_liczbe(const char *tekst, const char *nazwa_flagi)
{
    char *koniec = nullptr;
    errno = 0; // sukces strtol() nie czyści errno
    long wartosc = strtol(tekst, &koniec, 10);

    // przepełnienie, brak cyfr lub śmieci po liczbie (np. "5a")
    if (errno != 0 || koniec == tekst || *koniec != '\0' ||
        wartosc < INT_MIN || wartosc > INT_MAX)
    {
        fprintf(stderr, "Blad: niepoprawna liczba '%s' dla parametru %s\n", tekst, nazwa_flagi);
        exit(EXIT_FAILURE);
    }
    return static_cast<int>(wartosc);
}

// Wczytuje i waliduje flagi uruchomienia (--days, --tick, --max-inmates, --test)
Konfiguracja parsuj_argumenty(int argc, char *argv[])
{
    Konfiguracja konf;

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
            i++;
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
            if (konf.test != 0) // tylko jedna flaga --test naraz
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

// Unia wymagana przez semctl() przy SETVAL (brak gotowej definicji na Linuksie)
union semun
{
    int val;
    struct semid_ds *buf;
    unsigned short *array;
};

// Identyfikatory zasobów IPC; -1 i nullptr oznaczają zasób nieutworzony lub już usunięty
struct ZasobyIPC
{
    int shm_id = -1;
    int sem_id = -1;
    int msg_kontrola_id = -1;
    int msg_magazyn_id = -1;
    int msg_kucharz_id = -1;
    PamiecDzielona *shm = nullptr;
};

// Nadaje wartość początkową wskazanemu semaforowi
void ustaw_semafor(int sem_id, int nr_semafora, int wartosc)
{
    semun arg;
    arg.val = wartosc;
    sprawdz_blad(semctl(sem_id, nr_semafora, SETVAL, arg), "semctl SETVAL");
}

// Wypełnia tablice cel na piętrach 1-3 zgodnie ze specyfikacją (pojemność i zerowa zajętość)
void inicjalizuj_cele(PamiecDzielona *shm)
{
    for (int i = 0; i < P1_LICZBA_CEL; i++)
        shm->cele_p1[i] = {(i < P1_CELE_6OS) ? 6 : 4, 0};

    for (int i = 0; i < P2_LICZBA_CEL; i++)
        shm->cele_p2[i] = {(i < P2_CELE_6OS) ? 6 : 4, 0};

    for (int i = 0; i < P3_LICZBA_CEL; i++)
        shm->cele_p3[i] = {(i < P3_CELE_2OS) ? 2 : 1, 0};
}

// Tworzy pamięć dzieloną, tablicę semaforów i 3 kolejki komunikatów z prawami 0600
ZasobyIPC inicjalizuj_ipc()
{
    ZasobyIPC ipc;
    // IPC_EXCL wymusza błąd EEXIST, jeśli w jądrze zostały stare zasoby
    constexpr int FLAGI = IPC_CREAT | IPC_EXCL | 0600;

    // 1. Pamięć dzielona
    ipc.shm_id = shmget(generuj_klucz(FTOK_SHM), sizeof(PamiecDzielona), FLAGI);
    sprawdz_blad(ipc.shm_id, "shmget");

    void *wsk = shmat(ipc.shm_id, nullptr, 0);
    if (wsk == reinterpret_cast<void *>(-1)) // shmat() zwraca (void*)-1 przy błędzie, nie nullptr
        sprawdz_blad(-1, "shmat");
    ipc.shm = static_cast<PamiecDzielona *>(wsk);

    memset(ipc.shm, 0, sizeof(PamiecDzielona));
    ipc.shm->dzien_symulacji = 1;
    ipc.shm->dzien_tygodnia = 0; // 0 = poniedziałek
    ipc.shm->godzina = 6;
    ipc.shm->minuta = 0;
    ipc.shm->symulacja_trwa = true;
    ipc.shm->pid_dyrektor = getpid();
    ipc.shm->aktywne_procesy = 1; // łącznie z Dyrektorem
    inicjalizuj_cele(ipc.shm);

    // 2. Semafory
    ipc.sem_id = semget(generuj_klucz(FTOK_SEM), LICZBA_SEMAFOROW, FLAGI);
    sprawdz_blad(ipc.sem_id, "semget");

    ustaw_semafor(ipc.sem_id, SEM_SHM, 1);                             // muteks SHM
    ustaw_semafor(ipc.sem_id, SEM_LOG, 1);                             // muteks pliku raportu
    ustaw_semafor(ipc.sem_id, SEM_SALA_WIDZEN, POJEMNOSC_SALI_WIDZEN); // limit sali widzeń
    ustaw_semafor(ipc.sem_id, SEM_TEL_P1, 1);                          // telefon piętra 1
    ustaw_semafor(ipc.sem_id, SEM_TEL_P2, 1);                          // telefon piętra 2
    ustaw_semafor(ipc.sem_id, SEM_EWAK_P2, 0);                         // bramka ewakuacji P2
    ustaw_semafor(ipc.sem_id, SEM_EWAK_P3, 0);                         // bramka ewakuacji P3

    // 3. Kolejki komunikatów
    ipc.msg_kontrola_id = msgget(generuj_klucz(FTOK_MSG_KONTROLA), FLAGI);
    sprawdz_blad(ipc.msg_kontrola_id, "msgget kontrola");

    ipc.msg_magazyn_id = msgget(generuj_klucz(FTOK_MSG_MAGAZYN), FLAGI);
    sprawdz_blad(ipc.msg_magazyn_id, "msgget magazyn");

    ipc.msg_kucharz_id = msgget(generuj_klucz(FTOK_MSG_KUCHARZ), FLAGI);
    sprawdz_blad(ipc.msg_kucharz_id, "msgget kucharz");

    return ipc;
}

// Odpina pamięć i usuwa zasoby IPC; używa perror() zamiast exit(), żeby błąd nie przerwał czyszczenia reszty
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

// Flagi ustawiane w handlerze sygnałów (volatile blokuje cachowanie, sig_atomic_t zapewnia atomowy dostęp)
volatile sig_atomic_t g_koniec_symulacji = 0;  // SIGINT
volatile sig_atomic_t g_dzieci_zakonczone = 0; // SIGCHLD
volatile sig_atomic_t g_blokada_odwiedzin = 0; // SIGUSR1
volatile sig_atomic_t g_blokada_kantyny = 0;   // SIGUSR2
volatile sig_atomic_t g_ewakuacja = 0;         // SIGRTMIN

// Handler sygnałów POSIX; musi być async-signal-safe, więc ustawia wyłącznie flagi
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
    else if (sig == SIGRTMIN) // if zamiast switch, bo SIGRTMIN nie jest stałą czasu kompilacji
        g_ewakuacja = 1;
}

// Rejestruje obsługę jednego sygnału przez sigaction()
void ustaw_handler(int sig, void (*handler)(int), int flagi = 0)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = flagi; // bez SA_RESTART, aby semop()/msgrcv() przerywały się z EINTR
    sprawdz_blad(sigaction(sig, &sa, nullptr), "sigaction");
}

// Podpina handlery dla sygnałów sterujących oraz SIGINT i SIGCHLD
void rejestruj_sygnaly()
{
    ustaw_handler(SIGINT, obsluz_sygnal);
    ustaw_handler(SIGCHLD, obsluz_sygnal, SA_NOCLDSTOP); // ignoruje zatrzymanie/wznowienie dziecka
    ustaw_handler(SIGUSR1, obsluz_sygnal);
    ustaw_handler(SIGUSR2, obsluz_sygnal);
    ustaw_handler(SIGRTMIN, obsluz_sygnal);
}

// Usuwa zakończone procesy potomne bez blokowania (ochrona przed zombie)
void zbierz_zombie()
{
    int status = 0;
    pid_t pid;
    // pętla while, bo SIGCHLD nie kolejkuje się w jądrze
    while ((pid = waitpid(-1, &status, WNOHANG)) > 0)
    {
        printf("[SIGCHLD] Zebrano potomka PID=%d\n", pid);
    }
    // ECHILD (brak dzieci) i EINTR są tu normalne
    if (pid == -1 && errno != ECHILD && errno != EINTR)
        perror("Blad waitpid");
}

// Tworzy proces potomny (fork + execl); potomek ignoruje SIGINT
pid_t uruchom_proces(const char *sciezka, const char *nazwa)
{
    pid_t pid = fork();
    sprawdz_blad(pid, "fork");

    if (pid == 0)
    {
        // SIG_IGN przetrwa exec(), własny handler zostałby zresetowany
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
        // _exit() zamiast exit(), żeby nie opróżnić drugi raz buforów stdio rodzica
        perror("execl");
        _exit(EXIT_FAILURE);
    }

    return pid;
}

// Uruchamia stałe procesy obsługi i zapisuje ich PID-y w pamięci dzielonej
void uruchom_obsluge(ZasobyIPC &ipc)
{
    ipc.shm->pid_kontrola = uruchom_proces("./bin/kontrola", "kontrola");
    ipc.shm->pid_magazyn = uruchom_proces("./bin/magazyn", "magazyn");
    ipc.shm->pid_kucharz = uruchom_proces("./bin/kucharz", "kucharz");
    ipc.shm->aktywne_procesy += 3;
}

// Podbija semafory blokujące, żeby uśpione procesy mogły wybudzić się przy zamykaniu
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
            if (errno != EIDRM && errno != EINVAL) // zignoruj, jeśli semafor już usunięto
                perror("semop odblokuj");
            break;
        }
    }
}

// Wysyla komunikat sterujacy do kolejki Kucharza bez blokowania zegara
void wyslij_do_kucharza(int msg_kucharz_id, int akcja, int nr_posilku = 0)
{
    if (msg_kucharz_id == -1)
        return;

    Komunikat msg;
    memset(&msg, 0, sizeof(msg));
    msg.mtype = MTYPE_KUCHARZ_STER;
    msg.nadawca_pid = getpid();
    msg.cel_id = nr_posilku;
    msg.typ_zdarzenia = akcja;

    while (msgsnd(msg_kucharz_id, &msg, ROZMIAR_KOMUNIKATU, IPC_NOWAIT) == -1)
    {
        if (errno == EINTR)
            continue;
        if (errno != EIDRM && errno != EINVAL)
            perror("msgsnd do kucharza");
        break;
    }
}

// Wysyla komunikat sterujacy do kolejki Magazynu bez blokowania Dyrektora
void wyslij_do_magazynu(int msg_magazyn_id, int akcja)
{
    if (msg_magazyn_id == -1)
        return;

    Komunikat msg;
    memset(&msg, 0, sizeof(msg));
    msg.mtype = MTYPE_MAGAZYN_STER;
    msg.nadawca_pid = getpid();
    msg.typ_zdarzenia = akcja;

    while (msgsnd(msg_magazyn_id, &msg, ROZMIAR_KOMUNIKATU, IPC_NOWAIT) == -1)
    {
        if (errno == EINTR)
            continue;
        if (errno != EIDRM && errno != EINVAL)
            perror("msgsnd do magazynu");
        break;
    }
}

// Wysyla komunikat sterujacy do kolejki Kontroli bez blokowania Dyrektora
void wyslij_do_kontroli(int msg_kontrola_id, int akcja)
{
    if (msg_kontrola_id == -1)
        return;

    Komunikat msg;
    memset(&msg, 0, sizeof(msg));
    msg.mtype = MTYPE_KONTROLA_STER;
    msg.nadawca_pid = getpid();
    msg.typ_zdarzenia = akcja;

    while (msgsnd(msg_kontrola_id, &msg, ROZMIAR_KOMUNIKATU, IPC_NOWAIT) == -1)
    {
        if (errno == EINTR)
            continue;
        if (errno != EIDRM && errno != EINVAL)
            perror("msgsnd do kontroli");
        break;
    }
}

// Zamyka symulację w bezpiecznej kolejności: flaga końca, wybudzenie, SIGTERM, waitpid, usunięcie IPC
void cleanup(ZasobyIPC &ipc)
{
    if (ipc.shm != nullptr && ipc.shm != reinterpret_cast<PamiecDzielona *>(-1))
    {
        // celowo bez SEM_SHM, żeby nie zawisnąć przy awaryjnym zamykaniu
        ipc.shm->symulacja_trwa = false;
        odblokuj_semafory(ipc.sem_id);
        wyslij_do_kucharza(ipc.msg_kucharz_id, KUCHARZ_ZAMKNIJ);
        wyslij_do_magazynu(ipc.msg_magazyn_id, MAGAZYN_ZAMKNIJ);
        wyslij_do_kontroli(ipc.msg_kontrola_id, KONTROLA_ZAMKNIJ);

        pid_t obsluga[] = {ipc.shm->pid_kontrola, ipc.shm->pid_magazyn, ipc.shm->pid_kucharz};
        for (pid_t pid : obsluga)
        {
            // bez pid > 0: kill(0, ...) lub kill(-1, ...) trafiłby też w inne procesy
            if (pid > 0 && kill(pid, SIGTERM) == -1 && errno != ESRCH)
                perror("kill SIGTERM");
        }
    }

    int status = 0;
    pid_t pid;
    // blokujące zebranie wszystkich pozostałych dzieci przed usunięciem IPC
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

// Blokuje (delta = -1) lub odblokowuje (delta = 1) SEM_SHM z ponawianiem po EINTR
bool zmien_sem_shm(int sem_id, short delta)
{
    struct sembuf op;
    op.sem_num = static_cast<unsigned short>(SEM_SHM);
    op.sem_op = delta;
    op.sem_flg = 0;

    while (semop(sem_id, &op, 1) == -1)
    {
        if (errno == EINTR)
            continue;
        perror("semop SEM_SHM");
        return false;
    }
    return true;
}

// Reaguje na flagi ustawione w handlerze sygnalow
void obsluz_flagi_sygnalow(ZasobyIPC &ipc)
{
    if (g_blokada_odwiedzin)
    {
        g_blokada_odwiedzin = 0;
        pid_t pid_kontr = -1;
        if (zmien_sem_shm(ipc.sem_id, -1))
        {
            ipc.shm->blokada_odwiedzin = true;
            pid_kontr = ipc.shm->pid_kontrola;
            zmien_sem_shm(ipc.sem_id, 1);
        }
        // Bez pid > 0 kill() moglby trafic w cala grupe procesow
        if (pid_kontr > 0 && kill(pid_kontr, SIGUSR1) == -1 && errno != ESRCH)
            perror("kill SIGUSR1 kontrola");
        loguj(ipc.sem_id, ipc.shm, "DYREKTOR", "SIGUSR1: przekazano blokade odwiedzin do kontroli");
    }
    if (g_blokada_kantyny)
    {
        g_blokada_kantyny = 0;
        pid_t pid_mag = -1;
        if (zmien_sem_shm(ipc.sem_id, -1))
        {
            ipc.shm->blokada_kantyny = true;
            pid_mag = ipc.shm->pid_magazyn;
            zmien_sem_shm(ipc.sem_id, 1);
        }
        // Bez pid > 0 kill() moglby trafic w cala grupe procesow
        if (pid_mag > 0 && kill(pid_mag, SIGUSR2) == -1 && errno != ESRCH)
            perror("kill SIGUSR2 magazyn");
        loguj(ipc.sem_id, ipc.shm, "DYREKTOR", "SIGUSR2: przekazano blokade kantyny do magazynu");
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
}

// Spi przez jeden tick (nanosleep); po sygnale obsluguje flagi i dosypia reszte czasu
bool czekaj_tick(int tick_us, ZasobyIPC &ipc)
{
    struct timespec req, rem;
    // rozbicie na sekundy i nanosekundy, bo tv_nsec musi byc < 1e9 (domyslny tick = 1e6 us)
    req.tv_sec = tick_us / 1000000;
    req.tv_nsec = (tick_us % 1000000) * 1000L;

    while (nanosleep(&req, &rem) == -1)
    {
        if (errno != EINTR)
        {
            perror("nanosleep");
            return false;
        }
        obsluz_flagi_sygnalow(ipc);
        if (g_koniec_symulacji)
            return false;
        req = rem;
    }
    return true;
}

// Przesuwa zegar wirtualny w pamieci dzielonej o 10 minut pod ochrona SEM_SHM
bool przesun_zegar(ZasobyIPC &ipc, int &dzien, int &dzien_tyg, int &godz, int &min)
{
    if (!zmien_sem_shm(ipc.sem_id, -1))
        return false;

    ipc.shm->minuta += 10;
    if (ipc.shm->minuta >= 60)
    {
        ipc.shm->minuta = 0;
        ipc.shm->godzina++;
        if (ipc.shm->godzina >= 24)
        {
            ipc.shm->godzina = 0;
            ipc.shm->dzien_symulacji++;
            ipc.shm->dzien_tygodnia = (ipc.shm->dzien_tygodnia + 1) % 7;
        }
    }

    dzien = ipc.shm->dzien_symulacji;
    dzien_tyg = ipc.shm->dzien_tygodnia;
    godz = ipc.shm->godzina;
    min = ipc.shm->minuta;

    return zmien_sem_shm(ipc.sem_id, 1);
}

// Glowna petla czasu symulacji: apel poranny (06:00), wieczorny (22:00) i koniec po konf.days
void petla_czasu(ZasobyIPC &ipc, const Konfiguracja &konf)
{
    static const char *DNI_TYG[7] = {"Pon", "Wt", "Sr", "Czw", "Pt", "Sob", "Nd"};

    int dzien = 1;
    int dzien_tyg = 0;
    int godz = 6;
    int min = 0;

    loguj(ipc.sem_id, ipc.shm, "DYREKTOR", "Apel poranny (dzien %d, %s %02d:%02d)",
          dzien, DNI_TYG[dzien_tyg], godz, min);
    printf("[ZEGAR] Dzien %d (%s) %02d:%02d - apel poranny\n",
           dzien, DNI_TYG[dzien_tyg], godz, min);

    while (!g_koniec_symulacji)
    {
        obsluz_flagi_sygnalow(ipc);
        if (g_koniec_symulacji)
            break;

        if (!czekaj_tick(konf.tick, ipc))
            break;

        if (!przesun_zegar(ipc, dzien, dzien_tyg, godz, min))
            break;

        if (godz == 6 && min == 0)
        {
            loguj(ipc.sem_id, ipc.shm, "DYREKTOR", "Apel poranny (dzien %d, %s %02d:%02d)",
                  dzien, DNI_TYG[dzien_tyg], godz, min);
            printf("[ZEGAR] Dzien %d (%s) %02d:%02d - apel poranny\n",
                   dzien, DNI_TYG[dzien_tyg], godz, min);
        }
        else if (godz == 22 && min == 0)
        {
            loguj(ipc.sem_id, ipc.shm, "DYREKTOR", "Apel wieczorny (dzien %d, %s %02d:%02d)",
                  dzien, DNI_TYG[dzien_tyg], godz, min);
            printf("[ZEGAR] Dzien %d (%s) %02d:%02d - apel wieczorny\n",
                   dzien, DNI_TYG[dzien_tyg], godz, min);

            if (dzien >= konf.days)
                break;
        }
        else if (min == 0)
        {
            printf("[ZEGAR] Dzien %d (%s) %02d:%02d\n",
                   dzien, DNI_TYG[dzien_tyg], godz, min);
        }

        if (godz == 7 && min == 0)
            wyslij_do_kucharza(ipc.msg_kucharz_id, KUCHARZ_START_POSILKU, 1);
        else if (godz == 7 && min == 30)
            wyslij_do_kucharza(ipc.msg_kucharz_id, KUCHARZ_KONIEC_POSILKU, 1);
        else if (godz == 13 && min == 0)
            wyslij_do_kucharza(ipc.msg_kucharz_id, KUCHARZ_START_POSILKU, 2);
        else if (godz == 13 && min == 30)
            wyslij_do_kucharza(ipc.msg_kucharz_id, KUCHARZ_KONIEC_POSILKU, 2);
        else if (godz == 18 && min == 0)
            wyslij_do_kucharza(ipc.msg_kucharz_id, KUCHARZ_START_POSILKU, 3);
        else if (godz == 18 && min == 30)
            wyslij_do_kucharza(ipc.msg_kucharz_id, KUCHARZ_KONIEC_POSILKU, 3);
    }
}

// Punkt wejscia Dyrektora
int main(int argc, char *argv[])
{
    Konfiguracja konf = parsuj_argumenty(argc, argv);
    rejestruj_sygnaly();
    ZasobyIPC ipc = inicjalizuj_ipc();

    loguj(ipc.sem_id, ipc.shm, "DYREKTOR",
          "Start IPC (days=%d, tick=%d, max_inmates=%d, test=%d)",
          konf.days, konf.tick, konf.max_inmates, konf.test);

    uruchom_obsluge(ipc);

    printf("Dyrektor PID=%d | kontrola=%d magazyn=%d kucharz=%d | days=%d tick=%d\n",
           getpid(), ipc.shm->pid_kontrola, ipc.shm->pid_magazyn,
           ipc.shm->pid_kucharz, konf.days, konf.tick);

    petla_czasu(ipc, konf);

    loguj(ipc.sem_id, ipc.shm, "DYREKTOR", "Zamykanie i usuwanie zasobow IPC (%s)",
          g_koniec_symulacji ? "SIGINT" : "koniec czasu");
    cleanup(ipc);
    printf("Po cleanup: shm_id=%d sem_id=%d\n", ipc.shm_id, ipc.sem_id);
    return 0;
}