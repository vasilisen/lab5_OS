// vmbridge.cpp - test helper that imitates a VirtualBox COM-port pipe pair.
// Creates two pipes and copies bytes between them in small random-sized pieces
// (to prove that the framing does not depend on how data is chunked).
//   vmbridge.exe \\.\pipe\vm_host \\.\pipe\vm_guest
//   Server  --mode serial --path \\.\pipe\vm_host
//   Client  --mode serial --path \\.\pipe\vm_guest
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <thread>

static HANDLE makePipe(const char* name) {
    HANDLE h = CreateNamedPipeA(name, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
                                1, 4096, 4096, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) { printf("CreateNamedPipe %s failed\n", name); exit(1); }
    return h;
}

int main(int argc, char** argv) {
    if (argc < 3) return 1;
    HANDLE a = makePipe(argv[1]), b = makePipe(argv[2]);
    std::thread ta([&] { ConnectNamedPipe(a, NULL); });
    std::thread tb([&] { ConnectNamedPipe(b, NULL); });
    ta.join(); tb.join();
    puts("bridge: both ends connected");

    // One thread, polling, because a synchronous pipe handle cannot read and write at once.
    for (;;) {
        bool idle = true;
        HANDLE pair[2][2] = { { a, b }, { b, a } };
        for (auto& p : pair) {
            DWORD avail = 0;
            if (!PeekNamedPipe(p[0], NULL, 0, NULL, &avail, NULL)) { puts("bridge: end closed"); return 0; }
            if (avail) {
                char buf[64];
                DWORD want = 1 + rand() % 7;               // tiny pieces: 1..7 bytes
                DWORD got = 0, put = 0;
                if (!ReadFile(p[0], buf, want, &got, NULL)) return 0;
                if (!WriteFile(p[1], buf, got, &put, NULL)) return 0;
                idle = false;
            }
        }
        if (idle) Sleep(1);
    }
}
