// Native TLS transport：guest 进程内直接完成 TCP + TLS，仅信任锚来自宿主投影。
// TLS 密码套件使用内置静态库（mbedTLS），不依赖系统私有 TLS 库。
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace nestvm::runtime {

struct NativeTlsConn {
  void* impl = nullptr;
  int fd = -1;
  std::atomic<bool> closing{false};
  ~NativeTlsConn();
};

// 初始化内置 TLS 库；线程安全、幂等。
bool NativeTlsTryInit(std::string* error);
bool NativeTlsReady();

// 用宿主投影的证书行（含 derB64 字段的 cert= 记录）初始化信任锚。
bool NativeTlsSetTrustAnchors(const std::string& host_anchor_metadata,
                              std::string* error);

// 建立连接并完成 TLS 握手；成功返回连接对象并填 metadata（不含 handle 行）。
std::shared_ptr<NativeTlsConn> NativeTlsOpen(
    const std::string& host, int port, int connect_timeout_ms,
    const std::string& alpn_csv, int raw_fd, std::string* metadata,
    int32_t* status, std::string* error);

int32_t NativeTlsWrite(NativeTlsConn* conn, const char* data, size_t len,
                       int timeout_ms, std::string* error);
int32_t NativeTlsRead(NativeTlsConn* conn, char* out, size_t cap,
                      int timeout_ms, size_t* got, std::string* error);

// 唤醒/关闭：关闭底层 fd 的读写方向，让阻塞中的 IO 循环尽快退出。
void NativeTlsShutdown(NativeTlsConn* conn);

}  // namespace nestvm::runtime
