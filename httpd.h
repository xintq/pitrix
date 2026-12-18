#ifndef _HTTPD_H___
#define _HTTPD_H___

#include <stdio.h>
#include <string.h>

#define MAX_HEADERS 64

// Client request
extern char *method, // "GET" or "POST"
    *uri,            // "/index.html" things before '?'
    *qs,             // "a=1&b=2" things after  '?'
    *prot,           // "HTTP/1.1"
    *payload;        // for POST

extern int payload_size;
extern FILE* g_client_fp;

// Server control functions
void serve_forever(const char *port);
int http_server_running(void);
int http_sse_acquire(void);
void http_sse_release(void);

char *request_header(const char *name);

typedef struct {
  char *name, *value;
} header_t;
extern header_t reqhdr[MAX_HEADERS];
header_t *request_headers(void);

// user shall implement this function
void route();

// Response
#define RESPONSE_PROTOCOL "HTTP/1.1"

// #define HTTP_200 printf("%s 200 OK\t\n\n", RESPONSE_PROTOCOL)
#define HTTP_200                                              \
  {                                                           \
    fprintf(g_client_fp, "%s 200 OK\r\n", RESPONSE_PROTOCOL); \
    fprintf(g_client_fp, "\r\n");                             \
  }
// #define HTTP_201 printf("%s 201 Created\n\n", RESPONSE_PROTOCOL)
#define HTTP_201                                                   \
  {                                                                \
    fprintf(g_client_fp, "%s 201 Created\r\n", RESPONSE_PROTOCOL); \
    fprintf(g_client_fp, "\r\n");                                  \
  }
// #define HTTP_404 printf("%s 404 Not found\n\n", RESPONSE_PROTOCOL)
#define HTTP_404                                                              \
  {                                                                           \
    fprintf(g_client_fp, "%s 404 Not found\r\n", RESPONSE_PROTOCOL);          \
    fprintf(g_client_fp, "\r\n");                                             \
    fprintf(g_client_fp, "<html><body><h1>404 Not found</h1></body></html>"); \
  }
// #define HTTP_500 printf("%s 500 Internal Server Error\n\n", RESPONSE_PROTOCOL)
#define HTTP_500                                                                          \
  {                                                                                       \
    fprintf(g_client_fp, "%s 500 Internal Server Error\r\n", RESPONSE_PROTOCOL);          \
    fprintf(g_client_fp, "\r\n");                                                         \
    fprintf(g_client_fp, "<html><body><h1>500 Internal Server Error</h1></body></html>"); \
  }
// some interesting macro for `route()`
#define ROUTE_START() if (0) {
#define ROUTE(METHOD, URI)                                                     \
  }                                                                            \
  else if (strcmp(URI, uri) == 0 && strcmp(METHOD, method) == 0) {
#define GET(URI) ROUTE("GET", URI)
#define POST(URI) ROUTE("POST", URI)
#define ROUTE_END()                                                            \
  }                                                                            \
  else HTTP_500;

#endif