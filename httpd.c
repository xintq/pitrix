#include "httpd.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "log.h"

// Raspberry Pi 上同时运行的请求处理进程上限。SSE 会长期占用一个处理进程。
#define MAX_CONNECTIONS 32
#define MAX_SSE_CONNECTIONS 4
#define SSE_COUNT_INDEX MAX_CONNECTIONS
#define CLIENT_STATE_COUNT (MAX_CONNECTIONS + 1)

// 限制请求头和请求体，避免慢速或超大请求耗尽内存。
#define MAX_HEADER_SIZE 16384
#define MAX_PAYLOAD_SIZE 8191
#define INITIAL_REQUEST_SIZE 2048
#define RECEIVE_TIMEOUT_SECONDS 15
#define SEND_TIMEOUT_SECONDS 15

/// @brief 监听套接字的文件描述符
static int listenfd = -1;

/// @brief 客户端句柄数组（父进程用非 -1 值标记正在运行的 worker）
int *clients;
static pid_t workers[MAX_CONNECTIONS];
static int current_worker_slot = -1;

static int start_server(const char *);
static void respond(int);

/// @brief 请求方法
char *method;

/// @brief 请求 URI。类似 /index.html，？前面的内容
char *uri;

/// @brief 请求参数。类似 "a=1&b=2" ？后面的内容
char *qs;

/// @brief 请求协议
char *prot;

/// @brief POST请求的数据
char *payload;

/// @brief 请求数据大小
int payload_size;

/// @brief 客户端响应文件
FILE *g_client_fp;
header_t reqhdr[MAX_HEADERS] = {{NULL, NULL}};
static volatile sig_atomic_t server_running = 1;
static volatile sig_atomic_t g_child_changed;

static void child_signal(int signo)
{
  (void)signo;
  g_child_changed = 1;
}

static void server_signal(int signo)
{
  (void)signo;
  server_running = 0;
}

int http_server_running(void)
{
  return server_running != 0;
}

int http_sse_acquire(void)
{
  unsigned int current, updated, bit;
  if (!clients || current_worker_slot < 0 || current_worker_slot >= MAX_CONNECTIONS) return 0;
  bit = 1U << current_worker_slot;
  do {
    current = (unsigned int)clients[SSE_COUNT_INDEX];
    if (current & bit) return 1;
    if (__builtin_popcount(current) >= MAX_SSE_CONNECTIONS) return 0;
    updated = current | bit;
  } while (!__sync_bool_compare_and_swap(&clients[SSE_COUNT_INDEX], (int)current, (int)updated));
  return 1;
}

void http_sse_release(void)
{
  if (clients && current_worker_slot >= 0 && current_worker_slot < MAX_CONNECTIONS) {
    unsigned int bit = 1U << current_worker_slot;
    __sync_fetch_and_and(&clients[SSE_COUNT_INDEX], (int)~bit);
  }
}

// 只等待 HTTP 管理进程登记的 PID，避免收走调用方的其他子进程。
static void reap_workers(int options)
{
  int i;

  for (i = 0; i < MAX_CONNECTIONS; i++)
  {
    pid_t pid;

    if (workers[i] == 0)
      continue;
    do
    {
      pid = waitpid(workers[i], NULL, options);
    } while (pid < 0 && errno == EINTR);
    if (pid > 0 || (pid < 0 && errno == ECHILD))
    {
      // 按指定 PID 等待，直接归还当前槽位和 SSE 配额，无需再次搜索进程表。
      __sync_fetch_and_and(&clients[SSE_COUNT_INDEX], (int)~(1U << i));
      workers[i] = 0;
      clients[i] = -1;
    }
    else if (pid < 0 && errno != EINTR)
      log_error("waitpid() error: %s", strerror(errno));
  }
}

// 调用方已阻塞 SIGCHLD/TERM/INT；只有 pselect 原子地解开它们。
// 满槽时不监听 socket，避免积压连接让父进程空转。
static int wait_for_connection(const sigset_t *wait_mask)
{
  while (server_running)
  {
    fd_set readers;
    int slot, n;
    // 扫描期间 SIGCHLD 保持阻塞。一次通知可能对应多个已退出的 worker。
    if (g_child_changed) {
      g_child_changed = 0;
      reap_workers(WNOHANG);
    }
    for (slot = 0; slot < MAX_CONNECTIONS; slot++)
      if (workers[slot] == 0 && clients[slot] == -1) break;

    FD_ZERO(&readers);
    if (slot < MAX_CONNECTIONS) FD_SET(listenfd, &readers);
    n = pselect(slot < MAX_CONNECTIONS ? listenfd + 1 : 0,
                &readers, NULL, NULL, NULL, wait_mask);
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) {
      log_error("pselect() error: %s", strerror(errno));
      break;
    }
    // 如果信号和可读事件同时就绪，pselect 可以优先返回 fd；不要让持续的
    // 可读事件饿死终止通知。循环中的 reap_workers 单独处理合并的 SIGCHLD。
    if (server_running && n > 0) {
      sigset_t pending;
      if (sigpending(&pending) < 0) {
        log_error("sigpending() error: %s", strerror(errno));
        break;
      }
      if (sigismember(&pending, SIGTERM) || sigismember(&pending, SIGINT)) break;
      if (sigismember(&pending, SIGCHLD)) g_child_changed = 1;
      return slot;
    }
  }
  return -1;
}

static int set_nonblocking(int fd, int enable)
{
  int flags = fcntl(fd, F_GETFL);
  if (flags < 0) return -1;
  int updated = enable ? flags | O_NONBLOCK : flags & ~O_NONBLOCK;
  return flags == updated ? 0 : fcntl(fd, F_SETFL, updated);
}

static int set_send_timeouts(int fd)
{
  // 每次 recv 前由 apply_receive_deadline 按剩余时限设置 SO_RCVTIMEO。
  struct timeval send_timeout = {.tv_sec = SEND_TIMEOUT_SECONDS};
  if (setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &send_timeout,
                 sizeof(send_timeout)) < 0)
  {
    log_error("setsockopt(timeout) error: %s", strerror(errno));
    return -1;
  }
#ifdef TCP_USER_TIMEOUT
  // SO_SNDTIMEO 只约束单次写操作。Wi-Fi 中断未收到 FIN 时，限定未确认数据的等待时间。
  unsigned int unacked_ms = 30000;
  if (setsockopt(fd, IPPROTO_TCP, TCP_USER_TIMEOUT, &unacked_ms, sizeof(unacked_ms)) < 0 &&
      errno != ENOPROTOOPT)
    log_warn("setsockopt(TCP_USER_TIMEOUT) error: %s", strerror(errno));
#endif
  return 0;
}

static int make_receive_deadline(struct timespec *deadline)
{
  if (clock_gettime(CLOCK_MONOTONIC, deadline) < 0)
  {
    log_error("clock_gettime() error: %s", strerror(errno));
    return -1;
  }
  deadline->tv_sec += RECEIVE_TIMEOUT_SECONDS;
  return 0;
}

// 每次 recv 前缩短 SO_RCVTIMEO，使整个请求而非单次读取受同一截止时间约束。
static int apply_receive_deadline(int fd, const struct timespec *deadline)
{
  struct timespec now;
  struct timeval timeout;
  time_t seconds;
  long nanoseconds;

  if (clock_gettime(CLOCK_MONOTONIC, &now) < 0)
  {
    log_error("clock_gettime() error: %s", strerror(errno));
    return -1;
  }
  seconds = deadline->tv_sec - now.tv_sec;
  nanoseconds = deadline->tv_nsec - now.tv_nsec;
  if (nanoseconds < 0)
  {
    seconds--;
    nanoseconds += 1000000000L;
  }
  if (seconds < 0 || (seconds == 0 && nanoseconds <= 0))
    return 0;

  timeout.tv_sec = seconds;
  timeout.tv_usec = (suseconds_t)((nanoseconds + 999L) / 1000L);
  if (timeout.tv_usec >= 1000000)
  {
    timeout.tv_sec++;
    timeout.tv_usec -= 1000000;
  }
  if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) < 0)
  {
    log_error("setsockopt(SO_RCVTIMEO) error: %s", strerror(errno));
    return -1;
  }
  return 1;
}

/// @brief 创建并启动 WEB 服务器，开始监听请求
/// @param port 端口号
void serve_forever(const char *port)
{
  struct sockaddr_in clientaddr;
  struct sigaction action;
  sigset_t managed, previous_mask, wait_mask;
  socklen_t addrlen;
  int i;

  clients = mmap(NULL, sizeof(*clients) * CLIENT_STATE_COUNT,
                 PROT_READ | PROT_WRITE, MAP_ANONYMOUS | MAP_SHARED, -1, 0);
  if (clients == MAP_FAILED)
  {
    clients = NULL;
    log_error("mmap() error: %s", strerror(errno));
    return;
  }

  for (i = 0; i < MAX_CONNECTIONS; i++)
  {
    clients[i] = -1;
    workers[i] = 0;
  }
  clients[SSE_COUNT_INDEX] = 0;

  sigemptyset(&managed);
  sigaddset(&managed, SIGCHLD);
  sigaddset(&managed, SIGTERM);
  sigaddset(&managed, SIGINT);
  if (sigprocmask(SIG_BLOCK, &managed, &previous_mask) < 0) {
    log_error("block HTTP signals failed: %s", strerror(errno));
    goto release_clients;
  }
  wait_mask = previous_mask;
  sigdelset(&wait_mask, SIGCHLD);
  sigdelset(&wait_mask, SIGTERM);
  sigdelset(&wait_mask, SIGINT);
  server_running = 1;
  g_child_changed = 0;

  memset(&action, 0, sizeof(action));
  action.sa_handler = child_signal;
  action.sa_flags = SA_NOCLDSTOP;
  sigemptyset(&action.sa_mask);
  if (sigaction(SIGCHLD, &action, NULL) < 0)
  {
    log_error("sigaction(SIGCHLD) error: %s", strerror(errno));
    goto restore_mask;
  }

  action.sa_flags = 0;
  action.sa_handler = SIG_IGN;
  if (sigaction(SIGPIPE, &action, NULL) < 0)
  {
    log_error("sigaction(SIGPIPE) error: %s", strerror(errno));
    goto restore_mask;
  }

  action.sa_handler = server_signal;
  if (sigaction(SIGTERM, &action, NULL) < 0 || sigaction(SIGINT, &action, NULL) < 0)
  {
    log_error("install HTTP shutdown handlers failed: %s", strerror(errno));
    goto restore_mask;
  }

  if (start_server(port) < 0) goto restore_mask;

  log_info("Server started %shttp://127.0.0.1:%s%s", "\033[92m", port,
           "\033[0m");

  while (server_running)
  {
    int clientfd;
    int slot = wait_for_connection(&wait_mask);
    pid_t pid;

    if (slot < 0) break;
    addrlen = sizeof(clientaddr);
    clientfd = accept(listenfd, (struct sockaddr *)&clientaddr, &addrlen);
    if (clientfd < 0)
    {
      if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK || errno == ECONNABORTED)
        continue;
      log_error("accept() error: %s", strerror(errno));
      usleep(10000);
      continue;
    }

    // 部分系统会继承监听 socket 的 O_NONBLOCK；worker 仍使用有超时的阻塞 I/O。
    if (set_nonblocking(clientfd, 0) < 0 || set_send_timeouts(clientfd) < 0)
    {
      close(clientfd);
      continue;
    }

    clients[slot] = clientfd;
    pid = fork();
    if (pid == 0)
    {
      struct sigaction worker_action;
      memset(&worker_action, 0, sizeof(worker_action));
      worker_action.sa_handler = SIG_DFL;
      sigemptyset(&worker_action.sa_mask);
      if (sigaction(SIGTERM, &worker_action, NULL) < 0 ||
          sigaction(SIGINT, &worker_action, NULL) < 0 ||
          sigaction(SIGCHLD, &worker_action, NULL) < 0 ||
          sigprocmask(SIG_SETMASK, &wait_mask, NULL) < 0)
        _exit(1);
      current_worker_slot = slot;
      close(listenfd);
      respond(slot);
      _exit(0);
    }
    if (pid < 0)
    {
      log_error("fork() error: %s", strerror(errno));
      close(clientfd);
      clients[slot] = -1;
      usleep(100000); // 资源暂时不足时避免连续 fork 失败占满 CPU
      continue;
    }

    // 只有父进程回收该 PID 时才释放槽位；子进程异常退出也不会泄漏槽位。
    workers[slot] = pid;
    close(clientfd);
  }

  if (listenfd >= 0) {
    close(listenfd);
    listenfd = -1;
  }
  for (i = 0; i < MAX_CONNECTIONS; i++) {
    if (workers[i] > 0) kill(workers[i], SIGTERM);
  }
  reap_workers(0);
restore_mask:
  if (sigprocmask(SIG_SETMASK, &previous_mask, NULL) < 0)
    log_error("restore HTTP signal mask failed: %s", strerror(errno));
release_clients:
  if (munmap(clients, sizeof(*clients) * CLIENT_STATE_COUNT) < 0)
    log_error("munmap(clients) error: %s", strerror(errno));
  clients = NULL;
}

/// @brief 创建 WEB服务器，绑定端口
/// @param port 服务器端口
static int start_server(const char *port)
{
  struct addrinfo hints, *res = NULL, *p;
  int gai_error;

  memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_flags = AI_PASSIVE;
  gai_error = getaddrinfo(NULL, port, &hints, &res);
  if (gai_error != 0)
  {
    log_error("getaddrinfo() error: %s", gai_strerror(gai_error));
    return -1;
  }

  for (p = res; p != NULL; p = p->ai_next)
  {
    int option = 1;

    listenfd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
    if (listenfd < 0)
      continue;
    if (setsockopt(listenfd, SOL_SOCKET, SO_REUSEADDR, &option,
                   sizeof(option)) < 0)
    {
      log_error("setsockopt(SO_REUSEADDR) error: %s", strerror(errno));
      close(listenfd);
      listenfd = -1;
      continue;
    }
    if (bind(listenfd, p->ai_addr, p->ai_addrlen) == 0)
      break;
    close(listenfd);
    listenfd = -1;
  }

  freeaddrinfo(res);
  if (p == NULL)
  {
    log_error("socket() or bind() error: %s", strerror(errno));
    return -1;
  }

  if (listenfd >= FD_SETSIZE) {
    log_error("listening fd %d exceeds pselect fd_set capacity", listenfd);
    close(listenfd);
    listenfd = -1;
    return -1;
  }
  if (set_nonblocking(listenfd, 1) != 0 || listen(listenfd, MAX_CONNECTIONS) != 0)
  {
    log_error("listen() error: %s", strerror(errno));
    close(listenfd);
    listenfd = -1;
    return -1;
  }
  return 0;
}

/// @brief 获取指定的 Header 信息（Header 名称不区分大小写）
/// @param name Header名称
/// @return Header值
char *request_header(const char *name)
{
  header_t *h = reqhdr;

  while (h->name)
  {
    if (strcasecmp(h->name, name) == 0)
      return h->value;
    h++;
  }
  return NULL;
}

/// @brief 返回全部 Header 信息
/// @return 全局 Header 结构
header_t *request_headers(void) { return reqhdr; }

static char *find_bytes(char *data, size_t data_size, const char *needle,
                        size_t needle_size)
{
  size_t i;

  if (data_size < needle_size)
    return NULL;
  for (i = 0; i <= data_size - needle_size; i++)
  {
    if (memcmp(data + i, needle, needle_size) == 0)
      return data + i;
  }
  return NULL;
}

static int is_http_token(const char *value)
{
  const unsigned char *p = (const unsigned char *)value;

  if (!*p)
    return 0;
  for (; *p; p++)
  {
    if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
        (*p >= '0' && *p <= '9'))
      continue;
    if (strchr("!#$%&'*+-.^_`|~", *p) == NULL)
      return 0;
  }
  return 1;
}

/// @brief uri转义处理(%xx)
/// @return 0 表示成功，-1 表示转义无效
static int uri_unescape(char *value, int plus_as_space)
{
  char *src = value;
  char *dst = value;

  while (*src)
  {
    unsigned char decoded;

    if (*src == '+' && plus_as_space)
    {
      decoded = ' ';
      src++;
    }
    else if (*src == '%')
    {
      int high, low;

      if (!isxdigit((unsigned char)src[1]) ||
          !isxdigit((unsigned char)src[2]))
        return -1;
      high = isdigit((unsigned char)src[1]) ? src[1] - '0'
                                             : tolower((unsigned char)src[1]) - 'a' + 10;
      low = isdigit((unsigned char)src[2]) ? src[2] - '0'
                                           : tolower((unsigned char)src[2]) - 'a' + 10;
      decoded = (unsigned char)((high << 4) | low);
      src += 3;
    }
    else
    {
      decoded = (unsigned char)*src++;
    }

    if (decoded == '\0' || decoded == '\r' || decoded == '\n')
      return -1;
    *dst++ = (char)decoded;
  }
  *dst = '\0';
  return 0;
}

static int parse_content_length(const char *value, size_t *length)
{
  size_t result = 0;
  const unsigned char *p = (const unsigned char *)value;

  if (!*p)
    return -1;
  for (; *p; p++)
  {
    unsigned int digit;

    if (!isdigit(*p))
      return -1;
    digit = (unsigned int)(*p - '0');
    if (result > (MAX_PAYLOAD_SIZE - digit) / 10)
      return -1;
    result = result * 10 + digit;
  }
  *length = result;
  return 0;
}

static int send_all(int fd, const char *data, size_t length)
{
  while (length > 0)
  {
    ssize_t sent = send(fd, data, length, MSG_NOSIGNAL);

    if (sent > 0)
    {
      data += sent;
      length -= (size_t)sent;
      continue;
    }
    if (sent < 0 && errno == EINTR)
      continue;
    return -1;
  }
  return 0;
}

static void send_error_response(int fd, int status, const char *reason)
{
  char response[256];
  int length = snprintf(response, sizeof(response),
                        "HTTP/1.1 %d %s\r\n"
                        "Connection: close\r\n"
                        "Content-Type: text/plain\r\n"
                        "Content-Length: %zu\r\n\r\n%s",
                        status, reason, strlen(reason), reason);

  if (length > 0 && (size_t)length < sizeof(response))
    send_all(fd, response, (size_t)length);
}

typedef struct {
  char *data;
  size_t capacity;  // 不含为正文终止符保留的一字节
  size_t received;
} request_buffer_t;

static int receive_request(int fd, request_buffer_t *request,
                           const struct timespec *deadline, char **headers_end)
{
  *headers_end = NULL;
  while (*headers_end == NULL)
  {
    size_t used = request->received;
    ssize_t count;
    int deadline_status;

    if (used >= MAX_HEADER_SIZE)
      return 431;
    if (used == request->capacity)
    {
      // 只在解析前扩容一次，此后请求头指针一直有效到 route 返回。
      char *larger = malloc(MAX_HEADER_SIZE + 1);
      if (larger == NULL)
        return 500;
      memcpy(larger, request->data, used);
      request->data = larger;
      request->capacity = MAX_HEADER_SIZE;
    }
    deadline_status = apply_receive_deadline(fd, deadline);
    if (deadline_status == 0)
      return 408;
    if (deadline_status < 0)
      return 400;
    count = recv(fd, request->data + used, request->capacity - used, 0);
    if (count > 0)
    {
      // 分隔符可能跨两次读取，之前收到的字节最多回看三个。
      size_t start = used > 3 ? used - 3 : 0;
      request->received += (size_t)count;
      *headers_end = find_bytes(request->data + start, request->received - start, "\r\n\r\n", 4);
      continue;
    }
    if (count == 0)
      return 400;
    if (errno == EINTR)
      continue;
    if (errno == EAGAIN || errno == EWOULDBLOCK)
      return 408;
    log_error("recv() error: %s", strerror(errno));
    return 400;
  }

  return 0;
}

static int parse_headers(char *buf, char *headers_end, size_t *content_length)
{
  char *line_end;
  char *cursor;
  char *space1;
  char *space2;
  header_t *h = reqhdr;
  int have_content_length = 0;
  int host_count = 0;

  if (memchr(buf, '\0', (size_t)(headers_end - buf)) != NULL)
    return 400;

  line_end = find_bytes(buf, (size_t)(headers_end - buf), "\r\n", 2);
  if (line_end == NULL)
    return 400;
  *line_end = '\0';

  space1 = strchr(buf, ' ');
  if (space1 == NULL || space1 == buf)
    return 400;
  *space1++ = '\0';
  space2 = strchr(space1, ' ');
  if (space2 == NULL || space2 == space1)
    return 400;
  *space2++ = '\0';
  if (strchr(space2, ' ') != NULL || strchr(space2, '\t') != NULL)
    return 400;

  method = buf;
  uri = space1;
  prot = space2;
  if (!is_http_token(method) || uri[0] != '/' ||
      (strcmp(prot, "HTTP/1.0") != 0 && strcmp(prot, "HTTP/1.1") != 0))
    return 400;
  for (cursor = uri; *cursor; cursor++)
  {
    unsigned char ch = (unsigned char)*cursor;
    if (ch <= 0x20 || ch == 0x7f)
      return 400;
  }

  cursor = line_end + 2;
  while (cursor < headers_end)
  {
    char *colon;
    char *value;
    char *value_end;

    line_end = find_bytes(cursor, (size_t)(headers_end + 2 - cursor), "\r\n", 2);
    if (line_end == NULL)
      return 400;
    *line_end = '\0';
    colon = strchr(cursor, ':');
    if (colon == NULL || colon == cursor)
      return 400;
    *colon = '\0';
    if (!is_http_token(cursor))
      return 400;
    if (h >= reqhdr + MAX_HEADERS - 1)
      return 431;

    value = colon + 1;
    while (*value == ' ' || *value == '\t')
      value++;
    value_end = line_end;
    while (value_end > value &&
           (value_end[-1] == ' ' || value_end[-1] == '\t'))
      *--value_end = '\0';
    {
      char *value_char;
      for (value_char = value; value_char < value_end; value_char++)
      {
        unsigned char ch = (unsigned char)*value_char;
        if ((ch < 0x20 && ch != '\t') || ch == 0x7f)
          return 400;
      }
    }

    h->name = cursor;
    h->value = value;
    h++;

    if (strcasecmp(cursor, "Host") == 0)
    {
      host_count++;
      if (host_count > 1 || *value == '\0')
        return 400;
    }
    else if (strcasecmp(cursor, "Content-Length") == 0)
    {
      size_t parsed_length;

      if (parse_content_length(value, &parsed_length) < 0)
        return 400;
      if (have_content_length && parsed_length != *content_length)
        return 400;
      *content_length = parsed_length;
      have_content_length = 1;
    }
    else if (strcasecmp(cursor, "Transfer-Encoding") == 0)
    {
      // 本服务器仅支持有界 Content-Length，不接受 chunked 等其它 framing。
      return 400;
    }

    cursor = line_end + 2;
  }
  h->name = NULL;
  h->value = NULL;
  if (strcmp(prot, "HTTP/1.1") == 0 && host_count != 1)
    return 400;
  return 0;
}

/// @brief 处理客户端请求
/// @param slot 客户端句柄 ID
static void respond(int slot)
{
  int clientfd = clients[slot];
  int status;
  char initial[INITIAL_REQUEST_SIZE + 1];
  request_buffer_t request = {.data = initial, .capacity = sizeof(initial) - 1};
  char *body_buffer = NULL;
  size_t body_received;
  size_t header_bytes;
  size_t content_length = 0;
  char *headers_end;
  struct timespec receive_deadline;
  FILE *stream = NULL;

  if (make_receive_deadline(&receive_deadline) < 0)
  {
    send_error_response(clientfd, 500, "Internal Server Error");
    goto cleanup;
  }

  status = receive_request(clientfd, &request, &receive_deadline, &headers_end);
  if (status == 0)
    status = parse_headers(request.data, headers_end, &content_length);
  if (status != 0)
  {
    if (status == 500)
    {
      log_error("cannot allocate HTTP header buffer");
      send_error_response(clientfd, 500, "Internal Server Error");
    }
    else if (status == 408)
      send_error_response(clientfd, 408, "Request Timeout");
    else if (status == 431)
      send_error_response(clientfd, 431, "Request Header Fields Too Large");
    else
      send_error_response(clientfd, 400, "Bad Request");
    goto cleanup;
  }

  header_bytes = (size_t)(headers_end - request.data) + 4;
  body_received = request.received - header_bytes;
  payload = request.data + header_bytes;
  if (content_length > request.capacity - header_bytes)
  {
    // 正文放不下时单独分配，保留与请求头同次读到的那部分正文。
    body_buffer = malloc(content_length + 1);
    if (body_buffer == NULL)
    {
      log_error("cannot allocate HTTP payload buffer");
      send_error_response(clientfd, 500, "Internal Server Error");
      goto cleanup;
    }
    memcpy(body_buffer, payload, body_received);
    payload = body_buffer;
  }
  while (body_received < content_length)
  {
    ssize_t count;
    int deadline_status = apply_receive_deadline(clientfd, &receive_deadline);

    if (deadline_status <= 0)
    {
      if (deadline_status == 0)
        send_error_response(clientfd, 408, "Request Timeout");
      else
        send_error_response(clientfd, 400, "Bad Request");
      goto cleanup;
    }
    count = recv(clientfd, payload + body_received, content_length - body_received, 0);
    if (count > 0)
    {
      body_received += (size_t)count;
      continue;
    }
    if (count < 0 && errno == EINTR)
      continue;
    if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
      send_error_response(clientfd, 408, "Request Timeout");
    else
      send_error_response(clientfd, 400, "Bad Request");
    goto cleanup;
  }

  payload_size = (int)content_length;
  payload[content_length] = '\0';

  // 先按原始 request-target 分割，避免解码后的 %3F 改变路径/查询结构。
  qs = strchr(uri, '?');
  if (qs)
    *qs++ = '\0';
  else
    qs = uri + strlen(uri);
  if (uri_unescape(uri, 0) < 0 || uri_unescape(qs, 1) < 0)
  {
    send_error_response(clientfd, 400, "Bad Request");
    goto cleanup;
  }

  log_info("\x1b[32m + [%s] %s\x1b[0m", method, uri);
  log_debug("[PAYLOAD_SIZE] %d", payload_size);

  stream = fdopen(clientfd, "w");
  if (stream == NULL)
  {
    log_error("fdopen() error: %s", strerror(errno));
    send_error_response(clientfd, 500, "Internal Server Error");
    goto cleanup;
  }

  g_client_fp = stream;
  route();

cleanup:
  g_client_fp = NULL;
  // fdopen 成功后由流独占描述符，即使 fclose 失败也不能再次 close。
  if (stream != NULL)
  {
    if (fclose(stream) != 0)
      log_warn("fclose(client) error: %s", strerror(errno));
  }
  else
    close(clientfd);

  // 解析可能中途失败，先清除所有指向请求缓冲区的借用指针。
  method = uri = qs = prot = payload = NULL;
  payload_size = 0;
  memset(reqhdr, 0, sizeof(reqhdr));
  free(body_buffer);
  if (request.data != initial)
    free(request.data);
}
