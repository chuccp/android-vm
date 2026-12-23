#pragma once

#include <sys/socket.h>
#include <netinet/in.h>

#include <cstdint>
#include <string>
#include <vector>

#include "core/builtins_api/io.h"

namespace nestvm::runtime {

bool ReadGuestVirtualFile(VMState &state, const std::string &path,
                           std::string *content);
bool ArrGetBytes(VArray *array, int32_t offset, int32_t length, uint8_t *dst);
void ArrSetBytes(VArray *array, int32_t offset, int32_t length,
                 const uint8_t *src);
bool InetAddrBytes(VMState &state, VObject *address,
                   std::vector<uint8_t> *bytes, int32_t *scope, bool *ok);
bool InetToSockaddr(VMState &state, VObject *address, int32_t port,
                    sockaddr_storage *storage, socklen_t *length, bool *ok);
VObject *SockaddrToInetAddress(VMState &state, const sockaddr_storage &storage,
                               bool *ok);
bool IsV4MappedV6(const sockaddr_in6 &address);
bool AdaptSockaddrForSocket(int fd, sockaddr_storage *storage,
                            socklen_t *length, std::string *error);

} // namespace nestvm::runtime
