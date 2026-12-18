#ifndef PITRIX_WEATHER_WORKER_H
#define PITRIX_WEATHER_WORKER_H

#include "render_policy.h"
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif

/* One plain-value message per child; only the renderer owns icon pointers. */
struct weather_t {
  int64_t fetched_ms;
  char forecast[4][32];
  double temperature;
  int humidity;
  int wind_degree;
  double wind_speed;
  char info[1024];
  char wind_power[32];
  char publish_time[64];
};
#ifdef __linux__
_Static_assert(sizeof(struct weather_t) <= PIPE_BUF, "weather snapshot must fit in one pipe write");
#endif

typedef struct {
  pid_t pid;
  int fd, obsolete;
  int64_t started_ms, due_ms;
} weather_worker_t;

#define WEATHER_WORKER_INIT { .pid = -1, .fd = -1 }

// 丢弃当前任务，允许下次开屏或地点变更时立即刷新。
static inline void weather_worker_invalidate(weather_worker_t *w)
{
  w->obsolete = w->pid > 0;
  w->due_ms = 0;
}

/* The single-threaded renderer forks before entering any curl or cJSON call.
 * No mutex is held. Child gets a private copy of config, never touches hardware,
 * and initializes/disposes its own curl state. No allocation or parse in the IPC. */
static inline int weather_worker_start(weather_worker_t *w, int64_t now,
                                       int (*fetch)(struct weather_t *))
{
  int fds[2];
  pid_t parent = getpid();
  if (pipe(fds) != 0) return -1;
  if (fcntl(fds[0], F_SETFL, O_NONBLOCK) < 0 || fcntl(fds[0], F_SETFD, FD_CLOEXEC) < 0 ||
      fcntl(fds[1], F_SETFD, FD_CLOEXEC) < 0) {
    close(fds[0]); close(fds[1]); return -1;
  }
  pid_t pid = fork();
  if (pid == 0) {
    struct weather_t result = {0};
    struct sigaction sa = { .sa_handler = SIG_DFL };
    close(fds[0]);
#ifdef __linux__
    if (prctl(PR_SET_PDEATHSIG, SIGKILL) < 0) _exit(1);
#endif
    if (getppid() != parent) _exit(1); /* close the fork/PDEATHSIG race */
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGTERM, &sa, NULL) < 0 || sigaction(SIGINT, &sa, NULL) < 0) _exit(1);
    if (fetch(&result) != 0) _exit(1);
    ssize_t n;
    do { n = write(fds[1], &result, sizeof(result)); } while (n < 0 && errno == EINTR);
    _exit(n == (ssize_t)sizeof(result) ? 0 : 1);
  }
  close(fds[1]);
  if (pid < 0) { close(fds[0]); return -1; }
  w->pid = pid;
  w->fd = fds[0];
  w->started_ms = now;
  w->obsolete = 0;
  return 0;
}

/* Called at render checkpoints, never waits for a live child. Only a successful
 * exit plus one complete message can replace the last good snapshot. */
static inline int weather_worker_poll(weather_worker_t *w, int64_t now, int allow_fetch,
                                      int (*fetch)(struct weather_t *), struct weather_t *snapshot)
{
  if (w->pid > 0) {
    int status;
    pid_t rc = waitpid(w->pid, &status, WNOHANG);
    if (rc < 0 && errno == EINTR) return 0;
    if (rc == 0) {
      if (w->obsolete || now - w->started_ms >= WEATHER_JOB_MAX_MS) (void)kill(w->pid, SIGKILL);
      return 0;
    }
    struct weather_t result;
    ssize_t received = 0;
    if (rc > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0 && !w->obsolete) {
      do {
        received = read(w->fd, &result, sizeof(result));
      } while (received < 0 && errno == EINTR);
    }
    close(w->fd);
    w->fd = -1;
    w->pid = -1;
    if (received == (ssize_t)sizeof(result)) {
      *snapshot = result;
      w->due_ms = now + WEATHER_REFRESH_MS;
      return 1;
    }
    if (!w->obsolete) { w->due_ms = now + WEATHER_RETRY_MS; return -1; }
  }
  if (allow_fetch && now >= w->due_ms && weather_worker_start(w, now, fetch) != 0) {
    w->due_ms = now + WEATHER_RETRY_MS;
    return -1;
  }
  return 0;
}

static inline void weather_worker_stop(weather_worker_t *w)
{
  if (w->pid <= 0) return;
  /* A DNS resolver may still be blocked: only terminate this owned job, then reap. */
  (void)kill(w->pid, SIGKILL);
  while (waitpid(w->pid, NULL, 0) < 0 && errno == EINTR) { }
  close(w->fd);
  w->pid = -1;
  w->fd = -1;
}

#endif
