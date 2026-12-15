#!/bin/bash
# applies the s5e3830 patches on top of the synced MistOS (lineage based) tree, skips the ones already applied.
# a patch for a project this rom does not have is skipped, a patch that fails is reported at the end.
#
#   apply.sh           apply everything
#   apply.sh --check   dry run, changes nothing, prints ok / fixup / FAIL per patch
#
# when "git am" can't apply a patch and fixups/<project>/<patch>.py exists, the hunks that fit are applied with
# "git apply --reject", the fixup rewrites the rest for this tree and the result is committed with the patch's
# own message. a fixup stops with an error if the code isn't what it expects, nothing is half applied.
check=0
[ "$1" = "--check" ] && check=1

dir=$(cd "$(dirname "$0")" && pwd)
top=${ANDROID_BUILD_TOP:-$(cd "$dir/../../../.." && pwd)}
if [ ! -e "$top/build/envsetup.sh" ]; then
    echo "can't find the tree root ($top), export ANDROID_BUILD_TOP" >&2
    exit 1
fi

committer=(-c user.name=Langsdorff -c user.email=131063968+clangsdorff@users.noreply.github.com)

if [ $check = 0 ]; then
    # unused here
    touch "$top"/hardware/samsung/packages/{AdvancedDisplay,Doze}/.find-ignore 2>/dev/null || true
    # the kernel tree carries its own copies of prebuilts/build-tools and system/tools/mkbootimg Android.bp files,
    # soong would see every module twice
    for d in build-tools kernel_build/mkbootimg/gki; do
        [ -d "$top/kernel/samsung/a13/$d" ] && touch "$top/kernel/samsung/a13/$d/.find-ignore"
    done
fi

# the crdroid pocket service is already part of this rom
pocket_in_rom=0
if [ -e "$top/frameworks/base/core/java/android/pocket/PocketManager.java" ] &&
        ! git -C "$top/frameworks/base" log -100 --format=%s | grep -qxF "base: port the crdroid pocket lock"; then
    pocket_in_rom=1
fi

failed=()

# apply a patch that "git am" refused with the hunks that fit plus its fixup script
apply_with_fixup() {
    local repo=$1 f=$2 fix=$3 mark rejs info msg
    if [ -n "$(git -C "$repo" status --porcelain)" ]; then
        echo "  $repo has uncommitted changes, not touching it"
        return 1
    fi
    mark=$(mktemp)
    git -C "$repo" apply --reject "$f" >/dev/null 2>&1
    if ! (cd "$repo" && python3 -I "$fix"); then
        git -C "$repo" checkout -q -- . 2>/dev/null
        git -C "$repo" clean -fdq 2>/dev/null
        rm -f "$mark"
        return 1
    fi
    find "$repo" -name '*.rej' -newer "$mark" -delete 2>/dev/null
    rm -f "$mark"
    info=$(mktemp); msg=$(mktemp)
    git mailinfo "$msg" /dev/null < "$f" > "$info"
    { sed -n 's/^Subject: //p' "$info"; echo; cat "$msg"; } > "$msg.full"
    git -C "$repo" add -A
    git -C "$repo" "${committer[@]}" commit -q \
        --author="$(sed -n 's/^Author: //p' "$info") <$(sed -n 's/^Email: //p' "$info")>" -F "$msg.full"
    local rc=$?
    rm -f "$info" "$msg" "$msg.full"
    return $rc
}

# vendor/langsdorff/patches is optional
for p in "$dir"/*/ "$top"/vendor/langsdorff/patches/*/; do
    [ -d "$p" ] || continue
    [ "$(basename "$p")" = fixups ] && continue
    proj=$(basename "$p" | tr _ / | sed 's|samsung/slsi|samsung_slsi|; s|scsc/wifibt/wpa/supplicant/lib|scsc_wifibt/wpa_supplicant_lib|')
    if [ ! -d "$top/$proj/.git" ] && [ ! -f "$top/$proj/.git" ]; then
        echo "skip $proj (not in this tree)"
        continue
    fi
    for f in "$p"*.patch; do
        [ -e "$f" ] || continue
        name=$(basename "$f")
        subject=$(git mailinfo /dev/null /dev/null < "$f" | sed -n 's/^Subject: //p')

        if [ $pocket_in_rom = 1 ]; then
            case "$name" in
                *pocket*|*skip-face-auth-while-in-pocket*)
                    echo "skip $proj $name (rom already has a pocket service)"
                    continue ;;
            esac
        fi

        if git -C "$top/$proj" log -100 --format=%s | grep -qxF -- "$subject"; then
            echo "skip $proj $name"
            continue
        fi

        fix="$dir/fixups/$(basename "$p")/${name%.patch}.py"

        if [ $check = 1 ]; then
            if git -C "$top/$proj" apply --check "$f" 2>/dev/null; then
                echo "ok     $proj $name"
            elif [ -e "$fix" ]; then
                echo "fixup  $proj $name"
            else
                echo "FAIL   $proj $name"
                failed+=("$proj/$name")
            fi
            continue
        fi

        echo "apply $proj $name"
        if git -C "$top/$proj" "${committer[@]}" am -q --3way "$f" 2>/dev/null; then
            continue
        fi
        git -C "$top/$proj" am --abort 2>/dev/null
        if [ -e "$fix" ]; then
            echo "  git am failed, using fixups/$(basename "$p")/$(basename "$fix")"
            apply_with_fixup "$top/$proj" "$f" "$fix" && continue
        fi
        failed+=("$proj/$name")
    done
done

if [ ${#failed[@]} -gt 0 ]; then
    echo
    echo "FAILED patches:"
    printf '  %s\n' "${failed[@]}"
    exit 1
fi
