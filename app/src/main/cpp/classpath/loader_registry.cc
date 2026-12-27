// VM 内建 ClassLoader 模型 —— 会话级 IO 部分。
// LoaderRegistry/LoaderState 实现全在 classpath/loader_registry.h（header-only，
// 保证 core/ 对既有宿主测试脚本零新增链接依赖）。
// 本 TU 提供 dexPath 段读取的完整形态（.dex 直读 + .apk/.jar zip 解析），
// 经 NESTVM_SESSION_IO 编译宏由 core/builtins.cc 引用（见 ReadDexPathBytes）。
#include "classpath/loader_registry.h"

#include <android/log.h>
#include <sys/stat.h>

#include "apk_resources/session.h"

namespace nestvm::classpath {
namespace {
HostPathResolver g_host_path_resolver = nullptr;
}

void SetHostPathResolver(HostPathResolver resolver) { g_host_path_resolver = resolver; }

std::string ResolveHostPath(const std::string& path) {
  return g_host_path_resolver != nullptr ? g_host_path_resolver(path) : path;
}

bool ReadDexPathBytes(const std::string& path, std::vector<std::vector<uint8_t>>* out,
                      std::string* error) {
  // apk::Session 兼容单 .dex 与 APK/JAR（zip）两形态。
  // DexClassLoader/dexPath 接受 Android guest 路径（例如插件 libsgmain.so
  // 作为 ZIP 容器位于 /data/app/<pkg>/lib/arm64/），落到宿主文件前须按
  // Context 安装布局映射，AOSP 上这些路径本来就是进程可直接读的真实文件。
  const std::string host_path = ResolveHostPath(path);
  std::string err;
  auto s = apk::Session::Open(host_path, &err);
  if (s == nullptr) {
    if (path.find("sgmain") != std::string::npos || path.find("SGLib") != std::string::npos) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmLoader", "open FAIL path=%s host=%s err=%s",
                          path.c_str(), host_path.c_str(), err.c_str());
    }
    if (error != nullptr) *error = err;
    return false;
  }
  if (path.find("sgmain") != std::string::npos || path.find("SGLib") != std::string::npos) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmLoader", "open OK path=%s host=%s dex=%zu",
                        path.c_str(), host_path.c_str(), s->dex_blobs().size());
  }
  for (const apk::DexBlob& blob : s->dex_blobs()) {
    out->emplace_back(blob.data(), blob.data() + blob.size());
  }
  return !out->empty();
}

void GetLoaderResources(LoaderState* st, const std::string& name, std::vector<ResourceHit>* out) {
  if (st == nullptr || out == nullptr) return;
  // ClassLoader.getResources 语义：双亲链 parent 先、自身后
  if (st->parent != nullptr) GetLoaderResources(st->parent, name, out);
  for (const std::string& zip : st->resource_zips) {
    std::vector<ResourceHit> hits;
    std::string err;
    // resource_zips may already hold a host-resolved APK path (installed app
    // archive outside the current guest sandbox root); only translate paths
    // that are not directly readable on the host.
    std::string host_zip = zip;
    struct stat zst {};
    if (::stat(host_zip.c_str(), &zst) != 0) {
      host_zip = ResolveHostPath(zip);
    }
    if (!apk::ReadZipResources(host_zip, name, &hits, &err)) continue;  // zip 损坏：跳过不致命
    for (auto& h : hits) out->push_back(std::move(h));
  }
}

}  // namespace nestvm::classpath
