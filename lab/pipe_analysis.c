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
#define ROOM 20
#define ROUNDS 20

static char buf[CAPACITY];

static void prepare(int fd[], int room)
{
    if (pipe(fd) < 0 || fcntl(fd[1], F_GETPIPE_SZ) != CAPACITY)
        exit(1);
    int fill = CAPACITY - room;
    memset(buf, 0, fill);
    if (write(fd[1], buf, fill) != fill)
        exit(1);
}

// 固定写入 64 字节。
static void test_space(void)
{
    for (int room = 0; room <= 72; room += 8) {
        int fd[2], queued;
        prepare(fd, room);
        if (fcntl(fd[1], F_SETFL, O_NONBLOCK) < 0)
            exit(1);

        errno = 0;
        int n = write(fd[1], buf, 64);
        int err = errno;
        // 用管道里的数据量核对返回值。
        if (ioctl(fd[0], FIONREAD, &queued) < 0)
            exit(1);
        int added = queued - (CAPACITY - room);
        printf("SPACE room=%d returned=%d errno=%d added=%d\n", room, n, err, added);
        close(fd[0]);
        close(fd[1]);
    }
}

// 一次 read 可能读不完。
static void read_all(int fd, int len)
{
    int total = 0;
    while (total < len) {
        int n = read(fd, buf + total, len - total);
        if (n <= 0)
            exit(1);
        total += n;
    }
}

static int test_writers(int size)
{
    int fd[2], status;
    prepare(fd, ROOM);

    int a = fork();
    if (a < 0)
        exit(1);
    if (a == 0) {
        close(fd[0]);
        memset(buf, 'A', size);
        _exit(write(fd[1], buf, size) != size);
    }

    // 让 A 先尝试写入。
    usleep(10000);
    int b = fork();
    if (b < 0)
        exit(1);
    if (b == 0) {
        // B 腾出一条消息的空间后立即写入。
        read_all(fd[0], size);
        memset(buf, 'B', size);
        _exit(write(fd[1], buf, size) != size);
    }

    close(fd[1]);
    usleep(10000);
    // 先跳过剩余的填充数据。
    read_all(fd[0], CAPACITY - ROOM - size);
    read_all(fd[0], 2 * size);
    close(fd[0]);
    if (waitpid(a, &status, 0) != a || status != 0)
        exit(1);
    if (waitpid(b, &status, 0) != b || status != 0)
        exit(1);

    // 先确认两条消息都没有丢字节。
    int count_a = 0, count_b = 0;
    for (int i = 0; i < 2 * size; i++) {
        if (buf[i] == 'A')
            count_a++;
        if (buf[i] == 'B')
            count_b++;
    }
    if (count_a != size || count_b != size)
        exit(1);

    // 第一条消息中出现两个字母就说明发生了交错。
    for (int i = 1; i < size; i++) {
        if (buf[i] != buf[0])
            return 1;
    }
    return 0;
}

// 观察同一次阻塞写入如何推进。
static void test_blocking(void)
{
    int fd[2], notify[2];
    prepare(fd, 0);
    if (pipe(notify) < 0)
        exit(1);

    int pid = fork();
    if (pid < 0)
        exit(1);
    if (pid == 0) {
        close(fd[0]);
        close(notify[0]);

        // 子进程只向测试管道写一次。
        if (write(notify[1], "r", 1) != 1)
            _exit(1);
        int n = write(fd[1], buf, 64);
        if (write(notify[1], &n, sizeof(n)) != sizeof(n))
            _exit(1);
        _exit(0);
    }

    close(fd[1]);
    close(notify[1]);
    char ready;
    if (read(notify[0], &ready, 1) != 1)
        exit(1);

    // 从通知管道判断 write 是否已经返回。
    struct pollfd event = {0};
    event.fd = notify[0];
    event.events = POLLIN;
    int n = 0;
    for (int released = 0; released <= 64; released += 16) {
        // 第一次只记录满管道的初始状态。
        if (released > 0)
            read_all(fd[0], 16);

        int timeout = 30;
        if (released == 64)
            timeout = 300;
        int done = poll(&event, 1, timeout);
        if (done < 0)
            exit(1);

        int queued;
        if (ioctl(fd[0], FIONREAD, &queued) < 0)
            exit(1);
        // 减去剩余的填充数据得到累计写入量。
        int written = queued - (CAPACITY - released);
        printf("BLOCK released=%d queued=%d written=%d done=%d\n",
               released, queued, written, done);
        if (done) {
            if (read(notify[0], &n, sizeof(n)) != sizeof(n))
                exit(1);
            printf("BLOCK returned=%d\n", n);
            break;
        }
        if (released == 64) {
            puts("BLOCK timeout=300ms");
            kill(pid, SIGKILL);
        }
    }

    int status;
    if (waitpid(pid, &status, 0) != pid || status != 0 || n != 64)
        exit(1);
    close(fd[0]);
    close(notify[0]);
}

int main(void)
{
    test_space();
    int sizes[] = {32, 64, 256, 1024, 4096};
    for (int i = 0; i < 5; i++) {
        int mixed = 0;
        for (int round = 1; round <= ROUNDS; round++) {
            int result = test_writers(sizes[i]);
            mixed += result;
            printf("ROUND size=%d round=%d mixed=%d\n", sizes[i], round, result);
        }
        printf("MIXED size=%d rounds=%d mixed=%d\n", sizes[i], ROUNDS, mixed);
    }
    test_blocking();
    puts("ANALYSIS_COMPLETE");
    return 0;
}
