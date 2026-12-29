#!/bin/sh
cfg="${XDG_CONFIG_HOME:-$HOME/.config}/y900-dolby"
p=$(readlink -f "$cfg/profile" 2>/dev/null || true)
b=$(basename "$p" 2>/dev/null || true)
prof=game
orient=landscape
case "$b" in
    dynamic-*.params|dynamic.params) prof=dynamic ;;
    movie-*.params|movie.params) prof=movie ;;
    music-*.params|music.params) prof=music ;;
    game-*.params|game.params) prof=game ;;
    loud-*.params|loud.params) prof=loud ;;
    *) prof=game ;;
esac
case "$b" in
    *portrait.params|portrait.params) orient=portrait ;;
esac
post=off
if [ -r "$cfg/post" ]; then
    post=$(head -n 1 "$cfg/post" 2>/dev/null | tr -d '[:space:]' || true)
fi
case "$post" in
    loud|on|1) post=loud ;;
    *) post=off ;;
esac
avail=0
if command -v y900-dolby-switch >/dev/null 2>&1 && command -v y900-dolby-post >/dev/null 2>&1; then
    avail=1
fi
printf '%s|%s|%s|%s\n' "$prof" "$orient" "$post" "$avail"
