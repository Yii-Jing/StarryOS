#define _GNU_SOURCE
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

#define CAPACITY 65536
static char buf[98304];

enum stop_reason { BEFORE_WRITE, AFTER_WRITE, CLOSE_READER };

// 捕获信号以打断阻塞的写入。
static void handle_signal(int sig)
{
    (void)sig;
}

static int interrupt_test(enum stop_reason reason)
{
    int fd[2], ready[2];
    if (pipe(fd) < 0 || pipe(ready) < 0)
        exit(1);

    // 只有第一种情况需要父进程提前填满管道。
    if (reason == BEFORE_WRITE) {
        if (write(fd[1], buf, CAPACITY) != CAPACITY)
            exit(1);
    }

    int pid = fork();
    if (pid < 0)
        exit(1);
    if (pid == 0) {
        close(fd[0]);
        close(ready[0]);

        // 不让系统自动重启 write。
        struct sigaction action = {0};
        action.sa_handler = handle_signal;
        sigemptyset(&action.sa_mask);
        if (sigaction(SIGUSR1, &action, NULL) < 0)
            _exit(1);
        // 忽略 SIGPIPE 以检查写入返回值。
        if (signal(SIGPIPE, SIG_IGN) == SIG_ERR)
            _exit(1);
        if (write(ready[1], "r", 1) != 1)
            _exit(1);

        // 向 64 KB 的管道写入 96 KB。
        errno = 0;
        int n = write(fd[1], buf, sizeof(buf));
        int err = errno;
        printf("interrupt: returned=%d errno=%d\n", n, err);
        fflush(stdout);

        // 只有尚未写入时才应返回 EINTR。
        if (reason == BEFORE_WRITE) {
            if (n == -1 && err == EINTR)
                _exit(0);
        } else if (n == CAPACITY) {
            _exit(0);
        }
        _exit(1);
    }

    // 等子进程设好信号处理函数后再继续。
    close(fd[1]);
    close(ready[1]);
    char token;
    if (read(ready[0], &token, 1) != 1)
        exit(1);
    close(ready[0]);

    // 用 FIONREAD 判断管道是否写满。
    int queued = 0;
    for (int i = 0; i < 100; i++) {
        usleep(1000);
        if (ioctl(fd[0], FIONREAD, &queued) < 0)
            exit(1);
        if (queued == CAPACITY)
            break;
    }
    if (queued != CAPACITY)
        exit(1);

    const char *names[] = { "before_write", "after_write", "close_reader" };
    printf("interrupt: case=%s queued=%d\n", names[reason], queued);
    fflush(stdout);
    // 通过关闭读端或发送信号打断写入。
    if (reason == CLOSE_READER) {
        close(fd[0]);
    } else {
        if (kill(pid, SIGUSR1) < 0)
            exit(1);
    }

    int status;
    if (waitpid(pid, &status, 0) != pid)
        exit(1);
    if (reason != CLOSE_READER)
        close(fd[0]);
    return status == 0;
}

int main(void)
{
    int before = interrupt_test(BEFORE_WRITE);
    int after = interrupt_test(AFTER_WRITE);
    int closed = interrupt_test(CLOSE_READER);
    printf("PIPE_TEST before=%d after=%d closed=%d\n", before, after, closed);
    return !(before && after && closed);
}
