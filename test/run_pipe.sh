#!/bin/bash
# Local pipe mode: one writer holds record 1 for 3 s; a reader and a second writer must wait; reader of record 2 must not.
cd "$(dirname "$0")"; rm -f emp.bin
BIN=../bin
( echo emp.bin; echo 3; echo "1 Ann 10"; echo "2 Bob 20"; echo "3 Carl 30"; echo 0; echo 3; sleep 14; echo exit ) | $BIN/Server.exe --mode pipe --name t5 > server.log 2>&1 &
sleep 1.5
( echo 1; echo 1; echo Anna; echo 11.5; sleep 0.3; echo; sleep 3; echo; echo 0 ) | $BIN/Client.exe --mode pipe --name t5 > cA.log 2>&1 &
sleep 1
( echo 2; echo 1; sleep 0.2; echo; echo 2; echo 2; echo; echo 0 ) | $BIN/Client.exe --mode pipe --name t5 > cB.log 2>&1 &
( echo 1; echo 1; echo Zed; echo 99; echo; echo; echo 1; echo 77; echo; echo 0 ) | $BIN/Client.exe --mode pipe --name t5 > cC.log 2>&1 &
wait
