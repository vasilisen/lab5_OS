#!/bin/bash
# TCP mode: two readers hold record 2 at the same time; a writer must wait for both.
cd "$(dirname "$0")"; rm -f emp.bin
BIN=../bin
( echo emp.bin; echo 2; echo "1 Ann 10"; echo "2 Bob 20"; echo 0; echo 3; sleep 9; echo exit ) | $BIN/Server.exe --mode tcp --port 5055 > server_tcp.log 2>&1 &
sleep 1.5
( echo 2; echo 2; sleep 2; echo; echo 0 ) | $BIN/Client.exe --mode tcp --host 127.0.0.1 --port 5055 > tA.log 2>&1 &
( echo 2; echo 2; sleep 3; echo; echo 0 ) | $BIN/Client.exe --mode tcp --host 127.0.0.1 --port 5055 > tB.log 2>&1 &
sleep 0.7
( echo 1; echo 2; echo Rob; echo 5; echo; echo; echo 0 ) | $BIN/Client.exe --mode tcp --host 127.0.0.1 --port 5055 > tC.log 2>&1 &
wait
