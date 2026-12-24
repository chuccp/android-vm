// Bitmap 像素的堆外存储（对齐 ART：像素缓冲区由 native 堆持有，Guest 堆中
// 仅保存 64 位指针 mPixels 与容量 mPixelCount）。像素缓冲区按 owner Bitmap
// 登记到 Heap 的外部资源表，GC 清扫前自动释放已死 Bitmap 的像素内存。
#pragma once

#include <cstddef>
#include <cstdint>

namespace nestvm::runtime {
struct VObject;
struct VMState;

namespace bitmap_pixels {

int32_t Width(VObject* bitmap);
int32_t Height(VObject* bitmap);
void* Data(VObject* bitmap);
int32_t Capacity(VObject* bitmap);

// 分配 count 个 ARGB_8888 像素并登记到 owner 名下（替换并释放旧缓冲区）。
// 返回缓冲区指针；失败返回 nullptr。
void* Alloc(VMState& state, VObject* owner, size_t count, bool zeroed = true);

// 接管一块已解码好的 native 像素缓冲区（所有权转移给 owner / Heap）。
void Adopt(VMState& state, VObject* owner, void* pixels, size_t count);

// 释放 owner 名下的像素缓冲区并清空字段（recycle / 重建）。
void Release(VMState& state, VObject* owner);

// BitmapFactory inBitmap 复用：旧缓冲区容量足够时拷贝像素并释放新缓冲区；
// 否则释放旧缓冲区并接管新缓冲区。
void AdoptOrCopy(VMState& state, VObject* owner, void* pixels, size_t count);

// 释放尚未登记 owner 的裸缓冲区（解码失败收尾）。
void RawFree(void* pixels);

}  // namespace bitmap_pixels
}  // namespace nestvm::runtime
