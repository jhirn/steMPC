/* What SAVE REPORT on the "Not working?" page runs: a text file with what's needed to help someone. $1 is the plugin's folder. It has to work when the service
 * doesn't start and when files are missing, so it is in the plugin itself. It prints how it went, and the file's path.
 * MPC.settings also holds passwords: only the lines named here are taken from it. Nothing in it may say whose MPC it is: the names of
 * drives, samples and projects are taken out at the end, and the MPC's network name, network drives and command lines are never in it. */
static const char REPORT[] =
    "T=/tmp/stempc-report.$$; umask 077; trap 'rm -f $T $T.in $T.sed' EXIT\n"
    "h() { echo; echo \"== $1\"; }\n"
    "{\n"
    "echo 'steMPC report. Names of drives, samples and projects are taken out. It has the names of model files.'\n"
    "date\n"
    "h MPC; tr -d '\\000' </proc/device-tree/model; echo; echo \"MPC OS $(tr -d '\\r\\n' </tmp/com.akaipro.mpc.version)\"; tr '\\000' ' ' </proc/device-tree/compatible; echo; uname -rm; uptime; grep -h '^VERSION=' /etc/os-release\n"
    "h steMPC; echo \"$1\"; grep -h '\"version\"' \"$1/mpc-plugin.json\"; ls -la \"$1\" \"$1/models\" \"$1/script\"\n"
    "sha256sum \"$1/stemmerd\" \"$1/bs_roformer-cli\" \"$1/stempc.so\"\n"
    "h Settings; for f in /media/az01-internal/Settings/*/MPC.settings /data/Settings/*/MPC.settings; do\n"
    "  [ -f \"$f\" ] && grep -hE 'name=\"Enhancements\\.(Enabled|VST2Support|UnverifiedControllerScripts)\"' \"$f\"; done\n"
    "h 'Controller script'; for r in /nvme /storage /data/UserData /sdcard; do [ -d \"$r/MPC Documents/Devices/steMPC\" ] && ls -la \"$r/MPC Documents/Devices/steMPC\"; done\n"
    "h Drives; df -h | grep -E '^(Filesystem|/dev/|tmpfs|overlay)'; for d in /nvme /media/*; do mount | grep -F \" $d type\"; [ -d \"$d/steMPC Models\" ] && ls -la \"$d/steMPC Models\"; done\n"
    "h Memory; free -m; cat /sys/class/thermal/thermal_zone*/temp\n"
    "h Running; for p in stemmerd bs_roformer-cli; do echo \"$p: $(pidof $p)\"; done; systemctl status stempc --no-pager -n 0\n"
    "h Screen; ls -la /run/stempc; grep -aE '^(merge|phase|status|detail|progress|suse|scount|sused|sfree|mview|dltext|dlprogress|act|dname|umodel|opt[0-9]_on|hint)=' /run/stempc/state\n"
    "h 'Service log'; journalctl -u stempc --no-pager --no-hostname -n 200\n"
    "h 'Controller script log'; journalctl -u acvs -u inmusic-mpc --no-pager --no-hostname -n 3000 | grep -a stempc: | grep -v ' part ' | tail -n 60\n"
    "} >$T.in 2>&1\n"
    /* the longest names first, so one that is part of another doesn't break it; very short ones only as a folder */
    "i=0; for d in /media/*; do w=${d##*/}; case $w in az01-*|acvs-*|'*') continue ;; esac; i=$((i+1))\n"
    "  q=$(printf %s \"$w\" | sed 's/[][\\.*^$#+?(){}|]/\\\\&/g'); echo \"${#w} s#/media/$q#/media/drive $i#g\"; [ ${#w} -gt 3 ] && echo \"${#w} s#$q#drive $i#g\"\n"
    "done | sort -rn | cut -d' ' -f2- >$T.sed\n"
    "cat >>$T.sed <<'END'\n"
    "s#/[^\"=]*\\.(wav|aiff?|mp3|flac|ogg|rex|rx2|sxq|xpj|xpm|xpn)#a file#Ig\n"
    "s#/[^\"=]*_\\[ProjectData\\][^\"]*#a project#g\n"
    "s#(/Samples/steMPC/)[^\":]*#\\1a folder#g\n"
    "END\n"
    "sed -E -f $T.sed $T.in >$T || exit 1\n"
    "n=0; seen=0; p=\n"
    "for d in /media/*; do\n" /* each drive that is plugged in; the partitions of a Gen1 MPC are there too */
    "  case ${d##*/} in az01-*|acvs-*) continue ;; esac\n"
    "  grep -qF \" $(echo \"$d\" | sed 's/ /\\\\040/g') \" /proc/mounts || continue\n"
    "  seen=1; cp $T \"$d/steMPC report.txt\" 2>/dev/null && n=$((n+1)) && p=$d\n"
    "done; sync\n"
    /* not on the internal drive: it's hard to get a file off that */
    "case $seen$n in 00) echo 'Plug in a USB drive first' ;; 10) echo \"The report couldn't be saved\" ;; 11) echo \"Report saved to\" ;; *) echo \"steMPC report.txt saved to $n drives\" ;; esac\n"
    "[ $n = 0 ] || echo \"$p/steMPC report.txt\"\n"; /* to show, and to open */
