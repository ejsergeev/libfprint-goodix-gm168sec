/* gm168-matchd — relay between the libfprint GM168SEC driver and the vendor matcher.
 *
 * Owns a Unix stream socket (its own, or one passed by systemd socket activation) and
 * forwards framed requests to gm168-matchd-engine.exe, which runs under Wine and loads
 * the machine owner's copy of GoodixEngineAdapter.dll. One client at a time; the engine
 * process is kept warm between clients and restarted if it dies, hangs, or has to be
 * initialised with a different dark reference.
 *
 * Frame: request  = u32 op, u32 len, payload     reply = i32 status, u32 len, payload
 * (little endian; see protocol.md).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#define OP_INIT          1
#define ST_ENGINE_GONE   7           /* engine restarted: caller must INIT again */
#define RAW_BYTES        (80 * 64 * 2)
#define MAX_PAYLOAD      (16u << 20)
#define ENGINE_TIMEOUT_MS 15000
#define START_TIMEOUT_MS  60000      /* first Wine start creates the prefix */

static const char *opt_wine = "wine64";
static const char *opt_engine = "/usr/local/lib/gm168-matchd/gm168-matchd-engine.exe";
static const char *opt_dll = "/usr/local/share/gm168-matchd/GoodixEngineAdapter.dll";
static const char *opt_socket = "/run/gm168-matchd.sock";
static int opt_native = 0;            /* --native: run the engine directly, no Wine */

static pid_t   eng_pid = -1;
static int     eng_in = -1, eng_out = -1;
static int     eng_inited;
static uint8_t eng_bg[RAW_BYTES];

static void engine_stop(void) {
  if (eng_in >= 0) close(eng_in);
  if (eng_out >= 0) close(eng_out);
  eng_in = eng_out = -1;
  if (eng_pid > 0) { kill(eng_pid, SIGKILL); waitpid(eng_pid, NULL, 0); }
  eng_pid = -1; eng_inited = 0;
}

static int engine_start(void) {
  int to_child[2], from_child[2];
  char *exe = NULL, *dll = NULL;
  engine_stop();
  if (pipe2(to_child, O_CLOEXEC) || pipe2(from_child, O_CLOEXEC)) return -1;
  if (asprintf(&exe, "%s", opt_engine) < 0 || asprintf(&dll, "Z:%s", opt_dll) < 0) return -1;
  eng_pid = fork();
  if (eng_pid < 0) return -1;
  if (eng_pid == 0) {
    dup2(to_child[0], 0); dup2(from_child[1], 1);
    setenv("WINEDEBUG", "-all", 0);
    setenv("WINEDLLOVERRIDES", "mscoree,mshtml=", 0);   /* no Mono/Gecko prompts */
    if (opt_native) execlp(opt_engine, opt_engine, (char *) NULL);
    else            execlp(opt_wine, opt_wine, exe, dll, (char *) NULL);
    _exit(127);
  }
  close(to_child[0]); close(from_child[1]);
  eng_in = to_child[1]; eng_out = from_child[0];
  free(exe); free(dll);
  return 0;
}

static int read_full(int fd, void *buf, size_t n, int timeout_ms) {
  uint8_t *p = buf;
  while (n) {
    struct pollfd pfd = { .fd = fd, .events = POLLIN };
    int pr = poll(&pfd, 1, timeout_ms);
    if (pr == 0) return -2;
    if (pr < 0) { if (errno == EINTR) continue; return -1; }
    ssize_t r = read(fd, p, n);
    if (r == 0) return -1;
    if (r < 0) { if (errno == EINTR) continue; return -1; }
    p += r; n -= (size_t) r;
  }
  return 0;
}
static int write_full(int fd, const void *buf, size_t n) {
  const uint8_t *p = buf;
  while (n) {
    ssize_t r = write(fd, p, n);
    if (r < 0) { if (errno == EINTR) continue; return -1; }
    p += r; n -= (size_t) r;
  }
  return 0;
}

/* One request/reply exchange with the engine. Returns 0 and a malloc'd reply. */
static int engine_call(uint32_t op, const uint8_t *payload, uint32_t len,
                       int32_t *status, uint8_t **reply, uint32_t *rlen, int timeout_ms) {
  uint8_t hdr[8];
  *reply = NULL; *rlen = 0;
  memcpy(hdr, &op, 4); memcpy(hdr + 4, &len, 4);
  if (write_full(eng_in, hdr, 8) || (len && write_full(eng_in, payload, len))) return -1;
  if (read_full(eng_out, hdr, 8, timeout_ms)) return -1;
  memcpy(status, hdr, 4); memcpy(rlen, hdr + 4, 4);
  if (*rlen > MAX_PAYLOAD) return -1;
  if (*rlen) {
    *reply = malloc(*rlen);
    if (!*reply || read_full(eng_out, *reply, *rlen, timeout_ms)) { free(*reply); *reply = NULL; return -1; }
  }
  return 0;
}

static int client_reply(int fd, int32_t status, const uint8_t *payload, uint32_t len) {
  uint8_t hdr[8];
  memcpy(hdr, &status, 4); memcpy(hdr + 4, &len, 4);
  if (write_full(fd, hdr, 8)) return -1;
  return len ? write_full(fd, payload, len) : 0;
}

static void serve(int cfd) {
  uint8_t *payload = NULL; uint32_t cap = 0;
  for (;;) {
    uint8_t hdr[8]; uint32_t op, len; int32_t status; uint8_t *reply; uint32_t rlen;
    if (read_full(cfd, hdr, 8, -1)) break;
    memcpy(&op, hdr, 4); memcpy(&len, hdr + 4, 4);
    if (len > MAX_PAYLOAD) break;
    if (len > cap) { free(payload); payload = malloc(len); cap = len; if (!payload) break; }
    if (len && read_full(cfd, payload, len, ENGINE_TIMEOUT_MS)) break;

    int timeout = ENGINE_TIMEOUT_MS;
    if (op == OP_INIT && len == RAW_BYTES) {
      /* A different dark reference needs a fresh engine (see the engine's do_init). */
      if (eng_pid > 0 && eng_inited && memcmp(eng_bg, payload, RAW_BYTES) != 0) engine_stop();
      if (eng_pid <= 0) { if (engine_start()) { client_reply(cfd, ST_ENGINE_GONE, NULL, 0); continue; } }
      timeout = START_TIMEOUT_MS;
    } else if (eng_pid <= 0 || !eng_inited) {
      if (client_reply(cfd, ST_ENGINE_GONE, NULL, 0)) break;
      continue;
    }
    if (engine_call(op, payload, len, &status, &reply, &rlen, timeout)) {
      fprintf(stderr, "gm168-matchd: engine failed during op %u, restarting on next INIT\n", op);
      engine_stop();
      if (client_reply(cfd, ST_ENGINE_GONE, NULL, 0)) break;
      continue;
    }
    if (op == OP_INIT && status == 0) { memcpy(eng_bg, payload, RAW_BYTES); eng_inited = 1; }
    int r = client_reply(cfd, status, reply, rlen);
    free(reply);
    if (r) break;
  }
  free(payload);
}

static int listen_socket(void) {
  const char *lf = getenv("LISTEN_FDS"), *lp = getenv("LISTEN_PID");
  if (lf && lp && atoi(lf) >= 1 && (pid_t) atol(lp) == getpid()) return 3;   /* systemd */
  struct sockaddr_un sa = { .sun_family = AF_UNIX };
  if (strlen(opt_socket) >= sizeof sa.sun_path) { fprintf(stderr, "socket path too long\n"); return -1; }
  strcpy(sa.sun_path, opt_socket);
  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return -1;
  unlink(opt_socket);
  mode_t old = umask(0177);                /* socket is 0600: only its owner may connect */
  int r = bind(fd, (struct sockaddr *) &sa, sizeof sa);
  umask(old);
  if (r || listen(fd, 4)) { perror("gm168-matchd: bind/listen"); close(fd); return -1; }
  return fd;
}

int main(int argc, char **argv) {
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--wine") && i + 1 < argc) opt_wine = argv[++i];
    else if (!strcmp(argv[i], "--engine") && i + 1 < argc) opt_engine = argv[++i];
    else if (!strcmp(argv[i], "--dll") && i + 1 < argc) opt_dll = argv[++i];
    else if (!strcmp(argv[i], "--socket") && i + 1 < argc) opt_socket = argv[++i];
    else if (!strcmp(argv[i], "--native")) opt_native = 1;
    else {
      fprintf(stderr, "usage: gm168-matchd [--socket PATH] [--native] [--dll PATH] [--engine PATH] [--wine CMD]\n");
      return 2;
    }
  }
  if (!opt_native && access(opt_dll, R_OK)) { fprintf(stderr, "gm168-matchd: cannot read %s: %s\n", opt_dll, strerror(errno)); return 1; }
  if (access(opt_engine, R_OK)) { fprintf(stderr, "gm168-matchd: cannot read %s: %s\n", opt_engine, strerror(errno)); return 1; }
  signal(SIGPIPE, SIG_IGN);
  int lfd = listen_socket();
  if (lfd < 0) return 1;
  for (;;) {
    int cfd = accept4(lfd, NULL, NULL, SOCK_CLOEXEC);
    if (cfd < 0) { if (errno == EINTR) continue; perror("gm168-matchd: accept"); return 1; }
    serve(cfd);
    close(cfd);
  }
}
