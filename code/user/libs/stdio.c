#include <defs.h>
#include <stdio.h>
#include <syscall.h>

struct cprintf_buffer {
    char data[256];
    size_t len;
    int count;
    int error;
};

static void
flush_cprintf_buffer(struct cprintf_buffer *buffer) {
    if (buffer->len == 0 || buffer->error != 0) {
        return;
    }
    int ret = sys_write(buffer->data, buffer->len);
    if (ret < 0) {
        buffer->error = ret;
    }
    else if ((size_t)ret != buffer->len) {
        buffer->error = -1;
    }
    buffer->len = 0;
}

static void
cputch(int c, void *data) {
    struct cprintf_buffer *buffer = data;
    if (buffer->error != 0) {
        return;
    }
    buffer->data[buffer->len++] = (char)c;
    buffer->count++;
    if (buffer->len == sizeof(buffer->data)) {
        flush_cprintf_buffer(buffer);
    }
}

/* *
 * vcprintf - format a string and writes it to stdout
 *
 * The return value is the number of characters which would be
 * written to stdout.
 *
 * Call this function if you are already dealing with a va_list.
 * Or you probably want cprintf() instead.
 * */
int
vcprintf(const char *fmt, va_list ap) {
    struct cprintf_buffer buffer = {0};
    vprintfmt(cputch, &buffer, fmt, ap);
    flush_cprintf_buffer(&buffer);
    return buffer.error ? buffer.error : buffer.count;
}

/* *
 * cprintf - formats a string and writes it to stdout
 *
 * The return value is the number of characters which would be
 * written to stdout.
 * */
int
cprintf(const char *fmt, ...) {
    va_list ap;

    va_start(ap, fmt);
    int cnt = vcprintf(fmt, ap);
    va_end(ap);

    return cnt;
}

/* *
 * cputs- writes the string pointed by @str to stdout and
 * appends a newline character.
 * */
int
cputs(const char *str) {
    return cprintf("%s\n", str);
}

