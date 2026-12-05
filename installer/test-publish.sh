#!/bin/bash
#------------------------------------------------------------------------
# installer/test-publish.sh
#
# Exercise publish-release.sh's refusals by STUBBING the tools it calls.
# Runs anywhere bash and git do - it never calls stapler, spctl, shasum or
# gh for real, so it works on Linux where publish-release.sh itself cannot.
#
# WHY STUBS. Every guard in that script is about a condition you cannot
# conveniently produce on demand: a package that is signed but not
# stapled, one Gatekeeper refuses, a build from a dirty tree. Reading the
# checks proves nothing; a stub makes each condition a one-line
# environment variable and the check either fires or it does not.
#
# Publishing is the one irreversible step in the whole release - a tag
# and an asset other people can fetch - so its refusals are worth more
# than the usual amount of testing.
#------------------------------------------------------------------------
set -u

HERE="$(cd "$(dirname "$0")" && pwd)"
SCRIPT="$HERE/publish-release.sh"
[ -x "$SCRIPT" ] || { echo "test-publish: cannot execute $SCRIPT" >&2; exit 2; }
command -v git >/dev/null || { echo "test-publish: needs git" >&2; exit 2; }

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$TMP/bin"

cat > "$TMP/bin/uname" <<'EOF'
#!/bin/bash
[ "${1:-}" = "-s" ] && echo "${FAKE_UNAME:-Darwin}" || /usr/bin/uname "$@"
EOF
cat > "$TMP/bin/xcrun" <<'EOF'
#!/bin/bash
[ "${FAKE_STAPLED:-1}" = "1" ] || { echo "The validate action failed" >&2; exit 65; }
EOF
cat > "$TMP/bin/spctl" <<'EOF'
#!/bin/bash
if [ "${FAKE_GATEKEEPER:-1}" = "1" ]; then
    echo "pkg: accepted"; echo "source=Notarized Developer ID"
else
    echo "pkg: rejected"; echo "source=no usable signature"
fi
EOF
cat > "$TMP/bin/shasum" <<'EOF'
#!/bin/bash
echo "${FAKE_SHA:-aaaabbbbccccddddeeeeffff00001111222233334444555566667777888899990}  pkg"
EOF
# gh, including the Actions half: `run list` names a run (FAKE_RUN_ID, empty
# for none), `run watch` passes or fails it (FAKE_RUN_FAIL), `run download`
# makes the artifact (FAKE_NO_DLL, FAKE_SETUP_VERSION spoil it), and
# `release create` shows the release text it was given.
cat > "$TMP/bin/gh" <<'EOF'
#!/bin/bash
[ "$1" = "auth" ] && exit "${FAKE_GH_AUTH_FAIL:-0}"
if [ "$1" = "run" ]; then
    case "$2" in
        list)  echo "${FAKE_RUN_ID-4242}"; exit 0 ;;
        watch) exit "${FAKE_RUN_FAIL:-0}" ;;
        download)
            name=""; dir=""
            while [ $# -gt 0 ]; do
                case "$1" in -n) name="$2"; shift ;; -D) dir="$2"; shift ;; esac; shift
            done
            mkdir -p "$dir"
            case "$name" in
                *-windows-vst3)
                    mkdir -p "$dir/Plug.vst3/Contents/x86_64-win"
                    [ "${FAKE_NO_DLL:-0}" = 1 ] || echo dll > "$dir/Plug.vst3/Contents/x86_64-win/Plug.vst3" ;;
                *-windows-installer)
                    echo exe > "$dir/Plug-${FAKE_SETUP_VERSION:-1.0.0.1}-windows-setup.exe" ;;
                *) exit 1 ;;
            esac
            exit 0 ;;
    esac
fi
echo "gh $*"
if [ "$1" = "release" ]; then
    while [ $# -gt 0 ]; do
        case "$1" in --notes-file) cat "$2" ;; *.zip) unzip -l "$1" ;; esac; shift
    done
fi
EOF
chmod +x "$TMP/bin"/*
export PATH="$TMP/bin:$PATH"

setup () {
    rm -rf "$TMP/proj"; mkdir -p "$TMP/proj/installer"
    cd "$TMP/proj" || exit 2
    printf 'set(PLUGIN_VERSION      "1.0.0.1")\n' > CMakeLists.txt
    cp "$SCRIPT" installer/ && chmod +x installer/publish-release.sh
    # The name comes from build-installer.sh's NAME=, as in every project.
    printf '#!/bin/bash\nNAME="Plug"\n' > installer/build-installer.sh
    mkdir -p .github/workflows
    printf 'name: ${{ x }}-windows-vst3\nname: ${{ x }}-windows-installer\n' > .github/workflows/build.yml
    printf 'notes\n\nSHA-256: <paste from: shasum -a 256 x>\n' \
        > installer/release-notes-1.0.0.1.md
    : > installer/Plug-1.0.0.1.pkg
    git init -q . && git config user.email t@t && git config user.name T
    git add -A && git commit -qm "build commit"
    # origin is a LOCAL bare repository, so the remote-tag check runs for
    # real without the network.
    rm -rf "$TMP/origin.git"; git init -q --bare "$TMP/origin.git"
    git remote add origin "$TMP/origin.git"
    git push -q origin HEAD
    { echo "commit=$(git rev-parse HEAD)"; echo "version=1.0.0.1"; echo "dirty=no"; } \
        > installer/.built-from
    cd - >/dev/null || exit 2
}

# macOS sed wants `-i ''`, GNU sed wants `-i` alone, and each takes the
# other's spelling as a different command. This is neither.
sedi () {   # sedi <sed-expression> <file>
    sed "$1" "$2" > "$2.sedi" && cat "$2.sedi" > "$2" && rm -f "$2.sedi"
}

pass=0; fail=0
case_ () {   # case_ <want-exit> <label> [VAR=value | --arg ...]
    local want="$1" label="$2"; shift 2
    local envs=() args=()
    for a in "$@"; do case "$a" in *=*) envs+=("$a") ;; *) args+=("$a") ;; esac; done
    setup >/dev/null 2>&1
    [ -n "${PREP:-}" ] && eval "$PREP"
    # ${a[@]+...}: bash 3.2, macOS's, calls an empty array unbound under set -u.
    local dry="--dry-run"; [ "${NODRY:-0}" = 1 ] && dry=""
    ( cd "$TMP/proj" && env WIN_POLL=0 ${envs[@]+"${envs[@]}"} ./installer/publish-release.sh $dry ${args[@]+"${args[@]}"} ) \
        > "$TMP/out" 2>&1
    local got=$?
    if [ "$got" = "$want" ] && { [ -z "${EXPECT:-}" ] || grep -q -- "$EXPECT" "$TMP/out"; } \
       && { [ -z "${POST:-}" ] || ( eval "$POST" ) >/dev/null 2>&1; }; then
        printf '  ok    %s\n' "$label"; pass=$((pass+1))
    else
        printf '  FAIL  %s (wanted exit %s, got %s%s%s)\n' "$label" "$want" "$got" "${EXPECT:+, looking for: $EXPECT}" "${POST:+, then: $POST}"
        grep -m2 . "$TMP/out" | sed 's/^/        /'
        fail=$((fail+1))
    fi
    unset PREP EXPECT POST NODRY
}

echo "PUBLISH GUARDS - the refusals that stand between a bad build and a tag"
case_ 0 "a good package publishes (dry run)"
case_ 1 "refuses when not run on macOS"                        FAKE_UNAME=Linux
EXPECT="NOT stapled"
case_ 1 "refuses a package that is NOT stapled"                FAKE_STAPLED=0
EXPECT="did not accept"
case_ 1 "refuses a package Gatekeeper rejects"                 FAKE_GATEKEEPER=0

EXPECT=".built-from is missing"
PREP='rm -f "$TMP/proj/installer/.built-from"'
case_ 1 "refuses when .built-from is missing"

EXPECT="DIRTY tree"
PREP='sedi s/dirty=no/dirty=yes/ "$TMP/proj/installer/.built-from"'
case_ 1 "refuses a package built from a DIRTY tree"

EXPECT="provenance"
PREP='sedi s/version=1.0.0.1/version=0.9.0.0/ "$TMP/proj/installer/.built-from"'
case_ 1 "refuses when .built-from names a different version"

EXPECT="not in this repository"
PREP='sedi "s/^commit=.*/commit=0000000000000000000000000000000000000000/" "$TMP/proj/installer/.built-from"'
case_ 1 "refuses when the build commit is not in the repo"

EXPECT="not this package"
PREP='printf "notes\n\nSHA-256: 1111111111111111111111111111111111111111111111111111111111111111\n" > "$TMP/proj/installer/release-notes-1.0.0.1.md"'
case_ 1 "refuses notes carrying a DIFFERENT checksum"

EXPECT="no package at"
PREP='rm -f "$TMP/proj/installer/Plug-1.0.0.1.pkg"'
case_ 1 "refuses when there is no package"

EXPECT="not authenticated"
case_ 1 "refuses when gh is not authenticated - before any push" FAKE_GH_AUTH_FAIL=1

EXPECT="besides the notes"
PREP='echo change >> "$TMP/proj/CMakeLists.txt"'
case_ 1 "refuses another uncommitted change besides the notes"

PREP='echo change >> "$TMP/proj/installer/release-notes-1.0.0.1.md"'
case_ 0 "an uncommitted change to the notes themselves is fine"

EXPECT="not an ancestor"
PREP='cd "$TMP/proj" && git checkout -q -b other HEAD~0 && git commit -q --allow-empty -m side && sedi "s/^commit=.*/commit=$(git rev-parse HEAD)/" installer/.built-from && git checkout -q -'
case_ 1 "refuses a build commit that is not on this branch"

EXPECT="already on GitHub"
PREP='cd "$TMP/proj" && git commit -q --allow-empty -m other && git tag -a v1.0.0.1 -m x && git push -q origin v1.0.0.1 && git tag -d v1.0.0.1 >/dev/null && git reset -q --hard HEAD~1'
case_ 1 "refuses when GitHub already has the tag at ANOTHER commit"

PREP='cd "$TMP/proj" && git tag -a v1.0.0.1 -m x "$(sed -n s/^commit=//p installer/.built-from)" && git push -q origin v1.0.0.1 && git tag -d v1.0.0.1 >/dev/null'
EXPECT="would push"
case_ 0 "carries on when GitHub has the tag at the build commit (a re-run)"

EXPECT="could not reach origin"
PREP='cd "$TMP/proj" && git remote set-url origin "$TMP/nowhere.git"'
case_ 1 "refuses when origin cannot be reached to check the tag"

PREP='cd "$TMP/proj" && git remote add up "$TMP/origin.git" && git remote set-url origin "$TMP/nowhere.git"'
EXPECT="would push"
case_ 0 "--remote pushes to, and checks tags on, the remote it is given" --remote up

echo
echo "WINDOWS - the Actions build of the same sources, attached to the same release"
NO_TAG='! git --git-dir="$TMP/origin.git" rev-parse -q --verify refs/tags/v1.0.0.1'
HAS_TAG='[ "$(git --git-dir="$TMP/origin.git" rev-list -n1 v1.0.0.1)" = "$(sed -n s/^commit=//p "$TMP/proj/installer/.built-from")" ]'

NODRY=1 POST="$HAS_TAG"
EXPECT="gh release create v1.0.0.1 .*Plug-1.0.0.1.pkg .*Plug-1.0.0.1-windows-vst3.zip .*Plug-1.0.0.1-windows-setup.exe"
case_ 0 "publishes the .pkg, the Windows zip and the installer; tags the build commit"

NODRY=1 EXPECT="Plug-1.0.0.1-windows-setup.exe  SHA-256: [0-9a-f]"
case_ 0 "the release text carries the Windows checksums"

NODRY=1 EXPECT=" Plug.vst3/Contents/x86_64-win/Plug.vst3"
case_ 0 "the zip holds the whole bundle folder, DLL inside"

NODRY=1 POST="$NO_TAG" EXPECT="Windows build failed"
case_ 1 "a failed Windows build: refused, and NO tag is pushed"            FAKE_RUN_FAIL=1

NODRY=1 POST="$NO_TAG" EXPECT="no Actions run"
case_ 1 "no Windows run appears: refused, and NO tag is pushed"           FAKE_RUN_ID= WIN_RUN_APPEAR_TIMEOUT=0

NODRY=1 POST="$NO_TAG" EXPECT="has no Plug-1.0.0.1-windows-setup.exe"
case_ 1 "a Windows installer of another version: refused, NO tag"         FAKE_SETUP_VERSION=1.0.0.0

NODRY=1 POST="$NO_TAG" EXPECT="x86_64-win"
case_ 1 "a Windows plug-in without its DLL: refused, NO tag"              FAKE_NO_DLL=1

EXPECT="change more than the notes"
PREP='cd "$TMP/proj" && echo x >> CMakeLists.txt && git commit -qam "a later change"'
case_ 1 "refuses when a commit after the build changes more than the notes"

PREP='cd "$TMP/proj" && echo x >> installer/release-notes-1.0.0.1.md && git commit -qam "notes only"'
EXPECT="would wait for the Windows build"
case_ 0 "a later commit to the notes alone is fine"

EXPECT="no workflow at"
PREP='cd "$TMP/proj" && git rm -q -r .github && git commit -qm "no CI" && sedi "s/^commit=.*/commit=$(git rev-parse HEAD)/" installer/.built-from'
case_ 1 "refuses when there is no workflow to build Windows"

echo
echo "--------------------"
echo "$((pass+fail)) cases, $fail failures"
[ "$fail" = 0 ]
