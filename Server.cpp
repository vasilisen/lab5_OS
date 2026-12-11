// Server.cpp - Lab 5: record server over named pipes / TCP / serial (VM COM port).
//
// Usage:  Server.exe                      (startup menu)
//         Server.exe --mode pipe   [--name lab5]
//         Server.exe --mode tcp    [--bind 0.0.0.0] [--port 5000]
//         Server.exe --mode serial [--path \\.\pipe\vbox_com1]
#include "common.h"

#include <condition_variable>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

using namespace std;

// ---------------------------------------------------------------- globals
static string g_fileName;
static mutex  g_fileMutex;      // protects the binary file
static mutex  g_logMutex;       // keeps console lines whole

// Per-record reader/writer lock table.
struct RecordLock { int readers = 0; bool writer = false; };
static map<int, RecordLock> g_locks;
static mutex                g_lockMutex;
static condition_variable   g_lockCv;

// Number of finished client sessions.
static int                g_finished = 0;
static mutex              g_finMutex;
static condition_variable g_finCv;

static vector<thread> g_sessions;   // only touched by the accepting thread / main

static void logLine(const string& s) {
    lock_guard<mutex> lk(g_logMutex);
    cout << s << endl;
}

// ---------------------------------------------------------------- file access
static bool readRecord(int num, employee& out) {
    lock_guard<mutex> lk(g_fileMutex);
    ifstream f(g_fileName, ios::binary);
    employee e;
    while (f.read(reinterpret_cast<char*>(&e), sizeof(e))) {
        if (e.num == num) { out = e; return true; }
    }
    return false;
}

static bool writeRecord(const employee& rec) {
    lock_guard<mutex> lk(g_fileMutex);
    fstream f(g_fileName, ios::binary | ios::in | ios::out);
    employee e;
    streampos pos = 0;
    while (f.read(reinterpret_cast<char*>(&e), sizeof(e))) {
        if (e.num == rec.num) {
            f.clear();
            f.seekp(pos);
            f.write(reinterpret_cast<const char*>(&rec), sizeof(rec));
            f.flush();
            return f.good();
        }
        pos = f.tellg();
    }
    return false;
}

static void printFile() {
    lock_guard<mutex> lk(g_fileMutex);
    ifstream f(g_fileName, ios::binary);
    employee e;
    cout << "---- " << g_fileName << " ----\n";
    while (f.read(reinterpret_cast<char*>(&e), sizeof(e)))
        printf("ID: %-5d Name: %-10s Hours: %.2f\n", e.num, e.name, e.hours);
    cout << "----------------------" << endl;
}

// ---------------------------------------------------------------- record locks
// Readers share a record, a writer needs it exclusively.
// A request that cannot be granted waits until the record is released.
static void lockRecord(int num, bool write) {
    unique_lock<mutex> lk(g_lockMutex);
    g_lockCv.wait(lk, [&] {
        RecordLock& l = g_locks[num];
        return write ? (!l.writer && l.readers == 0) : !l.writer;
    });
    RecordLock& l = g_locks[num];
    if (write) l.writer = true; else l.readers++;
}

static void unlockRecord(int num, bool write) {
    {
        lock_guard<mutex> lk(g_lockMutex);
        RecordLock& l = g_locks[num];
        if (write) l.writer = false; else l.readers--;
    }
    g_lockCv.notify_all();
}

// ---------------------------------------------------------------- one client
static void serveClient(Transport t, int id) {
    bool hasLock = false, heldWrite = false;
    int  heldNum = 0;
    string who = "[client " + to_string(id) + "] ";
    logLine(who + "connected");

    for (;;) {
        Request rq;
        if (!t.recvMsg(&rq, sizeof(rq))) break;         // disconnect / broken stream

        Response rs;
        memset(&rs, 0, sizeof(rs));
        rs.status = ST_OK;

        switch (rq.cmd) {
        case CMD_READ:
        case CMD_WRITE: {
            bool write = (rq.cmd == CMD_WRITE);
            if (hasLock) { rs.status = ST_BAD_STATE; break; }
            employee probe;
            if (!readRecord(rq.num, probe)) { rs.status = ST_NOT_FOUND; break; }
            logLine(who + (write ? "wants WRITE " : "wants READ ") + to_string(rq.num));
            lockRecord(rq.num, write);                  // may wait
            hasLock = true; heldWrite = write; heldNum = rq.num;
            if (!readRecord(rq.num, rs.rec)) rs.status = ST_ERROR;  // re-read under the lock
            logLine(who + (write ? "got WRITE lock on " : "got READ lock on ") + to_string(rq.num));
            break;
        }
        case CMD_UPDATE:
            if (!hasLock || !heldWrite || rq.rec.num != heldNum) { rs.status = ST_BAD_STATE; break; }
            rq.rec.name[sizeof(rq.rec.name) - 1] = '\0';
            if (!writeRecord(rq.rec)) rs.status = ST_ERROR;
            else logLine(who + "updated record " + to_string(heldNum));
            break;
        case CMD_RELEASE:
            if (!hasLock) { rs.status = ST_BAD_STATE; break; }
            unlockRecord(heldNum, heldWrite);
            hasLock = false;
            logLine(who + "released " + to_string(heldNum));
            break;
        case CMD_QUIT:
            break;
        default:
            rs.status = ST_BAD_STATE;
        }

        if (!t.sendMsg(&rs, sizeof(rs))) break;
        if (rq.cmd == CMD_QUIT) break;
    }

    if (hasLock) {                                      // client died holding a lock
        unlockRecord(heldNum, heldWrite);
        logLine(who + "dropped; lock on " + to_string(heldNum) + " freed");
    }
    t.close();
    logLine(who + "finished");
    {
        lock_guard<mutex> lk(g_finMutex);
        g_finished++;
    }
    g_finCv.notify_all();
}

// ---------------------------------------------------------------- settings / input
struct Settings {
    string mode = "";               // pipe | tcp | serial
    string pipeName = "lab5";
    string bindIp = "0.0.0.0";
    int    port = 5000;
    string serialPath = "\\\\.\\pipe\\vbox_com1";
};

static bool getLine(string& s) { return static_cast<bool>(getline(cin, s)); }

static string ask(const string& prompt, const string& def = "") {
    cout << prompt;
    if (!def.empty()) cout << " [" << def << "]";
    cout << ": ";
    string s;
    if (!getLine(s) || s.empty()) return def;
    return s;
}

static int askInt(const string& prompt, int def, int minV) {
    for (;;) {
        string s = ask(prompt, to_string(def));
        try {
            int v = stoi(s);
            if (v >= minV) return v;
        } catch (...) {}
        cout << "Enter an integer >= " << minV << "." << endl;
    }
}

static void parseArgs(int argc, char** argv, Settings& st) {
    for (int i = 1; i + 1 < argc; i += 2) {
        string a = argv[i], v = argv[i + 1];
        if (a == "--mode") st.mode = v;
        else if (a == "--name") st.pipeName = v;
        else if (a == "--bind") st.bindIp = v;
        else if (a == "--port") st.port = atoi(v.c_str());
        else if (a == "--path") st.serialPath = v;
    }
}

static void chooseMode(Settings& st) {
    if (!st.mode.empty()) return;                       // chosen with command-line flags
    cout << "Transport:\n 1 - local named pipe\n 2 - TCP (network)\n"
            " 3 - serial / VirtualBox COM-port pipe\n";
    string c = ask("Choice", "1");
    st.mode = (c == "2") ? "tcp" : (c == "3") ? "serial" : "pipe";
    if (st.mode == "pipe")        st.pipeName   = ask("Pipe name", st.pipeName);
    else if (st.mode == "tcp") {
        st.bindIp = ask("Bind address", st.bindIp);
        st.port   = askInt("Port", st.port, 1);
    } else st.serialPath = ask("Device path", st.serialPath);
}

// ---------------------------------------------------------------- creating the file
static void createFile() {
    g_fileName = ask("Binary file name", "employees.bin");
    int n = askInt("Number of records", 3, 1);
    ofstream f(g_fileName, ios::binary | ios::trunc);
    map<int, bool> used;
    for (int i = 0; i < n;) {
        cout << "Record " << (i + 1) << " (ID name hours): ";
        string line;
        if (!getLine(line)) { cout << "Input ended." << endl; exit(1); }
        istringstream is(line);
        employee e;
        memset(&e, 0, sizeof(e));
        string name;
        if (!(is >> e.num >> name >> e.hours)) { cout << "Format: 1 Ivan 40.5" << endl; continue; }
        if (used[e.num]) { cout << "ID already used." << endl; continue; }
        used[e.num] = true;
        strncpy_s(e.name, sizeof(e.name), name.c_str(), _TRUNCATE);   // max 9 chars
        f.write(reinterpret_cast<const char*>(&e), sizeof(e));
        i++;
    }
}

// ---------------------------------------------------------------- launching clients
static string exeDir() {
    char buf[MAX_PATH];
    GetModuleFileNameA(NULL, buf, MAX_PATH);
    string s = buf;
    return s.substr(0, s.find_last_of("\\/") + 1);
}

static bool launchClient(const string& args, vector<HANDLE>& procs) {
    string cmd = "\"" + exeDir() + "Client.exe\" " + args;
    vector<char> line(cmd.begin(), cmd.end());
    line.push_back('\0');
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    if (!CreateProcessA(NULL, line.data(), NULL, NULL, FALSE, CREATE_NEW_CONSOLE,
                        NULL, NULL, &si, &pi)) {
        logLine("CreateProcess failed, error " + to_string(GetLastError()));
        return false;
    }
    CloseHandle(pi.hThread);
    procs.push_back(pi.hProcess);
    return true;
}

// ---------------------------------------------------------------- accepting clients
static volatile bool g_stop = false;
static SOCKET        g_listen = INVALID_SOCKET;

static void acceptLoop(Settings st) {
    int id = 0;
    while (!g_stop) {
        Transport t;
        if (st.mode == "pipe") {
            string path = "\\\\.\\pipe\\" + st.pipeName;
            HANDLE h = CreateNamedPipeA(path.c_str(), PIPE_ACCESS_DUPLEX,
                PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
                PIPE_UNLIMITED_INSTANCES, 4096, 4096, 0, NULL);
            if (h == INVALID_HANDLE_VALUE) { logLine("CreateNamedPipe failed"); break; }
            if (!ConnectNamedPipe(h, NULL) && GetLastError() != ERROR_PIPE_CONNECTED) {
                CloseHandle(h);
                break;                                  // cancelled at shutdown
            }
            t = Transport::fromHandle(h, true);
        } else {
            SOCKET c = accept(g_listen, NULL, NULL);
            if (c == INVALID_SOCKET) break;             // listening socket closed
            BOOL nodelay = TRUE;
            setsockopt(c, IPPROTO_TCP, TCP_NODELAY, (const char*)&nodelay, sizeof(nodelay));
            t = Transport::fromSocket(c);
        }
        g_sessions.emplace_back(serveClient, t, ++id);
    }
}

// ---------------------------------------------------------------- main
int main(int argc, char** argv) {
    Settings st;
    parseArgs(argc, argv, st);

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) { cerr << "WSAStartup failed\n"; return 1; }

    chooseMode(st);
    createFile();
    cout << "\nCreated file:" << endl;
    printFile();

    int expected = 0;                       // clients that must finish
    vector<HANDLE> procs;
    thread acceptor;

    if (st.mode == "serial") {
        // The VM owns the pipe/COM port; we connect to it as a client.
        cout << "Connecting to " << st.serialPath << " (start the VM / bridge first)..." << endl;
        HANDLE h = openByteDevice(st.serialPath, 120);
        if (h == INVALID_HANDLE_VALUE) { cerr << "Cannot open device, error " << GetLastError() << endl; return 1; }
        expected = 1;
        g_sessions.emplace_back(serveClient, Transport::fromHandle(h), 1);
    } else {
        int launch = askInt("Number of clients to launch automatically", 2, 0);
        int remote = askInt("Number of extra (manually started / remote) clients", 0, 0);

        if (st.mode == "tcp") {
            g_listen = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            sockaddr_in a;
            ZeroMemory(&a, sizeof(a));
            a.sin_family = AF_INET;
            a.sin_port = htons((u_short)st.port);
            if (inet_pton(AF_INET, st.bindIp.c_str(), &a.sin_addr) != 1) { cerr << "Bad bind address\n"; return 1; }
            BOOL reuse = TRUE;
            setsockopt(g_listen, SOL_SOCKET, SO_REUSEADDR, (const char*)&reuse, sizeof(reuse));
            if (bind(g_listen, (sockaddr*)&a, sizeof(a)) != 0 || listen(g_listen, SOMAXCONN) != 0) {
                cerr << "bind/listen failed, error " << WSAGetLastError() << endl;
                return 1;
            }
            cout << "Listening on " << st.bindIp << ":" << st.port << endl;
        }
        acceptor = thread(acceptLoop, st);

        string cargs = (st.mode == "pipe")
            ? "--mode pipe --name " + st.pipeName
            : "--mode tcp --host 127.0.0.1 --port " + to_string(st.port);
        for (int i = 0; i < launch; i++)
            if (launchClient(cargs, procs)) expected++;
        expected += remote;
        cout << "Waiting for " << expected << " client(s)..." << endl;
    }

    // Wait until every expected client has disconnected.
    {
        unique_lock<mutex> lk(g_finMutex);
        g_finCv.wait(lk, [&] { return g_finished >= expected; });
    }

    // Stop accepting and join all threads.
    g_stop = true;
    if (acceptor.joinable()) {
        if (st.mode == "tcp") closesocket(g_listen);
        else {
            // Wake the thread blocked in ConnectNamedPipe (retry in case it was not blocked yet).
            while (WaitForSingleObject(acceptor.native_handle(), 50) != WAIT_OBJECT_0)
                CancelSynchronousIo(acceptor.native_handle());
        }
        acceptor.join();
    }
    for (auto& s : g_sessions) s.join();
    for (HANDLE p : procs) { WaitForSingleObject(p, 5000); CloseHandle(p); }

    cout << "\nAll clients finished. Modified file:" << endl;
    printFile();

    cout << "Type 'exit' to terminate the server: ";
    string cmd;
    while (getLine(cmd) && cmd != "exit") cout << "Type 'exit' to terminate the server: ";

    WSACleanup();
    return 0;
}
