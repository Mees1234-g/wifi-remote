#include "remote_http.h"
#include <Arduino.h>
#include <cerrno>
#include <cstring>
#include <strings.h>
#ifdef ESP_PLATFORM
#include <lwip/sockets.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#ifndef SHELLY_PORT
#define SHELLY_PORT 80
#endif
#ifndef HTTPS_PORT
#define HTTPS_PORT 443
#endif
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

static const uint32_t TOTAL_MS = 3500;
static const size_t MAX_REPLY = 96 * 1024;

static bool waitFor(int fd, bool write, uint32_t start, uint32_t limit) {
  uint32_t used = millis() - start;
  if (used >= limit) return false;
  timeval tv = {(time_t)((limit - used) / 1000), (suseconds_t)((limit - used) % 1000 * 1000)};
  fd_set set;
  FD_ZERO(&set);
  FD_SET(fd, &set);
  return select(fd + 1, write ? nullptr : &set, write ? &set : nullptr, nullptr, &tv) > 0;
}

static std::string headerValue(const std::string &head, const char *name) {
  size_t n = strlen(name);
  for (size_t p = head.find("\r\n"); p != std::string::npos; p = head.find("\r\n", p + 2)) {
    if (strncasecmp(head.c_str() + p + 2, name, n) || head[p + 2 + n] != ':') continue;
    size_t from = head.find_first_not_of(' ', p + 3 + n), to = head.find("\r\n", p + 2);
    if (to == std::string::npos) to = head.size();
    return from < to ? head.substr(from, to - from) : "";
  }
  return "";
}

// Zet "chunked" om naar gewone tekst. false = nog niet compleet.
static bool unchunk(const std::string &in, std::string &out) {
  out.clear();
  size_t p = 0;
  while (true) {
    size_t eol = in.find("\r\n", p);
    if (eol == std::string::npos) return false;
    size_t len = strtoul(in.c_str() + p, nullptr, 16);
    if (!len) return true;
    if (len > MAX_REPLY || eol + 2 + len + 2 > in.size()) return false;
    out.append(in, eol + 2, len);
    p = eol + 2 + len + 2;
  }
}

static bool openSocket(int fd, const char *ip, uint16_t port, uint32_t start, uint32_t connectMs) {
  sockaddr_in to = {};
  to.sin_family = AF_INET;
  to.sin_port = htons(port);
  if (inet_pton(AF_INET, ip, &to.sin_addr) != 1) return false;
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
  if (connect(fd, (sockaddr *)&to, sizeof(to)) == 0) return true;
  if (errno != EINPROGRESS || !waitFor(fd, true, start, connectMs)) return false;
  int err = 0;
  socklen_t len = sizeof(err);
  return getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && !err;
}

static bool again(int n) { return n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK); }

// Leest één antwoord. take(buf, n) geeft het aantal bytes, 0 = einde, -1 = fout of te laat.
template <class Take> static bool readReply(Take take, HttpReply &r) {
  std::string data, head;
  size_t bodyAt = 0;
  long length = -1;
  bool chunked = false;
  char buf[1024];
  while (true) {
    int n = take(buf, sizeof(buf));
    if (n < 0) return false;
    data.append(buf, n);
    if (data.size() > MAX_REPLY) return false;
    if (!bodyAt) {
      size_t end = data.find("\r\n\r\n");
      if (end != std::string::npos) {
        head = data.substr(0, end);
        bodyAt = end + 4;
        std::string len = headerValue(head, "Content-Length");
        if (!len.empty()) length = strtol(len.c_str(), nullptr, 10);
        if (length > (long)MAX_REPLY) return false;
        if (length > 0) data.reserve(bodyAt + length);
        chunked = !strncasecmp(headerValue(head, "Transfer-Encoding").c_str(), "chunked", 7);
        if (strncmp(head.c_str(), "HTTP/1.", 7) || head.size() < 12) return false;
        r.authenticate = headerValue(head, "WWW-Authenticate");
      }
    }
    if (bodyAt) {
      bool done = false;
      // Pas uitpakken als het laatste stuk binnen is, anders kost het bij elk stukje opnieuw tijd.
      if (chunked) done = data.size() >= 5 && !data.compare(data.size() - 4, 4, "\r\n\r\n") && unchunk(data.substr(bodyAt), r.body);
      else if (length >= 0 && data.size() - bodyAt >= (size_t)length) done = true;
      else if (length < 0 && !n) done = true;
      if (done) {
        if (!chunked) {
          data.erase(0, bodyAt);
          if (length >= 0) data.resize(length);
          r.body.swap(data);
        }
        r.code = atoi(head.c_str() + 9);
        return true;
      }
    }
    if (!n) return false;
  }
}

static std::string requestText(const char *ip, const char *path, const std::string &headers, const std::string *body) {
  std::string q = std::string(body ? "POST " : "GET ") + path + " HTTP/1.1\r\nHost: " + ip + "\r\n" + headers;
  if (body) q += "Content-Type: application/json\r\nContent-Length: " + std::to_string(body->size()) + "\r\n";
  q += "\r\n";
  if (body) q += *body;
  return q;
}

HttpReply httpGet(const char *ip, const char *path, const std::string &authorization, const std::string *body, uint32_t connectMs) {
  HttpReply r;
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return r;
  std::string request = requestText(ip, path, "Connection: close\r\n" + (authorization.empty() ? "" : "Authorization: " + authorization + "\r\n"), body);
  uint32_t start = millis();
  bool ok = openSocket(fd, ip, SHELLY_PORT, start, connectMs);
  for (size_t sent = 0; ok && sent < request.size();) {
    if (!waitFor(fd, true, start, TOTAL_MS)) ok = false;
    else {
      int n = send(fd, request.data() + sent, request.size() - sent, MSG_NOSIGNAL);
      if (n > 0) sent += n;
      else if (!again(n)) ok = false;
    }
  }
  auto take = [&](char *buf, size_t size) {
    while (waitFor(fd, false, start, TOTAL_MS)) {
      int n = recv(fd, buf, size, 0);
      if (!again(n)) return n;
    }
    return -1;
  };
  if (!ok || !readReply(take, r)) r = HttpReply();
  close(fd);
  return r;
}

// ── HTTPS ────────────────────────────────────────────────
#if defined(ESP_PLATFORM)
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>

static const uint32_t TLS_CONNECT_MS = 2000;
static const uint32_t TLS_TOTAL_MS = 6000;

// De CA van VEXON mag alleen lokale namen ondertekenen ("name constraints"). mbedTLS kent die
// beperking niet en weigert het certificaat dan. Precies die ene uitbreiding laten we door;
// de handtekening wordt gewoon gecontroleerd tegen de vastgelegde CA.
static int allowNameConstraints(void *, mbedtls_x509_crt const *, mbedtls_x509_buf const *oid, int, const unsigned char *, const unsigned char *) {
  static const unsigned char NC[] = {0x55, 0x1d, 0x1e};
  return oid->len == 3 && !memcmp(oid->p, NC, 3) ? 0 : MBEDTLS_ERR_X509_FEATURE_UNAVAILABLE;
}
// Ook voor de certificaten die de server tijdens het verbinden meestuurt (zie -Wl,--wrap in platformio.ini).
extern "C" int __wrap_mbedtls_x509_crt_parse_der_nocopy(mbedtls_x509_crt *chain, const unsigned char *buf, size_t len) {
  return mbedtls_x509_crt_parse_der_with_ext_cb(chain, buf, len, 0, allowNameConstraints, nullptr);
}

struct Tls {
  mbedtls_ssl_context ssl;
  mbedtls_ssl_config conf;
  mbedtls_x509_crt ca;
};

static int tlsSend(void *ctx, const unsigned char *buf, size_t len) {
  int n = send(*(int *)ctx, buf, len, MSG_NOSIGNAL);
  return again(n) ? MBEDTLS_ERR_SSL_WANT_WRITE : n < 0 ? MBEDTLS_ERR_SSL_INTERNAL_ERROR : n;
}
static int tlsRecv(void *ctx, unsigned char *buf, size_t len) {
  int n = recv(*(int *)ctx, buf, len, 0);
  return again(n) ? MBEDTLS_ERR_SSL_WANT_READ : n < 0 ? MBEDTLS_ERR_SSL_INTERNAL_ERROR : n;
}

void HttpsLink::close() {
  if (tls) {
    Tls *t = (Tls *)tls;
    mbedtls_ssl_free(&t->ssl);
    mbedtls_ssl_config_free(&t->conf);
    mbedtls_x509_crt_free(&t->ca);
    delete t;
    tls = nullptr;
  }
  if (fd >= 0) ::close(fd);
  fd = -1;
}

bool HttpsLink::open(const char *ip, const std::string &caDer) {
  close();
  untrusted = false;
  uint32_t start = millis();
  fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0 || !openSocket(fd, ip, HTTPS_PORT, start, TLS_CONNECT_MS)) {
    close();
    return false;
  }
  psa_crypto_init();
  Tls *t = new Tls;
  tls = t;
  mbedtls_ssl_init(&t->ssl);
  mbedtls_ssl_config_init(&t->conf);
  mbedtls_x509_crt_init(&t->ca);
  int e = mbedtls_x509_crt_parse_der_with_ext_cb(&t->ca, (const unsigned char *)caDer.data(), caDer.size(), 1, allowNameConstraints, nullptr);
  if (!e) e = mbedtls_ssl_config_defaults(&t->conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
  mbedtls_ssl_conf_authmode(&t->conf, MBEDTLS_SSL_VERIFY_REQUIRED);
  mbedtls_ssl_conf_ca_chain(&t->conf, &t->ca, nullptr);
  if (!e) e = mbedtls_ssl_setup(&t->ssl, &t->conf);
  // Geen naamcontrole: deze CA ondertekent alleen de miniserver zelf.
  if (!e) e = mbedtls_ssl_set_hostname(&t->ssl, nullptr);
  mbedtls_ssl_set_bio(&t->ssl, &fd, tlsSend, tlsRecv, nullptr);
  while (!e) {
    e = mbedtls_ssl_handshake(&t->ssl);
    if (!e) break;
    if ((e == MBEDTLS_ERR_SSL_WANT_READ || e == MBEDTLS_ERR_SSL_WANT_WRITE) && waitFor(fd, e == MBEDTLS_ERR_SSL_WANT_WRITE, start, TLS_TOTAL_MS)) e = 0;
  }
  if (!e) {
    openIp = ip;
    return true;
  }
  Serial.printf("HTTPS: verbinden mislukt (-0x%04x)\n", -e);
  untrusted = e == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED;
  close();
  return false;
}

HttpReply HttpsLink::once(const char *, const std::string &request) {
  HttpReply r;
  mbedtls_ssl_context *ssl = &((Tls *)tls)->ssl;
  uint32_t start = millis();
  for (size_t sent = 0; sent < request.size();) {
    int n = mbedtls_ssl_write(ssl, (const unsigned char *)request.data() + sent, request.size() - sent);
    if (n > 0) sent += n;
    else if ((n != MBEDTLS_ERR_SSL_WANT_WRITE && n != MBEDTLS_ERR_SSL_WANT_READ) || !waitFor(fd, n == MBEDTLS_ERR_SSL_WANT_WRITE, start, TLS_TOTAL_MS)) return r;
  }
  auto take = [&](char *buf, size_t size) {
    while (true) {
      int n = mbedtls_ssl_read(ssl, (unsigned char *)buf, size);
      if (n > 0) return n;
      if (n == 0 || n == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) return 0;
      if (n == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) continue;
      if (n != MBEDTLS_ERR_SSL_WANT_READ && n != MBEDTLS_ERR_SSL_WANT_WRITE) return -1;
      if (!waitFor(fd, n == MBEDTLS_ERR_SSL_WANT_WRITE, start, TLS_TOTAL_MS)) return -1;
    }
  };
  if (!readReply(take, r)) r = HttpReply();
  return r;
}
#else
// Test op een pc: zonder TLS, tegen een nagemaakte miniserver.
void HttpsLink::close() {}
bool HttpsLink::open(const char *ip, const std::string &) { openIp = ip; tls = this; return true; }
HttpReply HttpsLink::once(const char *ip, const std::string &request) {
  HttpReply r;
  int s = socket(AF_INET, SOCK_STREAM, 0);
  uint32_t start = millis();
  if (openSocket(s, ip, HTTPS_PORT, start, 1000) && send(s, request.data(), request.size(), MSG_NOSIGNAL) == (int)request.size()) {
    auto take = [&](char *buf, size_t size) {
      while (waitFor(s, false, start, TOTAL_MS)) {
        int n = recv(s, buf, size, 0);
        if (!again(n)) return n;
      }
      return -1;
    };
    if (!readReply(take, r)) r = HttpReply();
  }
  ::close(s);
  return r;
}
#endif

HttpReply HttpsLink::request(const char *ip, const std::string &caDer, const char *path, const std::string &headers, const std::string *postBody) {
  std::string q = requestText(ip, path, headers, postBody);
  bool reused = tls && openIp == ip;
  if (!reused && !open(ip, caDer)) return HttpReply();
  HttpReply r = once(ip, q);
  // De server kan een stille verbinding hebben gesloten. Alleen opvragen doen we dan nog eens;
  // een opdracht niet, die zou anders dubbel uitgevoerd kunnen worden.
  if (!r.code) {
    close();
    if (reused && !postBody && open(ip, caDer)) r = once(ip, q);
    if (!r.code) close();
  }
  return r;
}
