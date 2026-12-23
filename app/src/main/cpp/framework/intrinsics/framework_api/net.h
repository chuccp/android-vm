#pragma once

#include "framework/intrinsics/framework_api/common.h"

namespace nestvm::runtime {



// ---- 跨 TU 共享助手与 framework 内建面（定义见各 framework_*.cc）----
// android.net.* 连接性面（framework_net.cc）：ConnectivityManager/NetworkInfo/
// NetworkCapabilities/WifiManager 等（宿主在线投影；TLS 上游网络初始化依赖）。
void RegisterNetworkBuiltins(ClassLinker* linker, std::vector<VClass*>* all);

}  // namespace nestvm::runtime
