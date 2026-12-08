#!/usr/bin/env bash
# Builds Branch Truce for macOS with the Qt and KDE Frameworks of a KDE Craft root, and runs its
# tests. The macos CI job runs it after packaging/macos/craft.sh.
#
#   ci-build.sh --craft-root <dir> --build-dir <dir> [--version <semver>]
#
#   --craft-root  The Craft root that craft.sh set up: <root>/macos-clang-arm64.
#   --build-dir   The build directory. The app bundle is "<build-dir>/src/app/Branch Truce.app".
#   --version     The release version, which CMake gets as BRANCH_TRUCE_VERSION. Without it, CMake
#                 reads the version from package.json (cmake/BranchTruceVersion.cmake).
#
# 1. It refuses to run as root, since the permission tests cannot fail for root.
# 2. It loads the Craft environment (craft/craftenv.sh in the Craft root). That puts the Craft tools
#    first on PATH and sets the Qt plugin and QML import paths that the tests use.
# 3. It configures a Release build with the tests for the macOS deployment target of the Craft
#    libraries. The configure step gets the Breeze icon theme with packaging/macos/breeze-icons.sh.
# 4. It builds with make -k, so the log lists every compile error, and runs every ctest test. The
#    Unix Makefiles generator is set, since -k is a make option.
# 5. The tests run the first git on PATH. craftenv.sh puts Craft's dev-utils/bin/git shim first,
#    which no user runs, so ctest gets a directory first on PATH that holds only a link to Apple's
#    Git. /usr/bin/git, the Git that every Mac has, is a shim that runs xcrun on every call, so the
#    link names the Command Line Tools git it runs, when that git is there and the adapter trusts
#    it. xcrun --find git is not used: on the runners it names the git in Xcode.app, and admin
#    users can write /Applications, so the adapter refuses that one. The app under test still
#    finds /usr/bin/git, because the fixtures set PATH to /usr/bin:/bin.
# 6. Each Git call is 10 to 40 times slower on macOS than on Linux, so ctest runs with
#    BRANCH_TRUCE_TEST_SLOWNESS, which scales the fixture waits in tests/fixtures/EventLoop.h.
#
# BRANCH_TRUCE_CI_JOBS sets the build parallelism (default: the number of processors). ctest reads
# CTEST_PARALLEL_LEVEL.
#
# Sourcing the script defines its functions and runs nothing.
#
# Exit status: 0 the build and the tests pass, 1 a step failed, 2 usage error.
set -euo pipefail

here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repo=$(cd -- "$here/../.." && pwd)
# Craft's default MacDeploymentTarget at the revision in CraftSettings.ini (bin/CraftCompiler.py).
# The Craft libraries are built for it, so the app cannot run on an older macOS anyway.
deployment_target=13.3
apple_git=/usr/bin/git
tools_git=/Library/Developer/CommandLineTools/usr/bin/git
# The fixture waits last this many times longer than on Linux.
test_slowness=8

usage() { echo "usage: $0 --craft-root <dir> --build-dir <dir> [--version <semver>]"; }
fail() { echo "FAIL: $*" >&2; exit 1; }
step() { printf '\n::group::%s\n' "$*"; }
end() { printf '::endgroup::\n'; }

# adapter_trusts FILE: whether GitAdapter (src/git/GitAdapterProcess.cpp, secureExecutable and
# trustedDirectory) runs FILE: it and each directory above it belong to root or this user, and
# none of them is writable by group or others, except a root-owned directory with the sticky bit
# or a root-owned directory that only the admin group may also write.
adapter_trusts() {
    local path owner group mode
    if [ ! -f "$1" ] || [ ! -x "$1" ] || [ -L "$1" ]; then return 1; fi
    path=$(cd -P -- "$(dirname -- "$1")" && pwd -P)/$(basename -- "$1") || return 1
    while :; do
        owner=$(stat -f '%u' -- "$path") && group=$(stat -f '%Sg' -- "$path") \
            && mode=$(stat -f '%Mp%Lp' -- "$path") || return 1
        [[ $owner =~ ^[0-9]+$ && $mode =~ ^[0-7]{3,4}$ ]] || return 1
        if [ "$owner" -ne 0 ] && [ "$owner" -ne "$(id -u)" ]; then return 1; fi
        if (((8#$mode & 8#022) != 0)); then
            if [ ! -d "$path" ] || [ "$owner" -ne 0 ]; then return 1; fi
            if (((8#$mode & 8#1000) == 0)) && { [ "$group" != admin ] || (((8#$mode & 8#002) != 0)); }; then
                return 1
            fi
        fi
        if [ "$path" = / ]; then return 0; fi
        path=$(dirname -- "$path")
    done
}

# report_mergetool_git GIT: prints the git that the app's launcher finds when GIT runs
# `git mergetool` with PATH=/usr/bin:/bin, as the mergetool tests do. Git puts its exec-path
# first on PATH, and the launcher looks git up there. Prints whether the adapter trusts it and
# the owner and mode of the file and of each directory above it.
report_mergetool_git() {
    local exec_path found path
    exec_path=$("$1" --exec-path) || { echo "$1 --exec-path failed"; return 0; }
    found=$(PATH="$exec_path:/usr/bin:/bin" command -v git) || { echo "no git on $exec_path:/usr/bin:/bin"; return 0; }
    path=$(cd -P -- "$(dirname -- "$found")" && pwd -P)/$(basename -- "$found")
    if [ -L "$found" ]; then path=$(readlink -f -- "$found"); fi
    echo "Under git mergetool the launcher finds $found ($path), exec-path $exec_path."
    if adapter_trusts "$path"; then echo "The adapter trusts it."; else echo "The adapter refuses it."; fi
    while :; do
        stat -f '%Sp %Su:%Sg %N' -- "$path"
        if [ "$path" = / ]; then break; fi
        path=$(dirname -- "$path")
    done
}

# load_craft_env CRAFT_ROOT: exports the Craft environment into this shell. craftenv.sh reads
# variables that may be unset and changes to the Craft root, so both are undone here.
load_craft_env() {
    local env_script=$1/craft/craftenv.sh
    [ -f "$env_script" ] || fail "$env_script does not exist; set up the Craft root with packaging/macos/craft.sh"
    set +u
    # shellcheck source=/dev/null
    source "$env_script" >/dev/null || { set -u; fail "cannot load $env_script"; }
    set -u
    cd -- "$repo"
}

# check_deployment_target: fails when the Craft environment sets another deployment target.
check_deployment_target() {
    local craft_target=${MACOSX_DEPLOYMENT_TARGET-}
    if [ -n "$craft_target" ] && [ "$craft_target" != "$deployment_target" ]; then
        fail "Craft builds for macOS $craft_target, but ci-build.sh sets $deployment_target; change deployment_target"
    fi
}

main() {
    local craft='' version='' build=''
    while [ $# -gt 0 ]; do
        case "$1" in
            --craft-root|--version|--build-dir)
                if [ $# -lt 2 ] || [ -z "$2" ]; then usage >&2; exit 2; fi
                case "$1" in
                    --craft-root) craft=$2 ;; --version) version=$2 ;; --build-dir) build=$2 ;;
                esac
                shift 2 ;;
            -h|--help) usage; exit 0 ;;
            *) usage >&2; exit 2 ;;
        esac
    done
    if [ -z "$craft" ] || [ -z "$build" ] || [ ! -d "$craft" ]; then
        usage >&2; exit 2
    fi
    [ "$(id -u)" -ne 0 ] || fail "run as a user other than root: the permission tests cannot fail for root"
    craft=$(cd -- "$craft" && pwd)
    mkdir -p -- "$build"
    build=$(cd -- "$build" && pwd)
    local jobs=${BRANCH_TRUCE_CI_JOBS:-$(sysctl -n hw.ncpu)}
    local version_args=()
    [ -z "$version" ] || version_args=("-DBRANCH_TRUCE_VERSION=$version")

    step 'Load the Craft environment'
    load_craft_env "$craft"
    check_deployment_target
    end

    step 'Configure'
    cmake -S "$repo" -B "$build" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DCMAKE_PREFIX_PATH="$craft" \
        -DCMAKE_OSX_DEPLOYMENT_TARGET="$deployment_target" ${version_args[@]+"${version_args[@]}"} \
        || fail "cannot configure $build"
    end

    step 'Build'
    cmake --build "$build" --parallel "$jobs" -- -k || fail "the build failed; the log above lists every error"
    end

    step 'Test'
    local git_dir=$build/test-git test_git=$apple_git
    if adapter_trusts "$tools_git"; then test_git=$tools_git; fi
    mkdir -p -- "$git_dir" || fail "cannot create $git_dir"
    ln -sfn -- "$test_git" "$git_dir/git" || fail "cannot link $git_dir/git to $test_git"
    echo "The tests run $test_git:"
    "$git_dir/git" --version || fail "$test_git does not run"
    report_mergetool_git "$test_git"
    PATH="$git_dir:$PATH" BRANCH_TRUCE_TEST_SLOWNESS=$test_slowness ctest --test-dir "$build" --output-on-failure \
        || fail "ctest failed"
    end
}

if [ "${BASH_SOURCE[0]}" = "$0" ]; then
    main "$@"
fi
