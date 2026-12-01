#!/usr/bin/env bash
# Shared offline Japanese bitmap-font preparation.
# Source this file, then call: vkvm_prepare_japanese_font ROOT TARGET_ID

vkvm_prepare_japanese_font() {
    local root=${1:-} target=${2:-} profile set text_file base tmp generated header json sig generated_file
    if [[ -z "$root" || -z "$target" ]]; then
        echo "japanese-font: usage: vkvm_prepare_japanese_font ROOT TARGET_ID" >&2
        return 2
    fi
    if [[ ! "$target" =~ ^[A-Za-z0-9_-]+$ ]]; then
        echo "japanese-font: unsafe target id: $target" >&2
        return 2
    fi
    root=$(cd "$root" 2>/dev/null && pwd) || {
        echo "japanese-font: root does not exist: $1" >&2
        return 2
    }

    profile=${VKVM_JAPANESE_FONT_PROFILE:-}
    case "$profile" in
        ""|legacy) VKVM_FONT_PROFILE=; VKVM_FONT_SET=; VKVM_FONT_GENERATED_DIR=; VKVM_FONT_HEADER=; VKVM_FONT_SIGNATURE=legacy; export VKVM_FONT_PROFILE VKVM_FONT_SET VKVM_FONT_GENERATED_DIR VKVM_FONT_HEADER VKVM_FONT_SIGNATURE; return 0 ;;
        compact|standard|roomy) ;;
        *) echo "japanese-font: VKVM_JAPANESE_FONT_PROFILE must be empty, legacy, compact, standard, or roomy" >&2; return 2 ;;
    esac
    set=${VKVM_JAPANESE_FONT_SET:-custom-utf8}
    case "$set" in
        ascii-kana|custom-utf8|jis1|jis0208|full-jis0208) ;;
        *) echo "japanese-font: unsupported VKVM_JAPANESE_FONT_SET: $set" >&2; return 2 ;;
    esac
    text_file=${VKVM_JAPANESE_FONT_TEXT_FILE:-}
    if [[ -n "$text_file" ]]; then
        if [[ "$set" != custom-utf8 ]]; then
            echo "japanese-font: VKVM_JAPANESE_FONT_TEXT_FILE requires VKVM_JAPANESE_FONT_SET=custom-utf8" >&2
            return 2
        fi
        if [[ "$text_file" != /* ]]; then text_file="$root/$text_file"; fi
        if [[ ! -f "$text_file" || ! -r "$text_file" ]]; then
            echo "japanese-font: text file is not readable: $text_file" >&2
            return 2
        fi
    fi
    base="$root/build/font-generated/$target"
    generated="$base/$profile-$set"
    mkdir -p "$base" || return 1
    tmp=$(mktemp -d "$base/.tmp.XXXXXX") || return 1
    local old_return_trap
    old_return_trap=$(trap -p RETURN || true)
    trap 'rm -rf -- "$tmp"; if [[ -n "$old_return_trap" ]]; then eval "$old_return_trap"; else trap - RETURN; fi' RETURN
    if [[ -n "$text_file" ]]; then
        python3 "$root/tools/japanese_font_generator.py" --output-dir "$tmp" --profile "$profile" --set "$set" --text-file "$text_file" || return 1
    else
        python3 "$root/tools/japanese_font_generator.py" --output-dir "$tmp" --profile "$profile" --set "$set" || return 1
    fi
    header="japanese_${profile}_${set}.h"; json="japanese_${profile}_${set}.json"
    if [[ ! -s "$tmp/$header" || ! -s "$tmp/$json" ]]; then
        echo "japanese-font: generator did not produce $header and $json" >&2
        return 1
    fi
    mkdir -p "$generated" || return 1
    for generated_file in "$header" "$json"; do
        if [[ ! -e "$generated/$generated_file" ]] || ! cmp -s "$tmp/$generated_file" "$generated/$generated_file"; then
            mv -f "$tmp/$generated_file" "$generated/$generated_file" || return 1
        fi
    done
    generator_hash=$(sha256sum "$root/tools/japanese_font_generator.py" | awk '{print $1}')
    source_hash=$(cd "$root" && find fonts/sources -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum | sha256sum | awk '{print $1}')
    sig="profile=$profile set=$set generator=$generator_hash sources=$source_hash header=$(sha256sum "$generated/$header" | awk '{print $1}') json=$(sha256sum "$generated/$json" | awk '{print $1}')"
    VKVM_FONT_PROFILE="$profile"; VKVM_FONT_SET="$set"; VKVM_FONT_GENERATED_DIR="$generated"; VKVM_FONT_HEADER="$header"; VKVM_FONT_SIGNATURE="$sig"
    export VKVM_FONT_PROFILE VKVM_FONT_SET VKVM_FONT_GENERATED_DIR VKVM_FONT_HEADER VKVM_FONT_SIGNATURE
    return 0
}
