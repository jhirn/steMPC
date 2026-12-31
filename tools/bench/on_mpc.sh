#!/bin/sh
# usage: bench.sh <tag> <cpumask> <threads> <model> <wav> [engine options]
cd /data/stembench || exit 1
renice -n 19 -p $$ >/dev/null
if [ "$GPU" = 1 ]; then export LD_LIBRARY_PATH=$PWD/vk VK_DRIVER_FILES=$PWD/vk/icd.json; E=./cli-vk; else export BSR_FORCE_CPU=1; E=./cli-cpu; fi
tag=$1; mask=$2; n=$3; model=$4; wav=$5; shift 5
[ "$n" != 0 ] && export BSR_THREADS=$n
mkdir -p out; s=$(cut -d' ' -f1 /proc/uptime)
taskset $mask $E $model $wav out/$tag.wav "$@" > out/$tag.log 2>&1 &
p=$!; hwm=0; hot=0; thr=0
while kill -0 $p 2>/dev/null; do
  h=$(awk '/VmHWM/{print int($2/1024)}' /proc/$p/status 2>/dev/null); [ -n "$h" ] && hwm=$h
  t=$(awk '/^Threads/{print $2}' /proc/$p/status 2>/dev/null); [ -n "$t" ] && thr=$t
  c=$(cat /sys/class/thermal/thermal_zone1/temp); [ "$c" -gt "$hot" ] && hot=$c
  sleep 1; done
wait $p; rc=$?; e=$(cut -d' ' -f1 /proc/uptime)
echo "RESULT $tag rc=$rc wall=$(awk "BEGIN{print $e-$s}")s peakMB=$hwm threads=$thr maxC=$((hot/1000)) $(tr '\r' '\n' < out/$tag.log | grep -a 'Processed in')" | tee -a results.txt
