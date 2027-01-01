#pragma once

#include <cstdint>
#include <vector>

namespace nestvm::runtime {
struct VObject;

// Guest SurfaceTexture 与 GLES 纹理名之间的帧桥接：
// 生产端（native EGL swap / Java Bitmap 提交）写入 Bitmap 并标记 dirty，
// 消费端在绑定该纹理时把最新 Bitmap 上传为 GL_TEXTURE_2D。
void RegisterSurfaceTextureBinding(int tex_name, VObject* bitmap);
void UnregisterSurfaceTextureBinding(int tex_name);
void MarkSurfaceTextureFrameDirty(int tex_name);
// dirty 时把最新一帧 Bitmap 像素（ARGB_8888 小端）拷贝到 out_argb 并清除 dirty。
// 使用值拷贝避免跨线程直接持有 guest VObject* 裸指针（GC 后可能失效）。
bool CopyDirtySurfaceTextureFrame(int tex_name, std::vector<uint32_t>* out_argb,
                                  int* out_width, int* out_height);

// 帧可用通知：生产端 swap 后登记 SurfaceTexture 对象，guest 主线程帧循环
// 通过 nativeConsumeFramePending 查询并触发 OnFrameAvailableListener。
void MarkSurfaceTextureFramePending(VObject* texture);
bool ConsumeSurfaceTextureFramePending(VObject* texture);
}  // namespace nestvm::runtime
