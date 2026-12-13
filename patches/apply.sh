#!/bin/bash
# applies the s5e3830 patches on top of the synced tree, skips the ones already applied
# a patch for a project this rom does not have is skipped, a patch that fails is reported at the end
top=$(cd "$(dirname "$0")/../../../.." && pwd)
dir=$(cd "$(dirname "$0")" && pwd)
# unused here
touch "$top"/hardware/samsung/packages/{AdvancedDisplay,Doze}/.find-ignore 2>/dev/null || true
# the kernel tree carries its own copies of prebuilts/build-tools and system/tools/mkbootimg Android.bp files,
# soong would see every module twice
for d in build-tools kernel_build; do
    [ -d "$top/kernel/samsung/a13/$d" ] && touch "$top/kernel/samsung/a13/$d/.find-ignore"
done
failed=()
# vendor/langsdorff/patches is optional
for p in "$dir"/*/ "$top"/vendor/langsdorff/patches/*/; do
    [ -d "$p" ] || continue
    proj=$(basename "$p" | tr _ / | sed 's|samsung/slsi|samsung_slsi|; s|scsc/wifibt/wpa/supplicant/lib|scsc_wifibt/wpa_supplicant_lib|')
    if [ ! -d "$top/$proj/.git" ] && [ ! -f "$top/$proj/.git" ]; then
        echo "skip $proj (not in this tree)"
        continue
    fi
    for f in "$p"*.patch; do
        [ -e "$f" ] || continue
        if git -C "$top/$proj" log -100 --format=%s | grep -qxF -- "$(git mailinfo /dev/null /dev/null < "$f" | sed -n 's/^Subject: //p')"; then
            echo "skip $proj $(basename "$f")"
            continue
        fi
        echo "apply $proj $(basename "$f")"
        if ! git -C "$top/$proj" -c user.name=Langsdorff -c user.email=131063968+clangsdorff@users.noreply.github.com am -q --3way "$f"; then
            git -C "$top/$proj" am --abort
            failed+=("$proj/$(basename "$f")")
        fi
    done
done
if [ ${#failed[@]} -gt 0 ]; then
    echo
    echo "FAILED patches:"
    printf '  %s\n' "${failed[@]}"
    exit 1
fi
