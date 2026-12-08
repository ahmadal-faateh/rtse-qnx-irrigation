#!/bin/sh
cd /tmp
rm -rf /tmp/results
mkdir -p /tmp/results
chmod +x edge_controller ipc_security_broker telemetry_client
slay -f ipc_security_broker telemetry_client 2>/dev/null

./ipc_security_broker > results/broker.log 2>&1 &
sleep 1
./telemetry_client > results/telemetry.log 2>&1 &
sleep 1

for mode in baseline resolution; do
    if [ $mode = baseline ]; then flag=-b; else flag=-r; fi
    ./edge_controller $flag -t 30 -o results/$mode.csv > results/$mode.log 2>&1 &
    sleep 3
    tracelogger -w -k 256 -s 5 -f results/$mode.kev > results/${mode}_tracelogger.log 2>&1
    wait $!
done

./telemetry_client -s > results/security.log 2>&1
./telemetry_client -D base > results/deadlock.log 2>&1
./telemetry_client -D fix >> results/deadlock.log 2>&1
./edge_controller -r -t 8 -S 3 -o results/watchdog.csv > results/watchdog.log 2>&1

slay -f telemetry_client
sleep 1
slay -f ipc_security_broker

for f in baseline resolution security deadlock watchdog; do
    echo "################ $f ################"
    cat results/$f.log
done
echo "################ broker / telemetry (tail) ################"
tail -n 12 results/broker.log
tail -n 5 results/telemetry.log
ls -l results
