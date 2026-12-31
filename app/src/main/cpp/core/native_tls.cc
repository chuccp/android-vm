#include "core/native_tls.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <mutex>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <vector>

#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/error.h"
#include "mbedtls/net_sockets.h"
#include "mbedtls/oid.h"
#include "mbedtls/pk.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"

#if defined(__ANDROID__)
#include <android/log.h>
#define NT_LOG(...) __android_log_print(ANDROID_LOG_INFO, "NestVmTlsNative", __VA_ARGS__)
#define NT_LOGW(...) __android_log_print(ANDROID_LOG_WARN, "NestVmTlsNative", __VA_ARGS__)
#else
#define NT_LOG(...) do {} while (0)
#define NT_LOGW(...) do {} while (0)
#endif

namespace nestvm::runtime {
namespace {

struct ConnImpl {
  mbedtls_ssl_config conf;
  mbedtls_ssl_context ssl;
  mbedtls_ctr_drbg_context drbg;
  bool conf_inited = false;
  bool ssl_inited = false;
  bool drbg_inited = false;

  ~ConnImpl() {
    if (ssl_inited) mbedtls_ssl_free(&ssl);
    if (conf_inited) mbedtls_ssl_config_free(&conf);
    if (drbg_inited) mbedtls_ctr_drbg_free(&drbg);
  }
};

std::mutex g_init_mu;
bool g_init_tried = false;
bool g_init_ok = false;
mbedtls_entropy_context g_entropy;
mbedtls_ctr_drbg_context g_global_drbg;
std::mutex g_rng_mu;

std::mutex g_ctx_mu;
mbedtls_x509_crt g_ca_chain;
bool g_ca_inited = false;
bool g_anchors_loaded = false;
bool g_entropy_inited = false;

long long NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// 每条连接仍持有独立 DRBG（避免跨线程共享状态），但种子由全局 DRBG 快速派生，
// 避免每个连接都触发一次系统熵源读取。全局 DRBG 只在初始化时读取系统熵。
int SharedDrbgEntropy(void* /*ctx*/, unsigned char* out, size_t len) {
  std::lock_guard<std::mutex> lock(g_rng_mu);
  return mbedtls_ctr_drbg_random(&g_global_drbg, out, len);
}

int BioSend(void* ctx, const unsigned char* buf, size_t len) {
  auto* conn = static_cast<NativeTlsConn*>(ctx);
  if (conn->closing.load(std::memory_order_acquire)) {
    return MBEDTLS_ERR_NET_SEND_FAILED;
  }
  ssize_t n = ::send(conn->fd, buf, len, MSG_NOSIGNAL);
  if (n >= 0) return static_cast<int>(n);
  if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
    return MBEDTLS_ERR_SSL_WANT_WRITE;
  }
  return MBEDTLS_ERR_NET_SEND_FAILED;
}

int BioRecv(void* ctx, unsigned char* buf, size_t len) {
  auto* conn = static_cast<NativeTlsConn*>(ctx);
  if (conn->closing.load(std::memory_order_acquire)) {
    return MBEDTLS_ERR_NET_RECV_FAILED;
  }
  ssize_t n = ::recv(conn->fd, buf, len, 0);
  if (n >= 0) return static_cast<int>(n);
  if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
    return MBEDTLS_ERR_SSL_WANT_READ;
  }
  return MBEDTLS_ERR_NET_RECV_FAILED;
}

std::string TlsErrorText(int code) {
  char buf[256] = {0};
  mbedtls_strerror(code, buf, sizeof(buf));
  if (buf[0] == '\0') {
    std::snprintf(buf, sizeof(buf), "TLS error -0x%x", -code);
  }
  return std::string(buf);
}

std::string Base64Encode(const std::string& in) {
  static const char kTab[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((in.size() + 2) / 3 * 4);
  size_t i = 0;
  while (i + 3 <= in.size()) {
    unsigned v = (static_cast<unsigned char>(in[i]) << 16) |
                 (static_cast<unsigned char>(in[i + 1]) << 8) |
                 static_cast<unsigned char>(in[i + 2]);
    out.push_back(kTab[(v >> 18) & 63]);
    out.push_back(kTab[(v >> 12) & 63]);
    out.push_back(kTab[(v >> 6) & 63]);
    out.push_back(kTab[v & 63]);
    i += 3;
  }
  if (i < in.size()) {
    unsigned v = static_cast<unsigned char>(in[i]) << 16;
    if (i + 1 < in.size()) {
      v |= static_cast<unsigned char>(in[i + 1]) << 8;
    }
    out.push_back(kTab[(v >> 18) & 63]);
    out.push_back(kTab[(v >> 12) & 63]);
    out.push_back(i + 1 < in.size() ? kTab[(v >> 6) & 63] : '=');
    out.push_back('=');
  }
  return out;
}

int B64Val(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

std::string Base64Decode(const std::string& in) {
  std::string out;
  out.reserve(in.size() * 3 / 4);
  int vals[4];
  int n = 0;
  for (char c : in) {
    if (c == '=' || c == '\r' || c == '\n' || c == ' ') continue;
    int v = B64Val(c);
    if (v < 0) continue;
    vals[n++] = v;
    if (n == 4) {
      unsigned x = (vals[0] << 18) | (vals[1] << 12) | (vals[2] << 6) | vals[3];
      out.push_back(static_cast<char>((x >> 16) & 0xFF));
      out.push_back(static_cast<char>((x >> 8) & 0xFF));
      out.push_back(static_cast<char>(x & 0xFF));
      n = 0;
    }
  }
  if (n == 2) {
    out.push_back(static_cast<char>((vals[0] << 2) | (vals[1] >> 4)));
  } else if (n == 3) {
    out.push_back(static_cast<char>((vals[0] << 2) | (vals[1] >> 4)));
    out.push_back(static_cast<char>(((vals[1] & 0xF) << 4) | (vals[2] >> 2)));
  }
  return out;
}

std::string HexEncode(const unsigned char* data, size_t len) {
  static const char kHex[] = "0123456789abcdef";
  std::string out;
  out.reserve(len * 2);
  for (size_t i = 0; i < len; ++i) {
    out.push_back(kHex[data[i] >> 4]);
    out.push_back(kHex[data[i] & 0xF]);
  }
  return out;
}

std::string HexEncode(const std::string& in) {
  return HexEncode(reinterpret_cast<const unsigned char*>(in.data()), in.size());
}

std::string B64(const std::string& s) { return Base64Encode(s); }

// ---- 最小 DER 解析：从证书 DER 提取 SAN（dNSName=2 / iPAddress=7） ----
struct DerTlv {
  uint8_t tag = 0;
  size_t start = 0;
  size_t len = 0;
  size_t next = 0;
};

bool ReadDer(const std::string& der, size_t pos, size_t limit, DerTlv* out) {
  if (pos >= limit) return false;
  uint8_t tag = static_cast<uint8_t>(der[pos++]);
  if (pos >= limit) return false;
  size_t len = 0;
  uint8_t b = static_cast<uint8_t>(der[pos++]);
  if ((b & 0x80) == 0) {
    len = b;
  } else {
    int n = b & 0x7F;
    if (n == 0 || n > 4 || pos + static_cast<size_t>(n) > limit) return false;
    for (int i = 0; i < n; ++i) {
      len = (len << 8) | static_cast<uint8_t>(der[pos++]);
    }
  }
  if (pos + len > limit) return false;
  out->tag = tag;
  out->start = pos;
  out->len = len;
  out->next = pos + len;
  return true;
}

void AppendSanFromExtension(const std::string& der, size_t ext_value_pos,
                            size_t ext_value_len,
                            std::vector<std::pair<int, std::string>>* out) {
  size_t limit = ext_value_pos + ext_value_len;
  DerTlv seq;
  if (!ReadDer(der, ext_value_pos, limit, &seq) || seq.tag != 0x30) return;
  size_t p = seq.start;
  size_t seq_end = seq.start + seq.len;
  while (p < seq_end) {
    DerTlv gn;
    if (!ReadDer(der, p, seq_end, &gn)) break;
    p = gn.next;
    int type = -1;
    if (gn.tag == 0x82) type = 2;
    else if (gn.tag == 0x87) type = 7;
    else if (gn.tag == 0x81) type = 1;
    if (type == -1) continue;
    if (type == 7) {
      if (gn.len == 4) {
        char buf[64] = {0};
        inet_ntop(AF_INET, der.data() + gn.start, buf, sizeof(buf));
        out->emplace_back(type, std::string(buf));
      } else if (gn.len == 16) {
        char buf[128] = {0};
        inet_ntop(AF_INET6, der.data() + gn.start, buf, sizeof(buf));
        out->emplace_back(type, std::string(buf));
      }
    } else {
      out->emplace_back(type, der.substr(gn.start, gn.len));
    }
  }
}

std::vector<std::pair<int, std::string>> ParseSansFromDer(const std::string& der) {
  std::vector<std::pair<int, std::string>> out;
  DerTlv cert;
  if (!ReadDer(der, 0, der.size(), &cert) || cert.tag != 0x30) return out;
  DerTlv tbs;
  if (!ReadDer(der, cert.start, cert.next, &tbs) || tbs.tag != 0x30) return out;
  size_t p = tbs.start;
  size_t end = tbs.start + tbs.len;
  DerTlv item;
  // 可选 [0] version 后依次是 serial/signature/issuer/validity/subject/SPKI。
  if (!ReadDer(der, p, end, &item)) return out;
  if (item.tag == 0xA0) p = item.next;
  for (int i = 0; i < 6; ++i) {
    if (!ReadDer(der, p, end, &item)) return out;
    p = item.next;
  }
  while (p < end) {
    if (!ReadDer(der, p, end, &item)) break;
    p = item.next;
    if (item.tag != 0xA3) continue;
    DerTlv exts;
    if (!ReadDer(der, item.start, item.next, &exts) || exts.tag != 0x30) continue;
    size_t ep = exts.start;
    size_t eend = exts.start + exts.len;
    while (ep < eend) {
      DerTlv ext;
      if (!ReadDer(der, ep, eend, &ext) || ext.tag != 0x30) break;
      ep = ext.next;
      size_t fp = ext.start;
      size_t fend = ext.start + ext.len;
      DerTlv oid;
      if (!ReadDer(der, fp, fend, &oid) || oid.tag != 0x06) continue;
      fp = oid.next;
      bool is_san = oid.len == 3 &&
                    static_cast<uint8_t>(der[oid.start + 0]) == 0x55 &&
                    static_cast<uint8_t>(der[oid.start + 1]) == 0x1D &&
                    static_cast<uint8_t>(der[oid.start + 2]) == 0x11;
      DerTlv val;
      if (!ReadDer(der, fp, fend, &val)) continue;
      if (val.tag == 0x01) {
        if (!ReadDer(der, val.next, fend, &val)) continue;
      }
      if (is_san && val.tag == 0x04) {
        AppendSanFromExtension(der, val.start, val.len, &out);
      }
    }
  }
  return out;
}

// 从证书 DER 中提取 SubjectPublicKeyInfo 原始 DER（TLV 整体）。
bool ExtractSpkiFromDer(const std::string& der, std::string* out) {
  DerTlv cert;
  if (!ReadDer(der, 0, der.size(), &cert) || cert.tag != 0x30) return false;
  DerTlv tbs;
  if (!ReadDer(der, cert.start, cert.next, &tbs) || tbs.tag != 0x30) return false;
  size_t p = tbs.start;
  size_t end = tbs.start + tbs.len;
  DerTlv item;
  if (!ReadDer(der, p, end, &item)) return false;
  if (item.tag == 0xA0) p = item.next;
  for (int i = 0; i < 6; ++i) {
    size_t tlv_start = p;
    if (!ReadDer(der, p, end, &item)) return false;
    p = item.next;
    if (i == 5) {
      out->assign(der.data() + tlv_start, item.next - tlv_start);
      return true;
    }
  }
  return false;
}

bool ParseAnchorMetadataLocked(const std::string& metadata, std::string* error) {
  if (!g_init_ok) {
    if (error) *error = "native TLS not initialized";
    return false;
  }
  if (!g_ca_inited) {
    mbedtls_x509_crt_init(&g_ca_chain);
    g_ca_inited = true;
  }
  size_t added = 0;
  size_t pos = 0;
  while (pos <= metadata.size()) {
    size_t end = metadata.find('\n', pos);
    if (end == std::string::npos) end = metadata.size();
    std::string line = metadata.substr(pos, end - pos);
    pos = end + 1;
    if (line.compare(0, 5, "cert=") != 0) continue;
    std::string value = line.substr(5);
    std::vector<std::string> fields;
    size_t start = 0;
    for (int i = 0; i < 12; ++i) {
      size_t bar = value.find('|', start);
      if (bar == std::string::npos) break;
      fields.push_back(value.substr(start, bar - start));
      start = bar + 1;
    }
    fields.push_back(value.substr(start));
    if (fields.size() < 13) continue;
    std::string der = Base64Decode(fields[12]);
    if (der.empty()) continue;
    int rc = mbedtls_x509_crt_parse_der(
        &g_ca_chain, reinterpret_cast<const unsigned char*>(der.data()),
        der.size());
    if (rc == 0) {
      ++added;
    }
  }
  NT_LOG("host trust anchors loaded: %zu", added);
  if (added == 0) {
    if (error) *error = "no usable host trust anchors";
    return false;
  }
  g_anchors_loaded = true;
  return true;
}


std::string GetPeerAddr(int fd) {
  sockaddr_storage ss;
  socklen_t len = sizeof(ss);
  if (getpeername(fd, reinterpret_cast<sockaddr*>(&ss), &len) != 0) return "";
  char buf[INET6_ADDRSTRLEN] = {0};
  if (ss.ss_family == AF_INET) {
    auto* a = reinterpret_cast<sockaddr_in*>(&ss);
    inet_ntop(AF_INET, &a->sin_addr, buf, sizeof(buf));
    return buf;
  }
  if (ss.ss_family == AF_INET6) {
    auto* a = reinterpret_cast<sockaddr_in6*>(&ss);
    inet_ntop(AF_INET6, &a->sin6_addr, buf, sizeof(buf));
    return buf;
  }
  return "";
}

void AppendMetadataLine(std::string* out, const char* key, const std::string& value) {
  if (value.empty()) return;
  out->append(key);
  out->push_back('=');
  for (char c : value) {
    out->push_back((c == '\n' || c == '\r') ? ' ' : c);
  }
  out->push_back('\n');
}

std::string X509DnText(const mbedtls_x509_name* dn) {
  char buf[1024] = {0};
  int n = mbedtls_x509_dn_gets(buf, sizeof(buf), dn);
  if (n < 0) return "";
  return std::string(buf, static_cast<size_t>(n));
}

long long X509TimeToEpochMs(const mbedtls_x509_time& t) {
  struct tm tm;
  std::memset(&tm, 0, sizeof(tm));
  tm.tm_year = t.year - 1900;
  tm.tm_mon = t.mon - 1;
  tm.tm_mday = t.day;
  tm.tm_hour = t.hour;
  tm.tm_min = t.min;
  tm.tm_sec = t.sec;
  time_t epoch = timegm(&tm);
  return static_cast<long long>(epoch) * 1000LL;
}

std::string SigName(const mbedtls_x509_crt& crt) {
  const char* name = nullptr;
  if (mbedtls_oid_get_sig_alg_desc(&crt.sig_oid, &name) == 0 && name != nullptr) {
    return std::string(name);
  }
  return "SHA256withRSA";
}

std::string SigOid(const mbedtls_x509_crt& crt) {
  char buf[128] = {0};
  int rc = mbedtls_oid_get_numeric_string(buf, sizeof(buf), &crt.sig_oid);
  if (rc > 0) return std::string(buf);
  return "1.2.840.113549.1.1.11";
}

std::string KeyAlgName(const mbedtls_pk_context& pk) {
  const char* name = mbedtls_pk_get_name(&pk);
  if (name == nullptr) return "";
  std::string alg = name;
  if (alg == "RSA") return "RSA";
  if (alg.find("EC") != std::string::npos) return "EC";
  if (alg.find("Ed25519") != std::string::npos) return "Ed25519";
  if (alg.find("Ed448") != std::string::npos) return "Ed448";
  return alg;
}

std::string BuildPeerMetadata(const mbedtls_ssl_context* ssl, const std::string& host,
                              int fd) {
  (void)host;
  std::string out;
  const char* version = mbedtls_ssl_get_version(ssl);
  AppendMetadataLine(&out, "protocol", version != nullptr ? version : "");
  const char* cipher = mbedtls_ssl_get_ciphersuite(ssl);
  AppendMetadataLine(&out, "cipher", cipher != nullptr ? cipher : "");
  const char* alpn = mbedtls_ssl_get_alpn_protocol(ssl);
  AppendMetadataLine(&out, "alpn", alpn != nullptr ? alpn : "");
  AppendMetadataLine(&out, "addr", GetPeerAddr(fd));

  const mbedtls_x509_crt* leaf = mbedtls_ssl_get_peer_cert(ssl);
  if (leaf == nullptr) return out;

  int idx = 0;
  std::string leaf_subject;
  std::string leaf_issuer;
  std::string leaf_spki_hex;
  std::string leaf_key_alg;
  std::vector<std::pair<int, std::string>> leaf_sans;
  for (const mbedtls_x509_crt* cert = leaf; cert != nullptr; cert = cert->next) {
    if (cert->raw.p == nullptr || cert->raw.len == 0) continue;
    std::string der(reinterpret_cast<const char*>(cert->raw.p), cert->raw.len);
    std::string subject = X509DnText(&cert->subject);
    std::string issuer = X509DnText(&cert->issuer);
    std::string key_alg = KeyAlgName(cert->pk);
    std::string spki_hex;
    if (cert->pk_raw.p != nullptr && cert->pk_raw.len > 0) {
      spki_hex = HexEncode(cert->pk_raw.p, cert->pk_raw.len);
    } else {
      std::string spki;
      if (ExtractSpkiFromDer(der, &spki)) {
        spki_hex = HexEncode(spki);
      }
    }
    auto sans = ParseSansFromDer(der);
    if (idx == 0) {
      leaf_subject = subject;
      leaf_issuer = issuer;
      leaf_spki_hex = spki_hex;
      leaf_key_alg = key_alg;
      leaf_sans = sans;
    }
    for (const auto& san : sans) {
      std::string line = std::to_string(idx) + "|" + std::to_string(san.first) + "|" +
                         B64(san.second);
      AppendMetadataLine(&out, "cert_san", line);
    }
    std::string serial_hex = HexEncode(cert->serial.p, cert->serial.len);
    std::string record = std::to_string(idx);
    record += "|" + B64(subject);
    record += "|" + B64(issuer);
    record += "|" + B64(SigName(*cert));
    record += "|" + B64(SigOid(*cert));
    record += "|" + serial_hex;
    record += "|" + std::to_string(X509TimeToEpochMs(cert->valid_from));
    record += "|" + std::to_string(X509TimeToEpochMs(cert->valid_to));
    record += "|" + B64(key_alg);
    record += "|" + spki_hex;
    record += "|0";   // keyUsage（guest 仅透传展示）
    record += "|-1";  // basicConstraints
    record += "|" + B64(der);
    AppendMetadataLine(&out, "cert", record);
    ++idx;
  }
  AppendMetadataLine(&out, "subject", leaf_subject);
  AppendMetadataLine(&out, "issuer", leaf_issuer);
  for (const auto& san : leaf_sans) {
    AppendMetadataLine(&out, "san", std::to_string(san.first) + "|" + san.second);
  }
  if (!leaf_spki_hex.empty()) {
    AppendMetadataLine(&out, "spki", leaf_key_alg + "|" + leaf_spki_hex);
  }
  return out;
}

int WaitSocket(int fd, short events, long long deadline_ms,
               const std::atomic<bool>* closing) {
  for (;;) {
    if (closing != nullptr && closing->load(std::memory_order_acquire)) return -2;
    int slice = 100;
    if (deadline_ms > 0) {
      long long remain = deadline_ms - NowMs();
      if (remain <= 0) return 0;
      if (remain < slice) slice = static_cast<int>(remain);
    }
    struct pollfd pfd;
    pfd.fd = fd;
    pfd.events = events;
    pfd.revents = 0;
    int rc = ::poll(&pfd, 1, slice);
    if (rc > 0) return 1;
    if (rc == 0) continue;
    if (errno == EINTR) continue;
    return -1;
  }
}

int ConnectTcp(const std::string& host, int port, int timeout_ms, int* status,
               std::string* error) {
  struct addrinfo hints;
  std::memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  char port_str[16];
  std::snprintf(port_str, sizeof(port_str), "%d", port);
  struct addrinfo* res = nullptr;
  int gai = getaddrinfo(host.c_str(), port_str, &hints, &res);
  if (gai != 0 || res == nullptr) {
    if (status) *status = 5;
    if (error) *error = std::string("getaddrinfo failed: ") + gai_strerror(gai);
    return -1;
  }
  const int deadline = timeout_ms > 0 ? timeout_ms : 15000;
  const long long deadline_ms = NowMs() + deadline;
  int last_errno = 0;
  int fd = -1;
  for (struct addrinfo* ai = res; ai != nullptr; ai = ai->ai_next) {
    int s = ::socket(ai->ai_family, ai->ai_socktype | SOCK_CLOEXEC, ai->ai_protocol);
    if (s < 0) {
      last_errno = errno;
      continue;
    }
    int flags = fcntl(s, F_GETFL, 0);
    if (flags >= 0) fcntl(s, F_SETFL, flags | O_NONBLOCK);
    int rc = ::connect(s, ai->ai_addr, ai->ai_addrlen);
    if (rc == 0) {
      fd = s;
      break;
    }
    if (errno == EINPROGRESS) {
      int w = WaitSocket(s, POLLOUT, deadline_ms, nullptr);
      if (w == 0) {
        last_errno = ETIMEDOUT;
        ::close(s);
        continue;
      }
      if (w > 0) {
        int soerr = 0;
        socklen_t slen = sizeof(soerr);
        if (getsockopt(s, SOL_SOCKET, SO_ERROR, &soerr, &slen) == 0 && soerr == 0) {
          fd = s;
          break;
        }
        last_errno = soerr != 0 ? soerr : errno;
      } else {
        last_errno = errno;
      }
    } else {
      last_errno = errno;
    }
    ::close(s);
  }
  freeaddrinfo(res);
  if (fd < 0) {
    if (status) *status = last_errno == ETIMEDOUT ? 3 : 5;
    if (error) *error = std::string("connect failed: ") + std::strerror(last_errno);
    return -1;
  }
  int one = 1;
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
  return fd;
}

std::vector<std::string> BuildAlpnList(const std::string& csv) {
  std::vector<std::string> filtered;
  size_t pos = 0;
  bool had_any = false;
  while (pos <= csv.size()) {
    size_t comma = csv.find(',', pos);
    if (comma == std::string::npos) comma = csv.size();
    std::string p = csv.substr(pos, comma - pos);
    pos = comma + 1;
    while (!p.empty() && (p.back() == ' ' || p.back() == '\t')) p.pop_back();
    size_t lead = 0;
    while (lead < p.size() && (p[lead] == ' ' || p[lead] == '\t')) ++lead;
    if (lead > 0) p.erase(0, lead);
    if (!p.empty()) had_any = true;
    if (p.empty() || p == "h2" || p == "h2c") continue;
    if (p.size() > 255) continue;
    if (std::find(filtered.begin(), filtered.end(), p) == filtered.end()) {
      filtered.push_back(p);
    }
  }
  if (filtered.empty() && had_any) filtered.push_back("http/1.1");
  return filtered;
}

bool IsEofError(int code) {
  return code == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || code == MBEDTLS_ERR_SSL_CONN_EOF;
}

int32_t StatusFromError(int code, bool connecting) {
  if (IsEofError(code)) return connecting ? 4 : 1;
  switch (code) {
    case MBEDTLS_ERR_SSL_TIMEOUT:
      return 3;
    case MBEDTLS_ERR_SSL_WANT_READ:
    case MBEDTLS_ERR_SSL_WANT_WRITE:
      return 2;
    case MBEDTLS_ERR_X509_CERT_VERIFY_FAILED:
    case MBEDTLS_ERR_SSL_BAD_CERTIFICATE:
    case MBEDTLS_ERR_SSL_FATAL_ALERT_MESSAGE:
      return 4;
    default:
      if (code == MBEDTLS_ERR_NET_CONNECT_FAILED || code == MBEDTLS_ERR_NET_SEND_FAILED ||
          code == MBEDTLS_ERR_NET_RECV_FAILED) {
        return connecting ? 5 : 2;
      }
      return 4;
  }
}

}  // namespace

NativeTlsConn::~NativeTlsConn() {
  if (impl != nullptr) {
    delete static_cast<ConnImpl*>(impl);
    impl = nullptr;
  }
  if (fd >= 0) {
    ::close(fd);
    fd = -1;
  }
}

bool NativeTlsTryInit(std::string* error) {
  std::lock_guard<std::mutex> lock(g_init_mu);
  if (g_init_tried) {
    if (g_init_ok) return true;
    if (error) *error = "native TLS unavailable";
    return false;
  }
  g_init_tried = true;
  psa_status_t ps = psa_crypto_init();
  if (ps != PSA_SUCCESS) {
    if (error) *error = "psa_crypto_init failed";
    return false;
  }
  if (!g_entropy_inited) {
    mbedtls_entropy_init(&g_entropy);
    mbedtls_ctr_drbg_init(&g_global_drbg);
    int rc = mbedtls_ctr_drbg_seed(
        &g_global_drbg, mbedtls_entropy_func, &g_entropy,
        reinterpret_cast<const unsigned char*>("nestvm-tls-rng"), 14);
    if (rc != 0) {
      if (error) *error = "global drbg seed failed: " + TlsErrorText(rc);
      return false;
    }
    g_entropy_inited = true;
  }
  g_init_ok = true;
  NT_LOG("native TLS initialized (mbedTLS)");
  return true;
}

bool NativeTlsReady() {
  std::lock_guard<std::mutex> lock(g_init_mu);
  return g_init_ok;
}

bool NativeTlsSetTrustAnchors(const std::string& host_anchor_metadata,
                              std::string* error) {
  std::lock_guard<std::mutex> lock(g_ctx_mu);
  if (!NativeTlsReady()) {
    if (error) *error = "native TLS not initialized";
    return false;
  }
  if (g_anchors_loaded) return g_ca_inited;
  return ParseAnchorMetadataLocked(host_anchor_metadata, error);
}

std::shared_ptr<NativeTlsConn> NativeTlsOpen(
    const std::string& host, int port, int connect_timeout_ms,
    const std::string& alpn_csv, int raw_fd, std::string* metadata,
    int32_t* status, std::string* error) {
  if (status) *status = 2;
  if (!NativeTlsReady()) {
    if (error) *error = "native TLS not initialized";
    return nullptr;
  }
  int fd = -1;
  if (raw_fd >= 0) {
    fd = fcntl(raw_fd, F_DUPFD_CLOEXEC, 0);
    if (fd < 0) {
      if (error) *error = std::string("dup raw fd failed: ") + std::strerror(errno);
      return nullptr;
    }
  } else {
    fd = ConnectTcp(host, port, connect_timeout_ms, status, error);
    if (fd < 0) return nullptr;
  }
  int flags = fcntl(fd, F_GETFL, 0);
  if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);

  auto conn = std::make_shared<NativeTlsConn>();
  conn->fd = fd;
  auto* impl = new ConnImpl();
  conn->impl = impl;
  impl->drbg_inited = true;
  mbedtls_ctr_drbg_init(&impl->drbg);
  impl->conf_inited = true;
  mbedtls_ssl_config_init(&impl->conf);
  impl->ssl_inited = true;
  mbedtls_ssl_init(&impl->ssl);

  int rc = mbedtls_ctr_drbg_seed(&impl->drbg, SharedDrbgEntropy, nullptr,
                                 reinterpret_cast<const unsigned char*>("nestvm-tls"),
                                 10);
  if (rc != 0) {
    if (status) *status = 4;
    if (error) *error = "drbg seed failed: " + TlsErrorText(rc);
    return nullptr;
  }
  rc = mbedtls_ssl_config_defaults(&impl->conf, MBEDTLS_SSL_IS_CLIENT,
                                   MBEDTLS_SSL_TRANSPORT_STREAM,
                                   MBEDTLS_SSL_PRESET_DEFAULT);
  if (rc != 0) {
    if (status) *status = 4;
    if (error) *error = "ssl config failed: " + TlsErrorText(rc);
    return nullptr;
  }
  mbedtls_ssl_conf_min_tls_version(&impl->conf, MBEDTLS_SSL_VERSION_TLS1_2);
  mbedtls_ssl_conf_authmode(&impl->conf, MBEDTLS_SSL_VERIFY_REQUIRED);
  mbedtls_ssl_conf_rng(&impl->conf, mbedtls_ctr_drbg_random, &impl->drbg);

  std::vector<std::string> alpn_strings;
  std::vector<const char*> alpn_ptrs;
  if (!alpn_csv.empty()) {
    alpn_strings = BuildAlpnList(alpn_csv);
    for (auto& s : alpn_strings) alpn_ptrs.push_back(s.c_str());
    alpn_ptrs.push_back(nullptr);
    if (alpn_ptrs.size() > 1) {
      mbedtls_ssl_conf_alpn_protocols(&impl->conf, alpn_ptrs.data());
    }
  }

  {
    std::lock_guard<std::mutex> lock(g_ctx_mu);
    if (!g_ca_inited || !g_anchors_loaded) {
      if (error) *error = "native TLS trust anchors not configured";
      return nullptr;
    }
    mbedtls_ssl_conf_ca_chain(&impl->conf, &g_ca_chain, nullptr);
  }
  rc = mbedtls_ssl_setup(&impl->ssl, &impl->conf);
  if (rc != 0) {
    if (status) *status = 4;
    if (error) *error = "ssl setup failed: " + TlsErrorText(rc);
    return nullptr;
  }
  rc = mbedtls_ssl_set_hostname(&impl->ssl, host.c_str());
  if (rc != 0) {
    if (status) *status = 4;
    if (error) *error = "set hostname failed: " + TlsErrorText(rc);
    return nullptr;
  }
  mbedtls_ssl_set_bio(&impl->ssl, conn.get(), BioSend, BioRecv, nullptr);

  const int handshake_timeout = connect_timeout_ms > 0 ? connect_timeout_ms : 15000;
  const long long deadline = NowMs() + handshake_timeout;
  for (;;) {
    rc = mbedtls_ssl_handshake(&impl->ssl);
    if (rc == 0) break;
    if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) {
      int w = WaitSocket(fd, rc == MBEDTLS_ERR_SSL_WANT_READ ? POLLIN : POLLOUT,
                         deadline, &conn->closing);
      if (w == 0) {
        if (status) *status = 3;
        if (error) *error = "TLS handshake timeout";
        return nullptr;
      }
      if (w < 0) {
        if (status) *status = w == -2 ? 6 : 2;
        if (error) *error = "TLS handshake interrupted";
        return nullptr;
      }
      continue;
    }
    uint32_t vflags = mbedtls_ssl_get_verify_result(&impl->ssl);
    if (vflags != 0) {
      if (status) *status = 4;
      if (error) *error = "TLS certificate verify failed flags=0x" +
                          HexEncode(reinterpret_cast<const unsigned char*>(&vflags),
                                    sizeof(vflags));
    } else {
      if (status) *status = StatusFromError(rc, true);
      if (error) *error = "TLS handshake failed: " + TlsErrorText(rc);
    }
    return nullptr;
  }
  uint32_t vflags = mbedtls_ssl_get_verify_result(&impl->ssl);
  if (vflags != 0) {
    if (status) *status = 4;
    if (error) *error = "TLS certificate verify failed";
    return nullptr;
  }
  if (metadata != nullptr) *metadata = BuildPeerMetadata(&impl->ssl, host, fd);
  if (status) *status = 0;
  NT_LOG("open %s:%d rawfd=%d ok %s", host.c_str(), port, raw_fd,
         mbedtls_ssl_get_version(&impl->ssl));
  return conn;
}

int32_t NativeTlsRead(NativeTlsConn* conn, char* out, size_t cap,
                      int timeout_ms, size_t* got, std::string* error) {
  if (got != nullptr) *got = 0;
  if (conn == nullptr || conn->impl == nullptr) {
    if (error) *error = "TLS handle is closed";
    return 6;
  }
  if (conn->closing.load(std::memory_order_acquire)) {
    if (error) *error = "TLS handle is closed";
    return 6;
  }
  if (cap == 0) return 0;
  auto* impl = static_cast<ConnImpl*>(conn->impl);
  // 单次调用最多把一批 TLS 明文交给调用方，避免把 SSL_IN 缓冲一次抽干。
  size_t want = std::min<size_t>(cap, 64 * 1024);
  const long long deadline = timeout_ms > 0 ? NowMs() + timeout_ms : -1;
  for (;;) {
    int ret = mbedtls_ssl_read(&impl->ssl, reinterpret_cast<unsigned char*>(out), want);
    if (ret > 0) {
      if (got != nullptr) *got = static_cast<size_t>(ret);
      return 0;
    }
    if (ret == 0) return 1;  // EOF
    if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE) {
      int w = WaitSocket(conn->fd, ret == MBEDTLS_ERR_SSL_WANT_READ ? POLLIN : POLLOUT,
                         deadline, &conn->closing);
      if (w > 0) continue;
      if (w == 0) {
        if (error) *error = "TLS read timeout";
        return 3;
      }
      if (error) *error = "TLS handle is closed";
      return w == -2 ? 6 : 2;
    }
    if (IsEofError(ret)) return 1;
    if (conn->closing.load(std::memory_order_acquire)) {
      if (error) *error = "TLS handle is closed";
      return 6;
    }
    if (error) *error = "TLS read failed: " + TlsErrorText(ret);
    return StatusFromError(ret, false);
  }
}

int32_t NativeTlsWrite(NativeTlsConn* conn, const char* data, size_t len,
                       int timeout_ms, std::string* error) {
  if (conn == nullptr || conn->impl == nullptr) {
    if (error) *error = "TLS handle is closed";
    return 6;
  }
  if (conn->closing.load(std::memory_order_acquire)) {
    if (error) *error = "TLS handle is closed";
    return 6;
  }
  if (len == 0) return 0;
  auto* impl = static_cast<ConnImpl*>(conn->impl);
  const long long deadline = timeout_ms > 0 ? NowMs() + timeout_ms : NowMs() + 120000;
  size_t off = 0;
  while (off < len) {
    size_t chunk = std::min<size_t>(len - off, 64 * 1024);
    int ret = mbedtls_ssl_write(&impl->ssl,
                                reinterpret_cast<const unsigned char*>(data + off), chunk);
    if (ret > 0) {
      off += static_cast<size_t>(ret);
      continue;
    }
    if (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE) {
      int w = WaitSocket(conn->fd, ret == MBEDTLS_ERR_SSL_WANT_READ ? POLLIN : POLLOUT,
                         deadline, &conn->closing);
      if (w > 0) continue;
      if (w == 0) {
        if (error) *error = "TLS write timeout";
        return 3;
      }
      if (error) *error = "TLS handle is closed";
      return w == -2 ? 6 : 2;
    }
    if (conn->closing.load(std::memory_order_acquire)) {
      if (error) *error = "TLS handle is closed";
      return 6;
    }
    if (error) *error = "TLS write failed: " + TlsErrorText(ret);
    return StatusFromError(ret, false);
  }
  return 0;
}

void NativeTlsShutdown(NativeTlsConn* conn) {
  if (conn == nullptr) return;
  conn->closing.store(true, std::memory_order_release);
  if (conn->fd >= 0) {
    ::shutdown(conn->fd, SHUT_RDWR);
  }
}

}  // namespace nestvm::runtime
