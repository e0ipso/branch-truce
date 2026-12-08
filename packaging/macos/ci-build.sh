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
#    /usr/bin/git, the Git that every Mac has.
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
test_git=/usr/bin/git

usage() { echo "usage: $0 --craft-root <dir> --build-dir <dir> [--version <semver>]"; }
fail() { echo "FAIL: $*" >&2; exit 1; }
step() { printf '\n::group::%s\n' "$*"; }
end() { printf '::endgroup::\n'; }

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
    local git_dir=$build/test-git
    mkdir -p -- "$git_dir" || fail "cannot create $git_dir"
    ln -sfn -- "$test_git" "$git_dir/git" || fail "cannot link $git_dir/git to $test_git"
    "$git_dir/git" --version || fail "$test_git does not run"
    PATH="$git_dir:$PATH" ctest --test-dir "$build" --output-on-failure || fail "ctest failed"
    end
}

if [ "${BASH_SOURCE[0]}" = "$0" ]; then
    main "$@"
fi
