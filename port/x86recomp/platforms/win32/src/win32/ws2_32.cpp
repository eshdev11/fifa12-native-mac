// ws2_32 (Winsock 2): UDP and TCP sockets on host BSD sockets. SOCKETs are
// handles in the kernel32 table; sockaddrs are converted (the families'
// values differ, and BSD's have a length byte). Imported by ordinal or by
// name, so each function is registered under both.

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <memory>

#include "runtime/log.h"
#include "win32/hle.h"
#include "win32/kernel32_state.h"

namespace recomp::hle {
namespace {

// Windows' address families and the WSA error codes used here.
constexpr uint16_t kAfInet = 2, kAfInet6 = 23;
constexpr uint32_t kWsaEInval = 10022, kWsaEWouldBlock = 10035, kWsaEMsgSize = 10040,
                   kWsaEAfNoSupport = 10047, kWsaEAddrInUse = 10048,
                   kWsaEAddrNotAvail = 10049, kWsaENetDown = 10050, kWsaENetUnreach = 10051,
                   kWsaEConnReset = 10054, kWsaENotSock = 10038, kWsaEAcces = 10013,
                   kWsaEConnRefused = 10061, kWsaEHostUnreach = 10065;

struct SocketObject : KObject {
  SocketObject() : KObject(Type::Socket) {}
  ~SocketObject() override {
    if (fd >= 0) close(fd);
  }
  int fd = -1;
};

thread_local uint32_t t_wsa_error = 0;

uint32_t WsaError(int e) {
  switch (e) {
    case EAGAIN: return kWsaEWouldBlock;
    case EINVAL: return kWsaEInval;
    case EMSGSIZE: return kWsaEMsgSize;
    case EAFNOSUPPORT: return kWsaEAfNoSupport;
    case EADDRINUSE: return kWsaEAddrInUse;
    case EADDRNOTAVAIL: return kWsaEAddrNotAvail;
    case ENETUNREACH: return kWsaENetUnreach;
    case EHOSTUNREACH: return kWsaEHostUnreach;
    case ECONNRESET: return kWsaEConnReset;
    case ECONNREFUSED: return kWsaEConnRefused;
    case EACCES: return kWsaEAcces;
    case ENOTSOCK: return kWsaENotSock;
    default: return kWsaENetDown;
  }
}

constexpr uint32_t kSocketError = 0xFFFFFFFF;  // SOCKET_ERROR (int -1)

// Sends never raise SIGPIPE (Winsock reports the error instead).
#ifdef MSG_NOSIGNAL
constexpr int kNoSignal = MSG_NOSIGNAL;
#else
constexpr int kNoSignal = 0;  // macOS: SO_NOSIGPIPE on the socket
#endif

uint64_t Fail(uint32_t wsa) {
  t_wsa_error = wsa;
  return kSocketError;
}
uint64_t FailErrno() { return Fail(WsaError(errno)); }

uint64_t InvalidSocket() { return g_proc->x64 ? ~0ull : 0xFFFFFFFFu; }

int SocketFd(uint64_t s) {
  auto o = std::dynamic_pointer_cast<SocketObject>(GetHandle(uint32_t(s)));
  return o ? o->fd : -1;
}

int HostFamily(uint16_t af) {
  return af == kAfInet ? AF_INET : af == kAfInet6 ? AF_INET6 : -1;
}

// Guest sockaddr (Windows layout) to host; false if the family is unknown.
bool ToHost(gaddr sa, uint32_t len, sockaddr_storage* out, socklen_t* out_len) {
  std::memset(out, 0, sizeof *out);
  uint16_t af = Rd16(sa);
  if (af == kAfInet && len >= 16) {
    auto* a = reinterpret_cast<sockaddr_in*>(out);
    a->sin_family = AF_INET;
    std::memcpy(&a->sin_port, GPtr(sa + 2), 2);
    std::memcpy(&a->sin_addr, GPtr(sa + 4), 4);
    *out_len = sizeof *a;
    return true;
  }
  if (af == kAfInet6 && len >= 28) {
    auto* a = reinterpret_cast<sockaddr_in6*>(out);
    a->sin6_family = AF_INET6;
    std::memcpy(&a->sin6_port, GPtr(sa + 2), 2);
    std::memcpy(&a->sin6_flowinfo, GPtr(sa + 4), 4);
    std::memcpy(&a->sin6_addr, GPtr(sa + 8), 16);
    std::memcpy(&a->sin6_scope_id, GPtr(sa + 24), 4);
    *out_len = sizeof *a;
    return true;
  }
  return false;
}

// Host sockaddr to the guest buffer `sa` of *len bytes (updated).
void ToGuest(const sockaddr_storage& in, gaddr sa, gaddr len_va) {
  if (!sa || !len_va) return;
  uint32_t cap = Rd32(len_va);
  uint8_t b[28] = {};
  uint32_t n = 0;
  if (in.ss_family == AF_INET) {
    const auto* a = reinterpret_cast<const sockaddr_in*>(&in);
    b[0] = kAfInet;
    std::memcpy(b + 2, &a->sin_port, 2);
    std::memcpy(b + 4, &a->sin_addr, 4);
    n = 16;
  } else if (in.ss_family == AF_INET6) {
    const auto* a = reinterpret_cast<const sockaddr_in6*>(&in);
    b[0] = kAfInet6;
    std::memcpy(b + 2, &a->sin6_port, 2);
    std::memcpy(b + 4, &a->sin6_flowinfo, 4);
    std::memcpy(b + 8, &a->sin6_addr, 16);
    std::memcpy(b + 24, &a->sin6_scope_id, 4);
    n = 28;
  }
  std::memcpy(GPtr(sa), b, std::min(cap, n));
  Wr32(len_va, n);
}

}  // namespace

#define RECOMP_WS2(ord, name, nargs)                                                \
  static uint64_t ws_##name(::recomp::Ctx& c);                                      \
  static ::recomp::hle::Registrar ws_reg_##name{"ws2_32.dll", #name, nargs,         \
                                                &ws_##name, true};                  \
  static ::recomp::hle::Registrar ws_ord_##name{"ws2_32.dll", "#" #ord, nargs,      \
                                                &ws_##name, true};                  \
  static uint64_t ws_##name([[maybe_unused]] ::recomp::Ctx& c)

// WSADATA: version 2.2. Win64 moves iMaxSockets, iMaxUdpDg and lpVendorInfo
// before the strings.
RECOMP_WS2(115, WSAStartup, 2) {
  gaddr d = Arg(c, 1);
  const bool x64 = g_proc->x64;
  std::memset(GPtr(d), 0, x64 ? 408 : 400);
  Wr16(d + 0, 0x0202);
  Wr16(d + 2, 0x0202);
  PutStr(d + (x64 ? 16 : 4), "WinSock 2.0");
  PutStr(d + (x64 ? 16 + 257 : 4 + 257), "Running");
  return 0;
}
RECOMP_WS2(116, WSACleanup, 0) { return 0; }
RECOMP_WS2(111, WSAGetLastError, 0) { return t_wsa_error; }
RECOMP_WS2(112, WSASetLastError, 1) {
  t_wsa_error = uint32_t(Arg(c, 0));
  return 0;
}

RECOMP_WS2(23, socket, 3) {
  if (Game().offline_winsock) {
    t_wsa_error = kWsaENetDown;
    return InvalidSocket();
  }
  int af = HostFamily(uint16_t(Arg(c, 0)));
  if (af < 0) {
    t_wsa_error = kWsaEAfNoSupport;
    return InvalidSocket();
  }
  int fd = ::socket(af, int(Arg(c, 1)), int(Arg(c, 2)));
  if (fd < 0) {
    t_wsa_error = WsaError(errno);
    return InvalidSocket();
  }
  fcntl(fd, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
  auto o = std::make_shared<SocketObject>();
  o->fd = fd;
  return NewHandle(o);
}

RECOMP_WS2(3, closesocket, 1) {
  if (SocketFd(Arg(c, 0)) < 0) return Fail(kWsaENotSock);
  CloseHandleValue(uint32_t(Arg(c, 0)));
  return 0;
}

RECOMP_WS2(2, bind, 3) {
  int fd = SocketFd(Arg(c, 0));
  if (fd < 0) return Fail(kWsaENotSock);
  sockaddr_storage sa;
  socklen_t len;
  if (!ToHost(Arg(c, 1), uint32_t(Arg(c, 2)), &sa, &len)) return Fail(kWsaEAfNoSupport);
  return ::bind(fd, reinterpret_cast<sockaddr*>(&sa), len) == 0 ? 0 : FailErrno();
}

// ioctlsocket: FIONBIO (non-blocking on/off) and FIONREAD.
RECOMP_WS2(10, ioctlsocket, 3) {
  int fd = SocketFd(Arg(c, 0));
  if (fd < 0) return Fail(kWsaENotSock);
  uint32_t cmd = uint32_t(Arg(c, 1));
  gaddr argp = Arg(c, 2);
  if (cmd == 0x8004667E) {  // FIONBIO
    int fl = fcntl(fd, F_GETFL);
    fl = Rd32(argp) ? fl | O_NONBLOCK : fl & ~O_NONBLOCK;
    return fcntl(fd, F_SETFL, fl) == 0 ? 0 : FailErrno();
  }
  if (cmd == 0x4004667F) {  // FIONREAD
    int n = 0;
    if (ioctl(fd, FIONREAD, &n) != 0) return FailErrno();
    Wr32(argp, uint32_t(n));
    return 0;
  }
  WarnF("ioctlsocket(%08X): not supported\n", cmd);
  return Fail(kWsaEInval);
}

RECOMP_WS2(20, sendto, 6) {
  if (Game().offline_winsock) return Fail(kWsaENetUnreach);
  int fd = SocketFd(Arg(c, 0));
  if (fd < 0) return Fail(kWsaENotSock);
  sockaddr_storage sa;
  socklen_t len = 0;
  gaddr to = Arg(c, 4);
  if (to && !ToHost(to, uint32_t(Arg(c, 5)), &sa, &len)) return Fail(kWsaEAfNoSupport);
  ssize_t n = ::sendto(fd, GPtr(Arg(c, 1)), size_t(uint32_t(Arg(c, 2))),
                       int(Arg(c, 3)) | kNoSignal,
                       to ? reinterpret_cast<sockaddr*>(&sa) : nullptr, len);
  return n < 0 ? FailErrno() : uint64_t(uint32_t(n));
}

RECOMP_WS2(17, recvfrom, 6) {
  int fd = SocketFd(Arg(c, 0));
  if (fd < 0) return Fail(kWsaENotSock);
  sockaddr_storage sa{};
  socklen_t len = sizeof sa;
  ssize_t n = ::recvfrom(fd, GPtr(Arg(c, 1)), size_t(uint32_t(Arg(c, 2))), int(Arg(c, 3)),
                         reinterpret_cast<sockaddr*>(&sa), &len);
  if (n < 0) return FailErrno();
  ToGuest(sa, Arg(c, 4), Arg(c, 5));
  return uint32_t(n);
}

// Byte order: the guest is little-endian, network order big-endian.
RECOMP_WS2(8, htonl, 1) { return __builtin_bswap32(uint32_t(Arg(c, 0))); }
RECOMP_WS2(14, ntohl, 1) { return __builtin_bswap32(uint32_t(Arg(c, 0))); }
RECOMP_WS2(9, htons, 1) { return __builtin_bswap16(uint16_t(Arg(c, 0))); }
RECOMP_WS2(15, ntohs, 1) { return __builtin_bswap16(uint16_t(Arg(c, 0))); }

// inet_pton / inet_ntop: the host's, with Windows' family values.
HLE64("ws2_32.dll", inet_pton, 3) {
  int af = HostFamily(uint16_t(Arg(c, 0)));
  if (af < 0) {
    t_wsa_error = kWsaEAfNoSupport;
    return kSocketError;
  }
  return uint32_t(::inet_pton(af, GStr(Arg(c, 1)).c_str(), GPtr(Arg(c, 2))));
}
HLE64("ws2_32.dll", inet_ntop, 4) {
  int af = HostFamily(uint16_t(Arg(c, 0)));
  if (af < 0) {
    t_wsa_error = kWsaEAfNoSupport;
    return 0;
  }
  char buf[64];
  if (!::inet_ntop(af, GPtr(Arg(c, 1)), buf, sizeof buf)) {
    t_wsa_error = WsaError(errno);
    return 0;
  }
  uint64_t cap = Arg(c, 3);
  if (std::strlen(buf) + 1 > cap) {
    t_wsa_error = kWsaEInval;
    return 0;
  }
  PutStr(Arg(c, 2), buf);
  return Arg(c, 2);
}

// ---- offline (FIFA 12): the rest of Winsock 1.1/2 as "network unreachable".
// Startup, events and the plain helpers work; nothing ever connects, so the
// game falls back to its offline mode. Ordinals are wsock32's/ws2_32's.
constexpr uint32_t kWsaENotConn = 10057, kWsaHostNotFound = 11001;
#define RECOMP_WS2_FAIL(ord, name, nargs, err)                                     \
  RECOMP_WS2(ord, name, nargs) {                                                    \
    t_wsa_error = err;                                                              \
    return kSocketError;                                                            \
  }
RECOMP_WS2_FAIL(1, accept, 3, kWsaENetDown)
RECOMP_WS2_FAIL(4, connect, 3, kWsaENetUnreach)
RECOMP_WS2_FAIL(5, getpeername, 3, kWsaENotConn)
RECOMP_WS2_FAIL(6, getsockname, 3, kWsaEInval)
RECOMP_WS2_FAIL(13, listen, 2, kWsaENetDown)
RECOMP_WS2_FAIL(16, recv, 4, kWsaENotConn)
RECOMP_WS2_FAIL(19, send, 4, kWsaENotConn)
RECOMP_WS2(7, getsockopt, 5) {
  if (Arg(c, 3) && Arg(c, 4) && Rd32(Arg(c, 4)) >= 4) Wr32(Arg(c, 3), 0);
  return 0;
}
RECOMP_WS2(21, setsockopt, 5) { return 0; }
RECOMP_WS2(22, shutdown, 2) { return 0; }
RECOMP_WS2(151, __WSAFDIsSet, 2) { return 0; }
// select: nothing is ever ready; waits out the timeout (at most 100 ms).
RECOMP_WS2(18, select, 5) {
  gaddr tv = Arg(c, 4);
  uint64_t us = tv ? uint64_t(Rd32(tv)) * 1000000u + Rd32(tv + 4) : 100000u;
  for (gaddr set : {Arg(c, 1), Arg(c, 2), Arg(c, 3)})
    if (set) Wr32(set, 0);  // fd_set.fd_count
  usleep(useconds_t(std::min<uint64_t>(us, 100000u)));
  return 0;
}
RECOMP_WS2(57, gethostname, 2) {
  const std::string name = "fifa12-mac";
  if (Arg(c, 1) < name.size() + 1) {
    t_wsa_error = kWsaEInval;
    return kSocketError;
  }
  PutStr(Arg(c, 0), name);
  return 0;
}
RECOMP_WS2(52, gethostbyname, 1) {
  t_wsa_error = kWsaHostNotFound;
  return 0;
}
RECOMP_WS2(11, inet_addr, 1) { return ::inet_addr(GStr(Arg(c, 0)).c_str()); }
RECOMP_WS2(12, inet_ntoa, 1) {
  static gaddr buf = 0;  // one per process, as Winsock's is per thread
  if (!buf) buf = HeapAllocProcess(16, true);
  in_addr a;
  a.s_addr = uint32_t(Arg(c, 0));
  PutStr(buf, ::inet_ntoa(a));
  return buf;
}
HLE("ws2_32.dll", WSASocketA, 6) {
  t_wsa_error = kWsaENetDown;
  return 0xFFFFFFFFu;  // INVALID_SOCKET
}
HLE("ws2_32.dll", WSARecv, 7) {
  t_wsa_error = kWsaENotConn;
  return kSocketError;
}
HLE("ws2_32.dll", WSARecvFrom, 9) {
  t_wsa_error = kWsaENotConn;
  return kSocketError;
}
HLE("ws2_32.dll", WSAGetOverlappedResult, 5) {
  t_wsa_error = kWsaENotConn;
  return 0;
}
HLE("ws2_32.dll", WSAIoctl, 9) {
  t_wsa_error = kWsaEInval;
  return kSocketError;
}
// iphlpapi: no adapters (ERROR_NO_DATA).
HLE("iphlpapi.dll", GetAdaptersAddresses, 5) { return 232; }

}  // namespace recomp::hle
