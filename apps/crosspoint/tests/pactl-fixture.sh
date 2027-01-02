#!/bin/sh
mode=normal
if [ -f "$0.mode" ]; then read -r mode < "$0.mode"; fi
case "$1:$3" in
--format=json:sinks)
    case "$mode" in
    bad) echo '{"sinks":123}'; exit ;;
    single) echo '[{"name":"out.z","properties":{"media.class":"Audio/Sink"}}]'; exit ;;
    hold) : > "$0.started"; exec /bin/sleep 8 ;;
    esac
    echo '[
      {"name":"out.z","state":"SUSPENDED","properties":{"media.class":"Audio/Sink"}},
      {"name":"input","properties":{"media.class":"Audio/Source"}},
      {"name":"crosspoint_bbbbbbbbbbbbbbbbbbbbbbbb","properties":{"media.class":"Audio/Sink"}},
      {"name":"offline","properties":{"media.class":"Audio/Sink","node.disabled":"true"}},
      {"name":"hdmi","active_port":"port","ports":[{"name":"port","availability":"not available"},{"name":"other","availability":"yes"}],"properties":{"media.class":"Audio/Sink"}},
      {"name":"unplugged","ports":[{"name":"gone","availability":"no"}],"properties":{"media.class":"Audio/Sink"}},
      {"name":"@DEFAULT_SINK@","properties":{"media.class":"Audio/Sink"}},
      {"name":"123","properties":{"media.class":"Audio/Sink"}},
      {"name":"out.b","active_port":"jack","ports":[{"name":"jack","availability":"availability unknown"}],"properties":{"media.class":"Audio/Sink"}},
      {"name":"out.a","properties":{"media.class":"Audio/Sink"}}
    ]' ;;
--format=json:sources)
    echo '[
      {"name":"in.z","properties":{"media.class":"Audio/Source"}},
      {"name":"out.z.monitor","properties":{"media.class":"Audio/Source"}},
      {"name":"listen","properties":{"media.class":"Audio/Source","device.class":"monitor"}},
      {"name":"loop","monitor_of_sink":"out.z","properties":{"media.class":"Audio/Source"}},
      {"name":"missing","properties":{}},
      {"name":"in.a","monitor_source":"n/a","properties":{"media.class":"Audio/Source"}}
    ]' ;;
get-default-*:)
    kind=${1#get-default-}
    if [ "$mode" = stale ] && [ "$kind" = sink ]; then : > "$0.stale"; fi
    if [ "$mode" = missing ]; then echo disconnected; exit; fi
    if [ -f "$0.$kind" ]; then read -r name < "$0.$kind"; echo "$name"
    elif [ "$kind" = sink ]; then echo out.z
    else echo in.z; fi ;;
set-default-*:)
    echo "$@" >> "$0.log"
    if [ "$mode" != reject ]; then echo "$2" > "$0.${1#set-default-}"; fi ;;
*) exit 1 ;;
esac
