// 宿主 JavaVM 句柄（native -> 宿主 Java 桥的入口）。
//
// libnestvm.so 由宿主 Android app 加载；VM 工作线程是宿主 Java 线程。
// native 侧把宿主字体度量/Typeface 创建委托给宿主桥（真 Android
// Paint/Typeface），这里保存真实 JavaVM*，按线程 GetEnv/AttachCurrentThread。
#pragma once


namespace nestvm::runtime {

void SetHostJavaVM(void* vm);  // 真实 JavaVM*（JNI_OnLoad/入口 env->GetJavaVM）
void* HostJavaVM();

}  // namespace nestvm::runtime
