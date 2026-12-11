// common.h - shared by Server and Client:
// record structure, request/response protocol and the byte-stream transport.
#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <string>

#pragma comment(lib, "ws2_32.lib")

// ---------------------------------------------------------------- record
struct employee {
    int    num;        // employee ID
    char   name[10];   // employee name
    double hours;      // number of worked hours
};

// ---------------------------------------------------------------- protocol
// The same messages travel over a named pipe, a TCP socket or a COM port.
enum Command {
    CMD_READ = 1,   // lock record for reading and return it
    CMD_WRITE,      // lock record for modification and return it
    CMD_UPDATE,     // store modified record (requires the write lock)
    CMD_RELEASE,    // unlock the record
    CMD_QUIT        // client leaves
};

enum Status {
    ST_OK = 0,
    ST_NOT_FOUND,   // no record with such key
    ST_BAD_STATE,   // command not allowed now (e.g. UPDATE without write lock)
    ST_ERROR        // server side I/O error
};

struct Request  { int32_t cmd;    int32_t num; employee rec; };
struct Response { int32_t status; employee rec; };

// ---------------------------------------------------------------- transport
// A byte stream: either a HANDLE (named pipe / COM port) or a SOCKET.
// None of them guarantees that one ReadFile/recv returns a whole message,
// so every message is sent as [4-byte length][body] and read in a loop
// until exactly the requested number of bytes has arrived.
class Transport {
public:
    Transport() : h_(INVALID_HANDLE_VALUE), s_(INVALID_SOCKET), pipeServerEnd_(false) {}

    static Transport fromHandle(HANDLE h, bool pipeServerEnd = false) {
        Transport t; t.h_ = h; t.pipeServerEnd_ = pipeServerEnd; return t;
    }
    static Transport fromSocket(SOCKET s) {
        Transport t; t.s_ = s; return t;
    }

    bool valid() const { return h_ != INVALID_HANDLE_VALUE || s_ != INVALID_SOCKET; }

    // Read exactly n bytes (loops until all of them arrive).
    bool readExact(void* buf, int n) {
        char* p = static_cast<char*>(buf);
        while (n > 0) {
            int got = 0;
            if (s_ != INVALID_SOCKET) {
                got = recv(s_, p, n, 0);
                if (got <= 0) return false;            // closed or error
            } else {
                DWORD d = 0;
                if (!ReadFile(h_, p, n, &d, NULL) || d == 0) return false;
                got = static_cast<int>(d);
            }
            p += got;
            n -= got;
        }
        return true;
    }

    // Write exactly n bytes (loops over partial writes).
    bool writeExact(const void* buf, int n) {
        const char* p = static_cast<const char*>(buf);
        while (n > 0) {
            int sent = 0;
            if (s_ != INVALID_SOCKET) {
                sent = send(s_, p, n, 0);
                if (sent <= 0) return false;
            } else {
                DWORD d = 0;
                if (!WriteFile(h_, p, n, &d, NULL) || d == 0) return false;
                sent = static_cast<int>(d);
            }
            p += sent;
            n -= sent;
        }
        return true;
    }

    bool sendMsg(const void* body, uint32_t size) {
        uint32_t len = htonl(size);
        return writeExact(&len, 4) && writeExact(body, static_cast<int>(size));
    }

    // Receives one message that must be exactly 'size' bytes long.
    bool recvMsg(void* body, uint32_t size) {
        uint32_t len = 0;
        if (!readExact(&len, 4)) return false;
        if (ntohl(len) != size) return false;          // protocol violation
        return readExact(body, static_cast<int>(size));
    }

    void close() {
        if (s_ != INVALID_SOCKET) {
            shutdown(s_, SD_BOTH);
            closesocket(s_);
            s_ = INVALID_SOCKET;
        }
        if (h_ != INVALID_HANDLE_VALUE) {
            if (pipeServerEnd_) {
                FlushFileBuffers(h_);       // let the client read our last answer
                DisconnectNamedPipe(h_);
            }
            CloseHandle(h_);
            h_ = INVALID_HANDLE_VALUE;
        }
    }

private:
    HANDLE h_;
    SOCKET s_;
    bool   pipeServerEnd_;
};

// ---------------------------------------------------------------- helpers
// Opens a pipe / COM port by path (e.g. \\.\pipe\lab5, \\.\COM1, COM1).
// Retries while the pipe does not exist yet or is busy.
inline HANDLE openByteDevice(const std::string& path, int timeoutSec) {
    std::string p = path;
    if (p.size() >= 4 && (p.compare(0, 3, "COM") == 0 || p.compare(0, 3, "com") == 0))
        p = "\\\\.\\" + p;                              // COM10+ needs the \\.\ prefix

    DWORD start = GetTickCount();
    for (;;) {
        HANDLE h = CreateFileA(p.c_str(), GENERIC_READ | GENERIC_WRITE, 0, NULL,
                               OPEN_EXISTING, 0, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            DCB dcb;
            ZeroMemory(&dcb, sizeof(dcb));
            dcb.DCBlength = sizeof(dcb);
            if (GetCommState(h, &dcb)) {                // succeeds only for real COM ports
                dcb.BaudRate = CBR_115200;
                dcb.ByteSize = 8;
                dcb.Parity   = NOPARITY;
                dcb.StopBits = ONESTOPBIT;
                SetCommState(h, &dcb);
                COMMTIMEOUTS to;
                ZeroMemory(&to, sizeof(to));            // all zero = block until data
                SetCommTimeouts(h, &to);
            }
            return h;
        }
        DWORD err = GetLastError();
        if (err == ERROR_PIPE_BUSY) WaitNamedPipeA(p.c_str(), 1000);
        else if (err != ERROR_FILE_NOT_FOUND) return INVALID_HANDLE_VALUE;
        else Sleep(250);
        if ((int)(GetTickCount() - start) > timeoutSec * 1000) return INVALID_HANDLE_VALUE;
    }
}
