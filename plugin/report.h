/* What the Save report button runs: a text file with what's needed to help someone. $1 is the plugin's folder. It has to work when the service
 * doesn't start and when files are missing, so it is in the plugin itself. It prints where the report went.
 * MPC.settings also holds passwords: only the lines named here are taken from it. */
static const char REPORT[] =
    "T=/tmp/stempc-report.$$; umask 077; trap 'rm -f $T' EXIT\n"
    "h() { echo; echo \"== $1\"; }\n"
    "{\n"
    "echo 'steMPC report. It has file names, and names of samples, from this MPC. No audio, passwords or other settings.'\n"
    "date\n"
    "h MPC; tr -d '\\000' </proc/device-tree/model; echo; echo \"MPC OS $(tr -d '\\r\\n' </tmp/com.akaipro.mpc.version)\"; uname -rm; uptime; grep -h '^VERSION=' /etc/os-release\n"
    "h steMPC; echo \"$1\"; grep -h '\"version\"' \"$1/mpc-plugin.json\"; ls -la \"$1\" \"$1/models\" \"$1/script\"\n"
    "sha256sum \"$1/stemmerd\" \"$1/bs_roformer-cli\" \"$1/stempc.so\"\n"
    "h Settings; for f in /media/az01-internal/Settings/*/MPC.settings /data/Settings/*/MPC.settings; do\n"
    "  [ -f \"$f\" ] && grep -hE 'name=\"Enhancements\\.(Enabled|VST2Support|UnverifiedControllerScripts)\"' \"$f\"; done\n"
    "h 'Controller script'; for r in /nvme /storage /data/UserData /sdcard; do [ -d \"$r/MPC Documents/Devices/steMPC\" ] && ls -la \"$r/MPC Documents/Devices/steMPC\"; done\n"
    "h Drives; df -h; for d in /nvme /media/*; do mount | grep -F \" $d type\"; [ -d \"$d/steMPC Models\" ] && ls -la \"$d/steMPC Models\"; done\n"
    "h Memory; free -m; cat /sys/class/thermal/thermal_zone*/temp\n"
    "h Running; ps | grep -E '[s]temmerd|[b]s_roformer'; systemctl status stempc --no-pager -n 0\n"
    "h Screen; ls -la /run/stempc; grep -av '^pool=' /run/stempc/state\n"
    "h 'Service log'; journalctl -u stempc --no-pager -n 200\n"
    "h 'Controller script log'; journalctl -u acvs -u inmusic-mpc --no-pager -n 3000 | grep -a stempc: | grep -v ' part ' | tail -n 60\n"
    "} >$T 2>&1\n"
    "n=0; seen=0; w=\n"
    "for d in /media/*; do\n" /* each drive that is plugged in; the partitions of a Gen1 MPC are there too */
    "  case ${d##*/} in az01-*|acvs-*) continue ;; esac\n"
    "  grep -qF \" $(echo \"$d\" | sed 's/ /\\\\040/g') \" /proc/mounts || continue\n"
    "  seen=1; cp $T \"$d/steMPC report.txt\" 2>/dev/null && n=$((n+1)) && w=${d##*/}\n"
    "done; sync\n"
    /* not on the internal drive: it's hard to get a file off that */
    "case $seen$n in 00) echo 'Plug in a USB drive first' ;; 10) echo \"The report couldn't be saved\" ;; 11) echo \"Report saved to $w\" ;; *) echo \"Report saved to $n drives\" ;; esac\n";
