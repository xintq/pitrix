// 只运行监督逻辑，回调不打开端口、网络或硬件，不操作 systemd。
#define main pitrix_device_main
#define PITRIX_CONFIG_DIR "."
#include "../main.c"
#undef main
#include <assert.h>
static int wake_pipe[2], ready_pipe[2], fail_renderer;
static int fake_renderer(void)
{
  if (fail_renderer) { char b; return read(wake_pipe[0], &b, 1) == 1 ? 1 : 2; }
  while (g_running) usleep(10000);
  return 0;
}
static void fake_http(const char *port)
{
  (void)port;
  struct sigaction action = {.sa_handler = SIG_DFL}; sigemptyset(&action.sa_mask);
  assert(sigaction(SIGTERM, &action, NULL) == 0);
  sigset_t signals; sigemptyset(&signals); sigaddset(&signals, SIGTERM);
  assert(sigprocmask(SIG_UNBLOCK, &signals, NULL) == 0);
  assert(write(ready_pipe[1], "1", 1) == 1);
  assert(write(wake_pipe[1], "1", 1) == 1);
  for (;;) pause();
}
static void check_exit(int fail)
{
  fail_renderer = fail;
  assert(pipe(wake_pipe) == 0 && pipe(ready_pipe) == 0);
  pid_t supervisor = fork(); assert(supervisor >= 0);
  if (!supervisor) {
    char *args[] = {"test-supervisor", NULL};
    int result = supervise(1, args, fake_renderer, fake_http);
    assert(!g_state);
    _exit(result);
  }
  char b; assert(read(ready_pipe[0], &b, 1) == 1);
  if (!fail) assert(kill(supervisor, SIGTERM) == 0);
  int status; assert(waitpid(supervisor, &status, 0) == supervisor);
  assert(WIFEXITED(status) && WEXITSTATUS(status) == (fail ? 1 : 0));
  close(wake_pipe[0]); close(wake_pipe[1]); close(ready_pipe[0]); close(ready_pipe[1]);
}
int main(void)
{
  char dir[] = "/tmp/pitrix-supervise.XXXXXX"; assert(mkdtemp(dir) && chdir(dir) == 0);
  alarm(20); check_exit(1); check_exit(0); alarm(0);
  assert(chdir("/") == 0 && rmdir(dir) == 0);
  puts("监督进程：模拟渲染故障正确退出 1，正常停止正确退出 0"); return 0;
}
