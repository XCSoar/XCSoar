// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Process.hpp"

#ifdef HAVE_POSIX

#include "Error.hxx"
#include "util/ScopeExit.hxx"

#include <array>
#include <cassert>
#include <cerrno>
#include <stdexcept>
#include <thread>

#include <fcntl.h>
#include <poll.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <signal.h>

static bool
UnblockAllSignals() noexcept
{
  sigset_t ss;
  sigemptyset(&ss);
  return sigprocmask(SIG_SETMASK, &ss, nullptr) == 0;
}

static pid_t
ForkExec(const char *const*argv) noexcept
{
  const pid_t pid = fork();
  if (pid == 0) {
    UnblockAllSignals();
    execv(argv[0], const_cast<char **>(argv));
    _exit(1);
  }

  return pid;

}

static bool
Wait(pid_t pid) noexcept
{
  assert(pid > 0);

  int status;
  pid_t pid2 = waitpid(pid, &status, 0);
  if (pid2 <= 0)
    return false;

  if (WIFSIGNALED(status) || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
    return false;

  return true;
}

bool
Start(const char *const*argv) noexcept
{
  /* double fork to detach from this process */
  const pid_t pid = fork();
  if (pid < 0) [[unlikely]]
    return false;

  if (pid == 0)
    _exit(ForkExec(argv) ? 0 : 1);

  return Wait(pid);
}

bool
Run(const char *const*argv) noexcept
{
  const pid_t pid = ForkExec(argv);
  return pid > 0 && Wait(pid);
}

/**
 * Create a pipe whose ends are closed by exec(): not pipe2(), which
 * macOS lacks.  Throws on error.
 */
static std::array<int, 2>
MakePipe()
{
  std::array<int, 2> fds;
  if (pipe(fds.data()) < 0)
    throw MakeErrno("Failed to create pipe");

  fcntl(fds[0], F_SETFD, FD_CLOEXEC);
  fcntl(fds[1], F_SETFD, FD_CLOEXEC);
  return fds;
}

/**
 * Kill the child and throw: it did not finish before the deadline.
 */
[[noreturn]]
static void
KillLate(pid_t pid)
{
  kill(pid, SIGKILL);
  waitpid(pid, nullptr, 0);
  throw std::runtime_error{"Program did not finish in time"};
}

/**
 * Wait for the child until @a deadline.  It has closed its output, so
 * it normally has exited already; one which keeps running is killed.
 *
 * @return true if it exited with status 0
 */
static bool
WaitUntil(pid_t pid, std::chrono::steady_clock::time_point deadline)
{
  while (true) {
    int status;
    const pid_t result = waitpid(pid, &status, WNOHANG);
    if (result == pid)
      return WIFEXITED(status) && WEXITSTATUS(status) == 0;

    if (result < 0 && errno != EINTR)
      throw MakeErrno("Failed to wait for program");

    if (std::chrono::steady_clock::now() >= deadline)
      KillLate(pid);

    /* waitpid() has no timeout, and a pidfd is Linux-only */
    std::this_thread::sleep_for(std::chrono::milliseconds{10});
  }
}

std::string
RunReadOutput(const char *const*argv,
              std::chrono::steady_clock::duration timeout,
              std::size_t max_size)
{
  const auto output_pipe = MakePipe();
  const int r = output_pipe[0];
  AtScopeExit(r) { close(r); };

  /* the child reports a failed execv() here; a successful one closes
     it */
  std::array<int, 2> error_pipe;
  try {
    error_pipe = MakePipe();
  } catch (...) {
    close(output_pipe[1]);
    throw;
  }

  AtScopeExit(&error_pipe) { close(error_pipe[0]); };

  const pid_t pid = fork();
  if (pid == 0) {
    UnblockAllSignals();
    dup2(output_pipe[1], STDOUT_FILENO);
    execv(argv[0], const_cast<char **>(argv));
    const int error = errno;
    if (write(error_pipe[1], &error, sizeof(error)) != sizeof(error)) {
      /* then the parent sees only the exit status */
    }
    _exit(1);
  }

  close(output_pipe[1]);
  close(error_pipe[1]);
  if (pid < 0)
    throw MakeErrno("Failed to fork");

  int exec_error;
  ssize_t nbytes;
  do {
    nbytes = read(error_pipe[0], &exec_error, sizeof(exec_error));
  } while (nbytes < 0 && errno == EINTR);

  if (nbytes == sizeof(exec_error)) {
    waitpid(pid, nullptr, 0);
    throw MakeErrno(exec_error, "Failed to run program");
  }

  const auto deadline = std::chrono::steady_clock::now() + timeout;
  std::string output;
  while (true) {
    const auto remaining =
      std::chrono::duration_cast<std::chrono::milliseconds>(
        deadline - std::chrono::steady_clock::now());
    struct pollfd pfd{r, POLLIN, 0};
    const int result = remaining.count() > 0
      ? poll(&pfd, 1, remaining.count())
      : 0;
    if (result < 0 && errno == EINTR)
      continue;

    if (result <= 0)
      KillLate(pid);

    std::array<char, 4096> buffer;
    const auto n = read(r, buffer.data(), buffer.size());
    if (n < 0 && errno == EINTR)
      continue;

    if (n <= 0)
      break;

    output.append(buffer.data(),
                  std::min(std::size_t(n), max_size - output.size()));
  }

  if (!WaitUntil(pid, deadline))
    throw std::runtime_error{"Program failed"};

  return output;
}

#endif
