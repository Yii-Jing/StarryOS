#define _GNU_SOURCE
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

#define CAPACITY 65536
#define MSG_SIZE 64
static char buf[CAPACITY];

static int resize_test(void)
{
    int fd[2], notify[2];
    if (pipe(fd) < 0 || pipe(notify) < 0)
        exit(1);

    // 先填满测试管道。
    if (fcntl(fd[1], F_GETPIPE_SZ) != CAPACITY)
        exit(1);
    if (write(fd[1], buf, CAPACITY) != CAPACITY)
        exit(1);

    int pid = fork();
    if (pid < 0)
        exit(1);
    if (pid == 0) {
        close(fd[0]);
        close(notify[0]);

        // 通知父进程即将开始写入。
        if (write(notify[1], "r", 1) != 1)
            _exit(1);

        // 管道已满时这次写入会阻塞。
        int n = write(fd[1], buf, MSG_SIZE);
        if (write(notify[1], &n, sizeof(n)) != sizeof(n))
            _exit(1);
        _exit(0);
    }

    // 只读通知管道以免唤醒写端。
    close(notify[1]);
    char ready;
    if (read(notify[0], &ready, 1) != 1)
        exit(1);

    // 扩容前不应收到写入结果。
    struct pollfd event = {0};
    event.fd = notify[0];
    event.events = POLLIN;
    if (poll(&event, 1, 20) != 0)
        exit(1);

    // 将容量从 64 KB 扩到 128 KB。
    if (fcntl(fd[1], F_SETPIPE_SZ, CAPACITY * 2) < 0)
        exit(1);
    int size = fcntl(fd[1], F_GETPIPE_SZ);
    if (size != CAPACITY * 2)
        exit(1);

    // 最多等待 300 毫秒。
    int done = poll(&event, 1, 300);
    if (done < 0)
        exit(1);

    // 核对管道中实际增加的字节数。
    int queued;
    if (ioctl(fd[0], FIONREAD, &queued) < 0)
        exit(1);

    int n = 0;
    if (done == 0) {
        printf("resize: capacity=%d queued=%d timeout=300ms\n", size, queued);
        // 超时后结束仍在等待的子进程。
        if (kill(pid, SIGKILL) < 0)
            exit(1);
    } else {
        if (read(notify[0], &n, sizeof(n)) != sizeof(n))
            exit(1);
        printf("resize: capacity=%d queued=%d returned=%d\n", size, queued, n);
    }

    int status;
    if (waitpid(pid, &status, 0) != pid)
        exit(1);
    close(notify[0]);
    close(fd[0]);
    close(fd[1]);

    if (done == 0 || status != 0)
        return 0;
    return n == MSG_SIZE && queued == CAPACITY + MSG_SIZE;
}

int main(void)
{
    int resized = resize_test();
    printf("PIPE_TEST resize=%d\n", resized);
    return !resized;
}
