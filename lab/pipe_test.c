#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static char zeros[65536];

static void prepare(int p[2])
{
    assert(pipe(p) == 0);
    assert(fcntl(p[1], F_GETPIPE_SZ) == sizeof(zeros));
    // 留出 20 字节，放不下一整条消息。
    assert(write(p[1], zeros, sizeof(zeros) - 20) == sizeof(zeros) - 20);
}

static int nonblock_test(void)
{
    int p[2];
    prepare(p);
    assert(fcntl(p[1], F_SETFL, O_NONBLOCK) == 0);

    errno = 0;
    int n = write(p[1], zeros, 64);
    int err = errno;
    printf("nonblock: write=%d errno=%d\n", n, err);
    close(p[0]);
    close(p[1]);
    return n == -1 && err == EAGAIN;
}

static int two_writers(void)
{
    int p[2], status;
    char msg[64], data[128];
    prepare(p);

    int a = fork();
    assert(a >= 0);
    if (a == 0) {
        memset(msg, 'A', 64);
        assert(write(p[1], msg, 64) == 64);
        _exit(0);
    }

    usleep(10000);
    int b = fork();
    assert(b >= 0);
    if (b == 0) {
        // B 先读走 64 个旧字节，再抢先写入自己的消息。
        assert(read(p[0], msg, 64) == 64);
        memset(msg, 'B', 64);
        assert(write(p[1], msg, 64) == 64);
        _exit(0);
    }

    close(p[1]);
    usleep(10000);
    int left = sizeof(zeros) - 20 - 64;
    while (left > 0) {
        int n = read(p[0], zeros, left);
        assert(n > 0);
        left -= n;
    }

    // 一次 read 可能只读到部分消息。
    int used = 0;
    while (used < 128) {
        int n = read(p[0], data + used, 128 - used);
        assert(n > 0);
        used += n;
    }
    close(p[0]);
    assert(waitpid(a, &status, 0) == a && status == 0);
    assert(waitpid(b, &status, 0) == b && status == 0);

    printf("two writers: %.128s\n", data);
    for (int i = 0; i < 64; i++) {
        if (data[i] != data[0] || data[i + 64] != data[64])
            return 0;
    }
    return (data[0] == 'A' && data[64] == 'B') ||
           (data[0] == 'B' && data[64] == 'A');
}

int main(void)
{
    int first = nonblock_test();
    int second = two_writers();
    printf("PIPE_TEST nonblock=%d atomic=%d\n", first, second);
    return !(first && second);
}
