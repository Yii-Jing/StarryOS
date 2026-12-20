#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

#define CAPACITY 65536
#define MSG_SIZE 64
#define FILL_SIZE (CAPACITY - 20)

static char buf[CAPACITY];

static void prepare(int fd[2], int room)
{
    if (pipe(fd) < 0 || fcntl(fd[1], F_GETPIPE_SZ) != CAPACITY) {
        printf("unexpected pipe capacity or pipe error\n");
        exit(1);
    }

    int fill = CAPACITY - room;
    if (write(fd[1], buf, fill) != fill)
        exit(1);
}

static int nonblock_test(int size, int room, int expected)
{
    int fd[2];
    prepare(fd, room);
    // 非阻塞写入可以直接观察返回值。
    if (fcntl(fd[1], F_SETFL, O_NONBLOCK) < 0)
        exit(1);

    errno = 0;
    int n = write(fd[1], buf, size);
    int err = errno;
    // 核对管道中实际增加的字节数。
    int queued;
    if (ioctl(fd[0], FIONREAD, &queued) < 0)
        exit(1);
    int added = queued - (CAPACITY - room);
    printf("nonblock: size=%d room=%d write=%d errno=%d added=%d\n",
           size, room, n, err, added);
    close(fd[0]);
    close(fd[1]);
    if (expected == -1)
        return n == -1 && err == EAGAIN && added == 0;
    return n == expected && added == expected;
}

// 循环读取以处理短读。
static void read_all(int fd, char *data, int len)
{
    int total = 0;
    while (total < len) {
        int n = read(fd, data + total, len - total);
        if (n <= 0)
            exit(1);
        total += n;
    }
}

static int two_writers(void)
{
    int fd[2];
    char msg[MSG_SIZE];
    char data[2 * MSG_SIZE + 1];
    prepare(fd, 20);

    int pid_a = fork();
    if (pid_a < 0)
        exit(1);
    if (pid_a == 0) {
        close(fd[0]);
        memset(msg, 'A', MSG_SIZE);
        int n = write(fd[1], msg, MSG_SIZE);
        _exit(n != MSG_SIZE);
    }

    // 给 A 时间先尝试写入。
    usleep(10000);
    int pid_b = fork();
    if (pid_b < 0)
        exit(1);
    if (pid_b == 0) {
        // B 先腾出一条消息的空间。
        read_all(fd[0], msg, MSG_SIZE);
        memset(msg, 'B', MSG_SIZE);
        int n = write(fd[1], msg, MSG_SIZE);
        _exit(n != MSG_SIZE);
    }

    close(fd[1]);
    usleep(10000);
    // 跳过剩余的填充数据。
    read_all(fd[0], buf, FILL_SIZE - MSG_SIZE);
    read_all(fd[0], data, 2 * MSG_SIZE);
    close(fd[0]);

    int status;
    if (waitpid(pid_a, &status, 0) != pid_a || status != 0)
        return 0;
    if (waitpid(pid_b, &status, 0) != pid_b || status != 0)
        return 0;

    data[2 * MSG_SIZE] = '\0';
    printf("two writers: %s\n", data);

    // 检查每条消息内部是否交错。
    for (int i = 0; i < MSG_SIZE; i++) {
        if (data[i] != data[0] || data[i + MSG_SIZE] != data[MSG_SIZE])
            return 0;
    }
    // 两条消息的先后顺序不限。
    if (data[0] == 'A' && data[MSG_SIZE] == 'B')
        return 1;
    if (data[0] == 'B' && data[MSG_SIZE] == 'A')
        return 1;
    return 0;
}

int main(void)
{
    int nonblock = nonblock_test(MSG_SIZE, 20, -1);
    // 4096 字节的小写入必须一次写完。
    int short_one = nonblock_test(4096, 4095, -1);
    int exact = nonblock_test(4096, 4096, 4096);
    // 超过上限后允许分段写入。
    int large = nonblock_test(4097, 20, 20);
    int atomic = two_writers();
    printf("PIPE_TEST nonblock=%d atomic=%d short_one=%d exact=%d large=%d\n",
           nonblock, atomic, short_one, exact, large);
    return !(nonblock && atomic && short_one && exact && large);
}
