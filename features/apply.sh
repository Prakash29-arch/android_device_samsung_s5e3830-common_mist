#!/bin/bash
# applies optional s5e3830 feature patches on top of the synced tree, skips the ones already applied
set -e
top=$(cd "$(dirname "$0")/../../../.." && pwd)
dir=$(cd "$(dirname "$0")" && pwd)

if [ "$#" -gt 0 ]; then
    features=("$@")
else
    features=()
    for f in "$dir"/*/; do
        [ -d "$f" ] && features+=("$(basename "$f")")
    done
fi

for feat in "${features[@]}"; do
    [ -d "$dir/$feat" ] || { echo "unknown feature: $feat" >&2; exit 1; }
    for p in "$dir/$feat"/*/; do
        [ -d "$p" ] || continue
        proj=$(basename "$p" | tr _ / | sed 's|samsung/slsi|samsung_slsi|; s|scsc/wifibt/wpa/supplicant/lib|scsc_wifibt/wpa_supplicant_lib|')
        for f in "$p"*.patch; do
            [ -e "$f" ] || continue
            if git -C "$top/$proj" log -100 --format=%s | grep -qxF -- "$(git mailinfo /dev/null /dev/null < "$f" | sed -n 's/^Subject: //p')"; then
                echo "skip $proj $(basename "$f")"
                continue
            fi
            echo "apply $proj $(basename "$f")"
            git -C "$top/$proj" -c user.name=Langsdorff -c user.email=131063968+clangsdorff@users.noreply.github.com am -q --3way "$f" || { git -C "$top/$proj" am --abort; exit 1; }
        done
    done
done
