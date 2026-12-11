#!/bin/bash
# Serial/VM mode: bridge splits every byte stream into 1..7 byte chunks.
# (forward-slash pipe paths avoid Git-Bash backslash mangling; Windows accepts them)
cd "$(dirname "$0")"; rm -f emp.bin
BIN=../bin
$BIN/vmbridge.exe //./pipe/vm_host //./pipe/vm_guest > bridge.log 2>&1 &
sleep 1
( echo emp.bin; echo 2; echo "1 Ann 10"; echo "2 Bob 20"; sleep 8; echo exit ) | $BIN/Server.exe --mode serial --path //./pipe/vm_host > server_ser.log 2>&1 &
sleep 1
( echo 1; echo 1; echo Vm; echo 42; echo; echo; echo 2; echo 1; echo; echo 0 ) | $BIN/Client.exe --mode serial --path //./pipe/vm_guest > sC.log 2>&1
sleep 3; kill %1 2>/dev/null; wait
