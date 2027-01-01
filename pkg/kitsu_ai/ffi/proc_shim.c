#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

int64_t kitsu_proc_spawn_llama(
    const char *bin_path,
    const char *model_path,
    const char *host,
    int32_t port,
    int32_t threads,
    int32_t ctx_size
) {
    if (!bin_path || !bin_path[0] || !model_path || !model_path[0]) return -1;
    if (threads < 1) threads = 1;
    if (threads > 3) threads = 3;
    if (ctx_size < 256) ctx_size = 256;
    if (ctx_size > 8192) ctx_size = 8192;

    char port_s[16], thr_s[16], ctx_s[16];
    snprintf(port_s, sizeof(port_s), "%d", port);
    snprintf(thr_s, sizeof(thr_s), "%d", threads);
    snprintf(ctx_s, sizeof(ctx_s), "%d", ctx_size);

    pid_t parent_pid = getpid();
    pid_t pid = fork();
    if (pid == 0) {
        sigset_t empty;
        sigemptyset(&empty);
        sigprocmask(SIG_SETMASK, &empty, NULL);
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (getppid() != parent_pid) {
            _exit(1);
        }
        setpriority(PRIO_PROCESS, 0, 15);

        int devnull = open("/dev/null", O_WRONLY | O_CLOEXEC);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > STDERR_FILENO) close(devnull);
        }

        char *const argv[] = {
            (char *)bin_path,
            "-m", (char *)model_path,
            "--host", (char *)(host && host[0] ? host : "127.0.0.1"),
            "--port", port_s,
            "-c", ctx_s,
            "-t", thr_s,
            "-tb", thr_s,
            "-b", "256",
            "-ub", "128",
            "-np", "1",
            "--reasoning", "off",
            "--reasoning-budget", "0",
            "--no-warmup",
            NULL
        };
        execvp(bin_path, argv);
        _exit(127);
    }
    return (pid > 0) ? (int64_t)pid : -1;
}

int32_t kitsu_proc_is_alive(int64_t pid) {
    if (pid <= 0) return 0;
    int st = 0;
    pid_t r = waitpid((pid_t)pid, &st, WNOHANG);
    return (r == 0) ? 1 : 0;
}

void kitsu_proc_kill(int64_t pid) {
    if (pid <= 0) return;
    kill((pid_t)pid, SIGTERM);
    int st = 0;
    waitpid((pid_t)pid, &st, WNOHANG);
}
