/* Compatibility for CPython 2.7.3 with the VS 2015+ Universal CRT.
 * The old CRT's private __pioinfo table no longer exists. Validate using the
 * public API with a temporary thread-local invalid-parameter handler instead.
 * Background: https://bugs.python.org/issue25759 */
#ifndef NXSCRIPT_PYTHON273_WINDOWS_CRT_H
#define NXSCRIPT_PYTHON273_WINDOWS_CRT_H

#include <errno.h>
#include <io.h>
#include <stdint.h>
#include <stdlib.h>

static void __cdecl python273_ignore_invalid_parameter(
    const wchar_t *expression, const wchar_t *function,
    const wchar_t *file, unsigned int line, uintptr_t reserved)
{
    (void)expression;
    (void)function;
    (void)file;
    (void)line;
    (void)reserved;
}

int _PyVerify_fd(int fd)
{
    intptr_t handle;
    int saved_errno;
    _invalid_parameter_handler previous;
    if (fd < 0) {
        errno = EBADF;
        return 0;
    }
    saved_errno = errno;
    previous = _set_thread_local_invalid_parameter_handler(python273_ignore_invalid_parameter);
    handle = _get_osfhandle(fd);
    _set_thread_local_invalid_parameter_handler(previous);
    if (handle == (intptr_t)-1) {
        errno = EBADF;
        return 0;
    }
    errno = saved_errno;
    return 1;
}

static int _PyVerify_fd_dup2(int source, int destination)
{
    /* Preserve CPython 2.7.3's accepted destination range. */
    return _PyVerify_fd(source) && destination >= 0 && destination < 2048;
}

#endif
