/* 仅用本机进程、信号和 loopback 临时端口；绝不绑定外部网卡。 */
#include <assert.h>
#include <arpa/inet.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/wait.h>
static int bind_loopback(int fd, const struct sockaddr *addr, socklen_t len) {
  assert(len == sizeof(struct sockaddr_in) && addr->sa_family == AF_INET);
  struct sockaddr_in local = *(const struct sockaddr_in *)addr;
  local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  return bind(fd, (struct sockaddr *)&local, len);
}

// 只统计 httpd.c 显式分配的请求缓冲，文件流由 libc 自行管理。
static int allocation_calls, fail_at, live_buffers;
static void *request_malloc(size_t size)
{
  if (++allocation_calls == fail_at)
    return NULL;
  void *memory = malloc(size);
  if (memory) live_buffers++;
  return memory;
}

static void request_free(void *memory)
{
  if (memory) live_buffers--;
  free(memory);
}

static int worker_probes;
static pid_t counted_waitpid(pid_t pid, int *status, int options)
{
  assert(pid > 0);
  if (options == WNOHANG) worker_probes++;
  return waitpid(pid, status, options);
}

#define waitpid counted_waitpid
#define malloc request_malloc
#define free request_free
#define bind bind_loopback
#include "../httpd.c"
#undef bind
#undef free
#undef malloc
#undef waitpid

static int ready_fd = -1;
void route(void) {
  sigset_t mask;
  assert(sigprocmask(SIG_BLOCK, NULL, &mask) == 0);
  if (current_worker_slot >= 0) {
    assert(!sigismember(&mask, SIGTERM) && !sigismember(&mask, SIGCHLD));
    struct timeval timeout;
    socklen_t len = sizeof(timeout);
    int fd = fileno(g_client_fp);
    assert(getsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, &len) == 0);
    assert(timeout.tv_sec > 0 && timeout.tv_sec <= RECEIVE_TIMEOUT_SECONDS);
    assert(getsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, &len) == 0);
    assert(timeout.tv_sec == SEND_TIMEOUT_SECONDS);
  }
  assert(!(fcntl(fileno(g_client_fp), F_GETFL) & O_NONBLOCK));
#ifdef TCP_USER_TIMEOUT
  if (current_worker_slot >= 0) {
    unsigned int unacked_ms = 0;
    socklen_t len = sizeof(unacked_ms);
    assert(getsockopt(fileno(g_client_fp), IPPROTO_TCP, TCP_USER_TIMEOUT, &unacked_ms, &len) == 0);
    assert(unacked_ms == 30000);
  }
#endif
  const char *host = request_header("Host");
  assert(host && strcmp(host, "localhost") == 0);
  if (strcmp(uri, "/sized") == 0) {
    assert(strcmp(method, "POST") == 0 && request_header("X-Pad"));
    const char *length = request_header("Content-Length");
    assert(length && payload_size == atoi(length));
    for (int i = 0; i < payload_size; i++)
      assert(payload[i] == 'A' + i % 26);
    assert(payload[payload_size] == '\0');
  } else if (strcmp(method, "POST") == 0) {
    assert(strcmp(uri, "/test") == 0 && strcmp(qs, "a=b") == 0);
    assert(payload_size == 2 && strcmp(payload, "{}") == 0);
  }
  assert(fputs("ok", g_client_fp) >= 0);
  if (!strcmp(uri, "/stream")) {
    assert(http_sse_acquire() && fflush(g_client_fp) == 0);
    alarm(4);
    for (;;) pause();
  }
}
void log_log(int level, const char *file, int line, const char *fmt, ...)
{
  (void)level; (void)file; (void)line;
  if (ready_fd >= 0 && strstr(fmt, "Server started")) {
    struct sockaddr_in bound;
    socklen_t len = sizeof(bound);
    assert(getsockname(listenfd, (struct sockaddr *)&bound, &len) == 0);
    assert(fcntl(listenfd, F_GETFL) & O_NONBLOCK);
    // 队列为空时 accept 不能阻塞；先验证，再把端口交给本地客户端。
    assert(accept(listenfd, NULL, NULL) < 0 && (errno == EAGAIN || errno == EWOULDBLOCK));
    assert(write(ready_fd, &bound.sin_port, sizeof(bound.sin_port)) == sizeof(bound.sin_port));
    close(ready_fd);
    ready_fd = -1;
  }
}

static int slots[CLIENT_STATE_COUNT];

// 直接调用 worker 的请求处理函数，使进程退出不会掩盖资源清理问题。
static void check_request_cleanup(const char *request, const char *expected)
{
  int pair[2];
  char response[256];
  size_t length = strlen(request);
  assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
  int capacity = 32768;
  assert(setsockopt(pair[0], SOL_SOCKET, SO_SNDBUF, &capacity, sizeof(capacity)) == 0);
  assert(setsockopt(pair[1], SOL_SOCKET, SO_RCVBUF, &capacity, sizeof(capacity)) == 0);
  assert(write(pair[0], request, length) == (ssize_t)length);
  assert(shutdown(pair[0], SHUT_WR) == 0);
  slots[0] = pair[1];
  allocation_calls = 0;
  respond(0);
  assert(live_buffers == 0);
  assert(fcntl(pair[1], F_GETFD) == -1 && errno == EBADF);
  assert(!g_client_fp && !method && !uri && !qs && !prot && !payload && !payload_size);
  for (int i = 0; i < MAX_HEADERS; i++)
    assert(!reqhdr[i].name && !reqhdr[i].value);
  ssize_t count = recv(pair[0], response, sizeof(response), MSG_WAITALL);
  assert(count >= (ssize_t)strlen(expected) && !memcmp(response, expected, strlen(expected)));
  assert(recv(pair[0], response, sizeof(response), 0) == 0);
  close(pair[0]);
  slots[0] = -1;
}

static void make_request(char *request, size_t header_size, size_t body_size)
{
  int n = snprintf(request, header_size,
                   "POST /sized HTTP/1.1\r\nHost: localhost\r\nContent-Length: %zu\r\nX-Pad: ", body_size);
  assert(n > 0 && (size_t)n + 4 < header_size);
  memset(request + n, 'x', header_size - (size_t)n - 4);
  memcpy(request + header_size - 4, "\r\n\r\n", 4);
  for (size_t i = 0; i < body_size; i++)
    request[header_size + i] = (char)('A' + i % 26);
  request[header_size + body_size] = '\0';
}

static void check_request_buffers(void)
{
  char request[MAX_HEADER_SIZE + MAX_PAYLOAD_SIZE + 1];
  check_request_cleanup("GET /api/screen_sse HTTP/1.1\r\nHost: localhost\r\n\r\n", "ok");
  assert(allocation_calls == 0);
  make_request(request, 128, INITIAL_REQUEST_SIZE - 128);
  check_request_cleanup(request, "ok");
  assert(allocation_calls == 0);
  make_request(request, 128, MAX_PAYLOAD_SIZE);
  check_request_cleanup(request, "ok");
  assert(allocation_calls == 1);
  // 分隔符在首次读取的最后三个位置之一开始。
  for (size_t extra = 1; extra <= 3; extra++) {
    make_request(request, INITIAL_REQUEST_SIZE + extra, 2);
    check_request_cleanup(request, "ok");
    assert(allocation_calls == 1);
  }
  make_request(request, MAX_HEADER_SIZE, MAX_PAYLOAD_SIZE);
  check_request_cleanup(request, "ok");
  assert(allocation_calls == 2);
  request[MAX_HEADER_SIZE] = '\0';
  check_request_cleanup(request, "HTTP/1.1 400 ");
  fail_at = 2;
  check_request_cleanup(request, "HTTP/1.1 500 ");
  fail_at = 0;
  request[MAX_HEADER_SIZE - 1] = 'x';
  check_request_cleanup(request, "HTTP/1.1 431 ");
  request[INITIAL_REQUEST_SIZE] = '\0';
  fail_at = 1;
  check_request_cleanup(request, "HTTP/1.1 500 ");
  fail_at = 0;
  check_request_cleanup("POST / HTTP/1.1\r\nHost: localhost\r\nContent-Length: 8192\r\n\r\n", "HTTP/1.1 400 ");
  assert(allocation_calls == 0);
}

static void occupy_slots(pid_t worker)
{
  for (int i = 0; i < MAX_CONNECTIONS; i++) {
    clients[i] = 9;
    workers[i] = worker;
  }
}

// 用四个等待管道的子进程模拟四个长连接。监听端一直可读，但没有进程退出。
static void check_idle_workers(const sigset_t *wait_mask, int write_fd)
{
  int gate[2];
  assert(pipe(gate) == 0);
  for (int i = 0; i < MAX_CONNECTIONS; i++) clients[i] = -1;
  for (int i = 0; i < MAX_SSE_CONNECTIONS; i++) {
    pid_t pid = fork();
    assert(pid >= 0);
    if (!pid) {
      char byte;
      alarm(4);
      close(gate[1]);
      _exit(read(gate[0], &byte, 1) == 0 ? 0 : 1);
    }
    workers[i] = pid;
    clients[i] = 9;
    clients[SSE_COUNT_INDEX] |= 1U << i;
  }
  assert(write(write_fd, "1", 1) == 1);
  worker_probes = 0;
  for (int i = 0; i < 64; i++)
    assert(wait_for_connection(wait_mask) == MAX_SSE_CONNECTIONS);
  assert(worker_probes == 0);
  char byte;
  assert(read(listenfd, &byte, 1) == 1);
  close(gate[0]);
  close(gate[1]);
  reap_workers(0);
  for (int i = 0; i < MAX_CONNECTIONS; i++)
    assert(workers[i] == 0 && clients[i] == -1);
  assert(clients[SSE_COUNT_INDEX] == 0);
}

static void check_stop(const sigset_t *wait_mask, int signo, int full)
{
  int status;
  pid_t worker = 0;
  if (full) {
    worker = fork();
    assert(worker >= 0);
    if (!worker) {
      alarm(4);
      for (;;) pause();
    }
  }
  occupy_slots(worker);
  if (!full) clients[0] = -1;
  server_running = 1;
  assert(raise(signo) == 0 && server_running);  /* 检查与等待之前就已到达 */
  assert(wait_for_connection(wait_mask) == -1 && !server_running);
  if (worker) {
    assert(kill(worker, SIGKILL) == 0);
    assert(waitpid(worker, &status, 0) == worker);
  }
}

static void check_server(void)
{
  int ready[2], status, fd;
  pid_t server;
  struct sockaddr_in addr = {.sin_family = AF_INET};
  char response[2];
  const char req[] = "GET / HTTP/1.1\r\nHost: localhost\r\n\r\n";
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  assert(pipe(ready) == 0);
  server = fork();
  assert(server >= 0);
  if (!server) {
    alarm(4);
    close(ready[0]);
    ready_fd = ready[1];
    serve_forever("0");
    assert(listenfd == -1 && clients == NULL);
    for (int i = 0; i < MAX_CONNECTIONS; i++) assert(!workers[i]);
    assert(waitpid(-1, NULL, WNOHANG) == -1 && errno == ECHILD);
    _exit(0);
  }
  close(ready[1]);
  assert(read(ready[0], &addr.sin_port, sizeof(addr.sin_port)) == sizeof(addr.sin_port));
  close(ready[0]);
  fd = socket(AF_INET, SOCK_STREAM, 0);
  assert(fd >= 0 && connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0);
  assert(write(fd, req, sizeof(req)-1) == sizeof(req)-1);
  assert(recv(fd, response, sizeof(response), MSG_WAITALL) == sizeof(response));
  assert(!memcmp(response, "ok", sizeof(response)));
  close(fd);
  // 退出时仍有一个持有 SSE 配额的 worker，管理进程要先回收它再返回。
  const char stream[] = "GET /stream HTTP/1.1\r\nHost: localhost\r\n\r\n";
  fd = socket(AF_INET, SOCK_STREAM, 0);
  assert(fd >= 0 && connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0);
  assert(write(fd, stream, sizeof(stream)-1) == sizeof(stream)-1);
  assert(recv(fd, response, sizeof(response), MSG_WAITALL) == sizeof(response));
  assert(!memcmp(response, "ok", sizeof(response)));
  assert(kill(server, SIGTERM) == 0);
  assert(waitpid(server, &status, 0) == server && WIFEXITED(status) && WEXITSTATUS(status) == 0);
  assert(recv(fd, response, sizeof(response), 0) == 0);
  close(fd);
}

int main(void)
{
  int notification[2], gate[2], pipefd[2];
  sigset_t managed, wait_mask;
  struct sigaction action = {0};
  alarm(6);
  clients = slots;
  check_request_buffers();
  check_request_cleanup("POST /test?a=b HTTP/1.1\r\nHost: localhost\r\nContent-Length: 2\r\n\r\n{}", "ok");
  check_request_cleanup("GET / HTTP/1.1\r\nAccept: */*\r\n\r\n", "HTTP/1.1 400 ");
  check_request_cleanup("POST /test HTTP/1.1\r\nHost: localhost\r\nContent-Length: 2\r\n\r\n{", "HTTP/1.1 400 ");
  check_request_cleanup("GET / HTTP/1.1\r\nHost: localhost\r\n\r\n", "ok");
  sigemptyset(&managed);
  sigaddset(&managed, SIGCHLD);
  sigaddset(&managed, SIGTERM);
  sigaddset(&managed, SIGINT);
  assert(sigprocmask(SIG_BLOCK, &managed, &wait_mask) == 0);
  sigdelset(&wait_mask, SIGCHLD);
  sigdelset(&wait_mask, SIGTERM);
  sigdelset(&wait_mask, SIGINT);
  sigemptyset(&action.sa_mask);
  action.sa_handler = child_signal;
  assert(sigaction(SIGCHLD, &action, NULL) == 0);
  action.sa_handler = server_signal;
  assert(sigaction(SIGTERM, &action, NULL) == 0);
  assert(sigaction(SIGINT, &action, NULL) == 0);
  assert(pipe(pipefd) == 0);
  listenfd = pipefd[0];
  assert(set_nonblocking(listenfd, 1) == 0 && (fcntl(listenfd, F_GETFL) & O_NONBLOCK));
  assert(set_nonblocking(listenfd, 0) == 0 && !(fcntl(listenfd, F_GETFL) & O_NONBLOCK));
  check_idle_workers(&wait_mask, pipefd[1]);
  check_stop(&wait_mask, SIGTERM, 0);
  check_stop(&wait_mask, SIGINT, 1);

  // 连接已就绪但槽位已满；SIGCHLD 必须触发回收，并归还退出 worker 的 SSE 配额。
  assert(pipe(notification) == 0 && pipe(gate) == 0);
  pid_t active = fork();
  assert(active >= 0);
  if (!active) {
    char c;
    alarm(4);
    close(gate[1]);
    _exit(read(gate[0], &c, 1) == 1 ? 0 : 1);
  }
  pid_t done = fork();
  assert(done >= 0);
  if (!done) {
    char c;
    alarm(4);
    close(notification[1]);
    _exit(read(notification[0], &c, 1) == 1 ? 0 : 1);
  }
  occupy_slots(active);
  workers[1] = done;
  slots[SSE_COUNT_INDEX] = 3;
  server_running = 1;
  assert(write(pipefd[1], "1", 1) == 1 && write(notification[1], "1", 1) == 1);
  assert(wait_for_connection(&wait_mask) == 1);
  assert(workers[1] == 0 && clients[1] == -1 && slots[SSE_COUNT_INDEX] == 1);
  assert(write(gate[1], "1", 1) == 1);
  assert(waitpid(active, NULL, 0) == active);
  for (int i = 0; i < 2; i++) {
    close(notification[i]);
    close(gate[i]);
    close(pipefd[i]);
  }
  listenfd = -1;
  check_server();
  puts("HTTP 请求清理、回环 accept、SSE 配额与退出测试通过，4 个长连接下 64 次就绪事件无需轮询 worker");
}
