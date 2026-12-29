#pragma once
// Klein HTTP(S)-verzoek met harde tijdslimieten. Dezelfde code draait in de test op een pc.
#include <cstdint>
#include <string>

struct HttpReply {
  int code = 0;                // 0 = geen verbinding of geen geldig antwoord
  std::string body;
  std::string authenticate;    // WWW-Authenticate bij code 401
};

// Zonder TLS, met een nieuwe verbinding per verzoek. Met body wordt het een POST (JSON).
HttpReply httpGet(const char *ip, const char *path, const std::string &authorization = "",
                  const std::string *body = nullptr, uint32_t connectMs = 1500);

// Verbinding die open blijft, met TLS. Alleen geldig als de server een certificaat heeft
// dat door ónze CA is ondertekend (caDer, vastgelegd bij het koppelen).
class HttpsLink {
public:
  ~HttpsLink() { close(); }
  // postBody nullptr = GET. Extra koppen eindigen elk op \r\n.
  HttpReply request(const char *ip, const std::string &caDer, const char *path, const std::string &headers,
                    const std::string *postBody = nullptr);
  void close();
  bool untrusted = false;      // de server heeft een ander certificaat dan bij het koppelen
private:
  bool open(const char *ip, const std::string &caDer);
  HttpReply once(const char *ip, const std::string &request);
  void *tls = nullptr;
  int fd = -1;
  std::string openIp;
};
