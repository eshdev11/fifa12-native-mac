// Exercise the same guest imports used by a 32-bit offline game.
#include <cstdio>
#include <initializer_list>
#include "win32/hle.h"
#include "win32/kernel32_state.h"

using namespace recomp;

int main() {
  g_proc = new Process;
  g_win32 = new Win32Process;
  g_win32->game.offline_winsock = true;
  if (!g_proc->mem.Reserve(32) || !g_proc->mem.Commit(kPebVa, 4096, Prot::RW)) return 1;
  g_proc->vm.Init(&g_proc->mem, 0x10000, kThunkBase);
  InitKernel32State();
  auto stack = HeapAllocProcess(64, true);
  auto data = HeapAllocProcess(512, true);
  auto call = [&](const char* name, std::initializer_list<uint32_t> args) {
    Ctx c{};
    c.esp = uint32_t(stack);
    unsigned index = 1;
    for (auto arg : args) Wr32(stack + 4 * index++, arg);
    hle::CallThunk(c, hle::ThunkFor("ws2_32.dll", name));
    return c.eax;
  };
  int failures = 0;
  auto check = [&](const char* name, std::initializer_list<uint32_t> args,
                   uint32_t expected, uint32_t error) {
    call("WSASetLastError", {0});
    if (call(name, args) != expected || call("WSAGetLastError", {}) != error) {
      std::fprintf(stderr, "unexpected offline result for %s\n", name);
      ++failures;
    }
  };
  check("WSAStartup", {0x0202, uint32_t(data)}, 0, 0);
  for (auto family : {2u, 23u}) {
    check("#23", {family, 2, 17}, UINT32_MAX, 10050);
    check("socket", {family, 1, 6}, UINT32_MAX, 10050);
  }
  check("WSASocketA", {2, 2, 17, 0, 0, 0}, UINT32_MAX, 10050);
  check("connect", {0, 0, 0}, UINT32_MAX, 10051);
  check("#20", {0, 0, 0, 0, 0, 0}, UINT32_MAX, 10051);
  PutStr(data, "fifa.invalid");
  check("gethostbyname", {uint32_t(data)}, 0, 11001);
  check("WSACleanup", {}, 0, 0);
  return failures ? 1 : 0;
}
