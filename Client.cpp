// Client.cpp - Lab 5: record client.
//
// Usage:  Client.exe --mode pipe   [--server .] [--name lab5]
//         Client.exe --mode tcp    --host <ip> [--port 5000]
//         Client.exe --mode serial --path COM1        (inside the VM)
#include "common.h"

#include <iostream>
#include <sstream>

using namespace std;

struct Options {
    string mode = "pipe";
    string server = ".";            // pipe host
    string name = "lab5";
    string host = "127.0.0.1";
    int    port = 5000;
    string path = "COM1";
};

static bool connectToServer(const Options& o, Transport& t) {
    if (o.mode == "pipe" || o.mode == "serial") {
        string path = (o.mode == "pipe") ? "\\\\" + o.server + "\\pipe\\" + o.name : o.path;
        HANDLE h = openByteDevice(path, 30);
        if (h == INVALID_HANDLE_VALUE) { cerr << "Cannot open " << path << ", error " << GetLastError() << endl; return false; }
        t = Transport::fromHandle(h);
        return true;
    }
    addrinfo hints, *res = NULL;
    ZeroMemory(&hints, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(o.host.c_str(), to_string(o.port).c_str(), &hints, &res) != 0) {
        cerr << "Cannot resolve " << o.host << endl;
        return false;
    }
    SOCKET s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (connect(s, res->ai_addr, (int)res->ai_addrlen) != 0) {
        cerr << "connect to " << o.host << ":" << o.port << " failed, error " << WSAGetLastError() << endl;
        closesocket(s);
        freeaddrinfo(res);
        return false;
    }
    freeaddrinfo(res);
    BOOL nodelay = TRUE;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&nodelay, sizeof(nodelay));
    t = Transport::fromSocket(s);
    return true;
}

// ---------------------------------------------------------------- console input
static bool askLine(const string& prompt, string& s) {
    cout << prompt;
    return static_cast<bool>(getline(cin, s));
}

static bool askInt(const string& prompt, int& v) {
    string s;
    for (;;) {
        if (!askLine(prompt, s)) return false;
        try { size_t p; v = stoi(s, &p); if (p == s.size()) return true; } catch (...) {}
        cout << "Not an integer." << endl;
    }
}

static bool askDouble(const string& prompt, double& v) {
    string s;
    for (;;) {
        if (!askLine(prompt, s)) return false;
        try { size_t p; v = stod(s, &p); if (p == s.size() && v >= 0) return true; } catch (...) {}
        cout << "Not a valid number." << endl;
    }
}

static void waitEnter(const string& prompt) {
    string s;
    askLine(prompt, s);            // on EOF just continue
}

static void printRecord(const employee& e) {
    printf("  ID: %d  Name: %s  Hours: %.2f\n", e.num, e.name, e.hours);
}

// ---------------------------------------------------------------- requests
static bool call(Transport& t, int cmd, int num, const employee* rec, Response& rs) {
    Request rq;
    memset(&rq, 0, sizeof(rq));
    rq.cmd = cmd;
    rq.num = num;
    if (rec) rq.rec = *rec;
    return t.sendMsg(&rq, sizeof(rq)) && t.recvMsg(&rs, sizeof(rs));
}

static const char* statusText(int st) {
    switch (st) {
    case ST_NOT_FOUND: return "no employee with this ID";
    case ST_BAD_STATE: return "command not allowed in the current state";
    default:           return "server error";
    }
}

// Returns false if the connection is lost.
static bool modifyRecord(Transport& t) {
    int num;
    if (!askInt("Employee ID to modify: ", num)) return true;
    cout << "Requesting write access (waits if the record is busy)..." << endl;

    Response rs;
    if (!call(t, CMD_WRITE, num, NULL, rs)) return false;
    if (rs.status != ST_OK) { cout << "Failed: " << statusText(rs.status) << endl; return true; }

    cout << "Record received:" << endl;
    printRecord(rs.rec);

    employee e = rs.rec;
    string name;
    double hours;
    bool haveInput = askLine("New name (max 9 chars): ", name) && askDouble("New hours: ", hours);
    if (haveInput) {
        if (name.empty()) name = e.name;
        strncpy_s(e.name, sizeof(e.name), name.c_str(), _TRUNCATE);
        e.hours = hours;
        waitEnter("Press Enter to send the modified record...");
        if (!call(t, CMD_UPDATE, num, &e, rs)) return false;
        if (rs.status == ST_OK) cout << "Record updated." << endl;
        else cout << "Update failed: " << statusText(rs.status) << endl;
    }

    waitEnter("Press Enter to release the record...");
    if (!call(t, CMD_RELEASE, num, NULL, rs)) return false;
    cout << "Record released." << endl;
    return true;
}

static bool readRecord(Transport& t) {
    int num;
    if (!askInt("Employee ID to read: ", num)) return true;
    cout << "Requesting read access (waits if somebody is modifying it)..." << endl;

    Response rs;
    if (!call(t, CMD_READ, num, NULL, rs)) return false;
    if (rs.status != ST_OK) { cout << "Failed: " << statusText(rs.status) << endl; return true; }

    cout << "Record received:" << endl;
    printRecord(rs.rec);

    waitEnter("Press Enter to release the record...");
    if (!call(t, CMD_RELEASE, num, NULL, rs)) return false;
    cout << "Record released." << endl;
    return true;
}

// ---------------------------------------------------------------- main
int main(int argc, char** argv) {
    Options o;
    for (int i = 1; i + 1 < argc; i += 2) {
        string a = argv[i], v = argv[i + 1];
        if (a == "--mode") o.mode = v;
        else if (a == "--server") o.server = v;
        else if (a == "--name") o.name = v;
        else if (a == "--host") o.host = v;
        else if (a == "--port") o.port = atoi(v.c_str());
        else if (a == "--path") o.path = v;
    }

    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);

    Transport t;
    if (!connectToServer(o, t)) return 1;
    cout << "Connected to the server (" << o.mode << ")." << endl;

    bool alive = true;
    while (alive) {
        cout << "\n1 - modify a record\n2 - read a record\n0 - exit\n";
        string c;
        if (!askLine("> ", c) || c == "0") break;
        if (c == "1") alive = modifyRecord(t);
        else if (c == "2") alive = readRecord(t);
        else cout << "Unknown command." << endl;
    }

    if (alive) { Response rs; call(t, CMD_QUIT, 0, NULL, rs); }
    else cout << "Connection to the server lost." << endl;
    t.close();
    WSACleanup();
    return alive ? 0 : 1;
}
