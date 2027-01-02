#pragma once

#include "core/builtins_api/common.h"

namespace nestvm::runtime {

Value FCCleanupClose0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FCNativeMap(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FDClose0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FDGetAppend(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FDGetHandle(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
int32_t FDHostFd(VObject* fdobj);
Value FDInitIDs(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
void FDSetHostFd(VObject* fdobj, int32_t hostfd);
Value FDSync(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FISAvailable0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FISInitIDs(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FISOpen0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FISRead0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FISReadBytes(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FISSkip0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FOSOpen0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FOSWriteByte(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FOSWriteBytes(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// java.util.zip.Inflater native 面（zlib 直通）
Value InflaterInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value InflaterInflate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value InflaterSetDictionary(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value InflaterRemaining(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value InflaterNeedsDictionary(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value InflaterFinished(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value InflaterAdler(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value InflaterReset(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value InflaterEnd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// java.util.zip.Deflater native 面（zlib 直通）
Value DeflaterInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value DeflaterDeflate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value DeflaterSetDictionary(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok);
Value DeflaterRemaining(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value DeflaterFinished(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value DeflaterAdler(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value DeflaterReset(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value DeflaterEnd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FileNativeCanExecute(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FileNativeCanRead(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FileNativeCanWrite(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FileNativeCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FileNativeDelete(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FileNativeDeleteOnExit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FileNativeExists(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FileNativeIsDirectory(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FileNativeIsFile(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FileNativeLastModified(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FileNativeLength(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FileNativeList(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FileNativeMkdir(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FileNativeRename(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FileNativeSetExecutable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FileNativeSetLastModified(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FileNativeSetReadable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FileNativeSetWritable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FileNativeSpace(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value FileResolvePath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
VObject* MakeInetAddressBytes(VMState& state, const uint8_t* bytes, int32_t len, const char* host, int32_t scope, bool* ok);
Value NetGetHostByAddr(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetGetLocalHostName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetIsIPv6Supported(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetIsReachable0V4(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetIsReachable0V6(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetIsReusePortAvailable0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetLookupAllHostAddr(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetSocketAccept(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetSocketAvailable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetSocketBind(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetSocketClose0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetSocketConnect(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetSocketCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetSocketGetOption(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetSocketListen(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetSocketRead0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetSocketSendUrgentData(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetSocketSetOption0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetSocketShutdown(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetSocketWrite0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// java.net.VmPlainDatagramSocketImpl（UDP native 面；builtins_io.cc）
Value NetDatagramSocketCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetDatagramSocketClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetDatagramBind0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetDatagramConnect0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetDatagramDisconnect0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetDatagramSend0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetDatagramReceive0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetDatagramPeek(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetDatagramPeekData(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetDatagramSetTimeToLive(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetDatagramGetTimeToLive(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetDatagramSetTTL(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetDatagramGetTTL(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetDatagramJoin(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetDatagramLeave(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetDatagramSetOption0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetDatagramGetOption(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetDatagramDataAvailable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PFDOpen(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PFDDup(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PFDWrapFd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PFDFromSocket(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PFDFromDatagramSocket(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok);
Value PFDCreatePipe(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PFDCreateSocketPair(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok);
Value PFDGetFd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PFDGetStatSize(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PFDCloseFd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PSPrintStr(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PSPrintlnBool(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PSPrintlnChar(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PSPrintlnDouble(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PSPrintlnFloat(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PSPrintlnInt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PSPrintlnLong(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PSPrintlnNone(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PSInitNoOp(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PSWriteByte(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PSWriteBytes(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PSWriteBytesRange(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PSClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PSFlush(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PSPrintlnStr(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
void PSWrite(VMState& state, VObject* self, const std::u16string& text, bool newline);
Value RafNativePrepare(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// RandomAccessFile.getFD：返回绑定到该 RAF 路径的宿主 fd（lib 侧惰性缓存）。
// FileOutputStream(getFD()) 与 RAF.seek 共享同一打开文件描述，
// FileDownloadRandomAccessFile 的分段偏移才成立。
Value RafNativeGetFD(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// RAF.seek 的宿主面：lseek 共享 fd（AOSP 语义）。
Value RafNativeSeekFd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RafNativeReadAt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RafNativeSetLength(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RafNativeSize(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value RafNativeWriteAt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ByteBufferAllocateDirect(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok);
// DirectByteBuffer 的地址形字节缝（lib 只留状态，读写落本机地址）。
Value DirectByteBufferNativeGet(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value DirectByteBufferNativeSet(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value VmBufferCopyFromAddress(VMState& state, VObject* self, const Value* args,
                              size_t n, bool* ok);
Value VmBufferCopyToAddress(VMState& state, VObject* self, const Value* args,
                            size_t n, bool* ok);
// java.net.NetworkInterface（builtins_io.cc；ifaddrs 枚举）
Value NetIfInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetIfGetAll(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetIfGetByName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetIfGetByIndex(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetIfGetByInetAddress(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok);
Value NetIfIsUp(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetIfIsLoopback(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetIfSupportsMulticast(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok);
Value NetIfIsP2P(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetIfGetMTU(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value NetIfGetMacAddr(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// sun.nio.ch.VmChannelIO（NIO 通道/选择器；builtins_io.cc）
Value ChannelOpenStreamSocket(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value ChannelBind(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ChannelListen(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ChannelAccept(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ChannelConnect(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ChannelFinishConnect(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ChannelReadDirect(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ChannelReadHeap(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ChannelWriteDirect(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ChannelWriteHeap(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ChannelCloseFd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ChannelSetBlocking(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ChannelLocalAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ChannelRemoteAddress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ChannelShutdownInput(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ChannelShutdownOutput(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ChannelSetSockOpt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ChannelNewWakeupPipe(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ChannelWakeupSignal(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ChannelSelect(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
bool UnboxValue(VMState& state, ObjHeader* obj, char type, Value* out);


Value VmLocalSocketCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLocalSocketBind(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLocalSocketListen(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLocalSocketAccept(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLocalSocketConnect(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLocalSocketRead(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLocalSocketWrite(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLocalSocketReadWithFds(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLocalSocketWriteWithFds(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLocalSocketAvailable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLocalSocketClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLocalSocketShutdown(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLocalSocketSetBufferSize(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLocalSocketGetBufferSize(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLocalSocketPeerCredentials(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLocalSocketSocketName(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLocalSocketWrapFileDescriptor(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLocalSocketFdFromFileDescriptor(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
void CloseLocalSocketFdsForState(VMState* state);

}  // namespace nestvm::runtime
