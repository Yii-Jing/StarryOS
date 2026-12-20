#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

#define CAPACITY 65536
#define FILL (CAPACITY - 20)
#define SIZE 64

static char buf[FILL + 2 * SIZE];

static void handle_signal(int sig)
{
    (void)sig;
}

// 用单独的管道通知父进程。
static int start_writer(int fd[], int notify[], char letter, int expected)
{
    if (pipe(notify) < 0)
        exit(1);
    int pid = fork();
    if (pid < 0)
        exit(1);
    if (pid == 0) {
        close(fd[0]);
        close(notify[0]);
        struct sigaction action = {0};
        action.sa_handler = handle_signal;
        sigemptyset(&action.sa_mask);
        if (sigaction(SIGUSR1, &action, NULL) < 0)
            _exit(1);

        char msg[SIZE];
        memset(msg, letter, SIZE);
        // r 表示子进程已准备写入。
        if (write(notify[1], "r", 1) != 1)
            _exit(1);

        errno = 0;
        int n = write(fd[1], msg, SIZE);
        int err = errno;
        printf("combined: writer=%c returned=%d errno=%d\n", letter, n, err);
        fflush(stdout);
        // d 表示 write 已经返回。
        if (write(notify[1], "d", 1) != 1)
            _exit(1);
        if (expected == -1 && err != EINTR)
            _exit(1);
        _exit(n != expected);
    }

    close(notify[1]);
    char ready;
    if (read(notify[0], &ready, 1) != 1)
        exit(1);
    return pid;
}

static int has_result(int notify, int timeout)
{
    struct pollfd event = {0};
    event.fd = notify;
    event.events = POLLIN;
    int done = poll(&event, 1, timeout);
    if (done < 0)
        exit(1);
    return done;
}

static int wait_writer(int pid, int notify)
{
    // 超时后回收仍在等待的子进程。
    int done = has_result(notify, 300);
    if (done == 0) {
        printf("combined: timeout=300ms\n");
        kill(pid, SIGKILL);
    }
    int status;
    if (waitpid(pid, &status, 0) != pid)
        exit(1);
    close(notify);
    return done > 0 && status == 0;
}

static void prepare(int fd[])
{
    if (pipe(fd) < 0 || fcntl(fd[1], F_GETPIPE_SZ) != CAPACITY)
        exit(1);
    // 只留 20 字节给写端。
    memset(buf, 0, sizeof(buf));
    if (write(fd[1], buf, FILL) != FILL)
        exit(1);
}

// 查询字节数不会唤醒写进程。
static int queued(int fd)
{
    int n;
    if (ioctl(fd, FIONREAD, &n) < 0)
        exit(1);
    return n;
}

static int writers_resize(void)
{
    int fd[2], a[2], b[2];
    prepare(fd);
    int pid_a = start_writer(fd, a, 'A', SIZE);
    int pid_b = start_writer(fd, b, 'B', SIZE);

    // 扩容前不应写入任何消息片段。
    int early = has_result(a[0], 20) || has_result(b[0], 0);
    int before = queued(fd[0]);
    if (fcntl(fd[1], F_SETPIPE_SZ, 2 * CAPACITY) < 0)
        exit(1);
    if (fcntl(fd[1], F_GETPIPE_SZ) != 2 * CAPACITY)
        exit(1);

    // 等两个写进程返回后再读取测试管道。
    int ok_a = wait_writer(pid_a, a[0]);
    int ok_b = wait_writer(pid_b, b[0]);
    int after = queued(fd[0]);
    printf("combined: resize before=%d after=%d\n", before, after);
    close(fd[1]);

    if (early || !ok_a || !ok_b || before != FILL || after != sizeof(buf)) {
        close(fd[0]);
        return 0;
    }
    int total = 0;
    while (total < after) {
        int n = read(fd[0], buf + total, after - total);
        if (n <= 0)
            exit(1);
        total += n;
    }
    close(fd[0]);

    // 允许 A 在前或 B 在前。
    char *msg = buf + FILL;
    printf("combined: messages=%.*s\n", 2 * SIZE, msg);
    for (int i = 0; i < SIZE; i++) {
        if (msg[i] != msg[0] || msg[SIZE + i] != msg[SIZE])
            return 0;
    }
    return (msg[0] == 'A' && msg[SIZE] == 'B') ||
           (msg[0] == 'B' && msg[SIZE] == 'A');
}

static int small_interrupt(void)
{
    int fd[2], notify[2];
    prepare(fd);
    int pid = start_writer(fd, notify, 'I', -1);
    // 发信号前确认还没收到写入结果。
    int early = has_result(notify[0], 20);
    int before = queued(fd[0]);

    // 信号前后都不应留下部分消息。
    if (kill(pid, SIGUSR1) < 0)
        exit(1);
    int ok = wait_writer(pid, notify[0]);
    int after = queued(fd[0]);
    printf("combined: interrupt before=%d after=%d\n", before, after);
    close(fd[0]);
    close(fd[1]);
    return !early && ok && before == FILL && after == FILL;
}

int main(void)
{
    int resize = writers_resize();
    fflush(stdout);
    int interrupt = small_interrupt();
    printf("PIPE_TEST writers_resize=%d small_interrupt=%d\n", resize, interrupt);
    return !(resize && interrupt);
}
