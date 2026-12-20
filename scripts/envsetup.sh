#!/bin/bash
# Short commands around the CMake presets. Works for MLE itself and for a game that has MLE in external/MLE:
#
#   source scripts/envsetup.sh                  in MLE
#   source external/MLE/scripts/envsetup.sh     in a game
#
# A game needs a CMakePresets.json with: { "version": 6, "include": ["external/MLE/CMakePresets.json"] }

if [[ -n "${BASH_SOURCE[0]:-}" && "${BASH_SOURCE[0]}" == "${0}" ]]; then
  echo "This script is meant to be sourced: source scripts/envsetup.sh"
  exit 1
fi

if [[ ! -f "${PWD}/CMakePresets.json" ]]; then
  echo "Error: no CMakePresets.json here. Source this script from the project folder. What a game needs is written at its top."
  return 1
fi

_MLE_ROOT="${PWD}"

# The program to use without -n and MLE_TARGET. A game has no Showcase, so there you have to say which one.
_MLE_DEFAULT_TARGET=""
[[ -d "${_MLE_ROOT}/samples/Showcase" ]] && _MLE_DEFAULT_TARGET="Showcase"

# Reads "-t <preset>", "-n <target>" and "-- <args>". The caller declares preset, target and args as local.
function _mle_parse() {
  preset="debug"
  target="${MLE_TARGET:-${_MLE_DEFAULT_TARGET}}"
  args=()
  while [[ $# -gt 0 ]]; do
    if [[ "$1" == "--" ]]; then
      shift
      args=("$@")
      return 0
    fi
    if [[ "$1" != "-t" && "$1" != "-n" ]] || [[ -z "${2:-}" ]]; then
      echo "Unknown argument, or a value is missing: $1. See mle_help."
      return 1
    fi
    if [[ "$1" == "-t" ]]; then
      # Accepts the CMake names too: Debug, Release.
      preset="$(printf '%s' "$2" | tr '[:upper:]' '[:lower:]')"
    else
      target="$2"
    fi
    shift 2
  done
}

function _mle_binary_dir() {
  local file
  [[ -n "${target}" ]] || {
    echo "Which program? Say it with -n <target>, or set MLE_TARGET." >&2
    return 1
  }
  file="$(find "${_MLE_ROOT}/build/${preset}" -type f -name "${target}" -perm -u+x -not -path "*/_deps/*" -print -quit 2>/dev/null)"
  [[ -n "${file}" ]] || {
    echo "No executable '${target}' in build/${preset}. Build it first." >&2
    return 1
  }
  dirname "${file}"
}

function mle_setup() {
  git -C "${_MLE_ROOT}" submodule update --init --recursive
}

function mle_config() {
  local preset target args
  _mle_parse "$@" || return
  (cd "${_MLE_ROOT}" && cmake --preset "${preset}" "${args[@]}") || return
  ln -sfn "build/${preset}/compile_commands.json" "${_MLE_ROOT}/compile_commands.json"
}

function mle_build() {
  local preset target args
  _mle_parse "$@" || return
  if [[ ! -f "${_MLE_ROOT}/build/${preset}/build.ninja" ]]; then
    mle_config -t "${preset}" || return
  fi
  (cd "${_MLE_ROOT}" && cmake --build --preset "${preset}" "${args[@]}")
}

# Runs an executable and returns its exit code. Settings, saves and logs go to build/<preset>/user, not to your own folder.
function mle_run() {
  local preset target args dir user code
  _mle_parse "$@" || return
  dir="$(_mle_binary_dir)" || return
  user="${MLE_USER_DIR:-${_MLE_ROOT}/build/${preset}/user}"
  MLE_USER_DIR="${user}" "${dir}/${target}" "${args[@]}"
  code=$?
  ln -sfn "${user}/logs/latest.log" "${_MLE_ROOT}/latest.log"
  return ${code}
}

# Builds, then runs every test. Arguments after -- go to ctest, for example: mle_test -- -R Unit
function mle_test() {
  local preset target args
  _mle_parse "$@" || return
  mle_build -t "${preset}" || return
  local runner=()
  # The engine tests open a window. Without a display they run in a virtual one.
  if [[ -z "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]] && command -v xvfb-run >/dev/null; then
    runner=(xvfb-run -a -s "-screen 0 1280x1024x24 -noreset")  # Without the last option it is gone for a moment when the engine restarts.
  fi
  (cd "${_MLE_ROOT}" && "${runner[@]}" ctest --preset "${preset}" "${args[@]}")
}

function mle_ber() {
  local preset target args
  _mle_parse "$@" || return
  mle_build -t "${preset}" && mle_run "$@"
}

function mle_clean() {
  rm -rf "${_MLE_ROOT}/build"
  rm -f "${_MLE_ROOT}/compile_commands.json" "${_MLE_ROOT}/latest.log"
}

function mle_nvim_dap() {
  local preset target args dir
  _mle_parse "$@" || return
  dir="$(_mle_binary_dir)" || return
  export NVIM_DAP_CWD="${dir}"
  export NVIM_DAP_PROGRAM="${dir}/${target}"
  echo "NVIM_DAP_CWD=${NVIM_DAP_CWD}"
  echo "NVIM_DAP_PROGRAM=${NVIM_DAP_PROGRAM}"
}

function mle_gen_docs() {
  local engine="${_MLE_ROOT}"
  [[ -d "${engine}/external/MLE" ]] && engine+="/external/MLE"
  (cd "${engine}" && doxygen docs/Doxyfile.in && cp --parents res/mle/textures/mle.png docs/media/gameplay.png docs/compiled/html) &&
    echo "Docs are in ${engine}/docs/compiled"
}

function mle_help() {
  cat <<'HELP'
MLE commands
  mle_setup                                  fetch the submodules
  mle_config [-t preset] [-- cmake args]     configure build/<preset>
  mle_build  [-t preset] [-- cmake args]     build, configures first if needed
  mle_run    [-n target] [-t preset] [-- args]
  mle_ber    [-n target] [-t preset] [-- args]   build and run
  mle_test   [-t preset] [-- ctest args]     build and run all tests
  mle_nvim_dap [-n target] [-t preset]
  mle_clean                                  delete build/
  mle_gen_docs                               Doxygen pages in docs/compiled

Presets: debug (default), dev (fast, asserts on), release, asan, tsan
Default target: $MLE_TARGET, or Showcase in MLE itself
HELP
}

mle_help
