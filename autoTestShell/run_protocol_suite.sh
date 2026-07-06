#!/usr/bin/env bash

set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${PROJECT_DIR}/build"
LOG_DIR=""
LOG_FILE=""

GROUP="all"
INTERSECTION=32
MM_LIST_RAW="8,12,16"
D_LIST_RAW="2"
DELTA_LIST_RAW="256"
P_LIST_RAW="2"
declare -a REQUESTED_PROTOCOLS=()

ALL_PROTOCOLS=(
  li_apart_opprf_ecs_sspeqt_ps
  li_apart_opprf_ecs_ps_peqt
  li_apart_opprf_and
  li_apart_soprf_ecss
  li_apart_soprf_and
  lp_apart_opprf_ecips_ssifmat_ps
  lp_apart_opprf_ecips_ps_ifmat
  lp_apart_soprf_ecips
  li_sep_opprf_ecs_sspeqt_ps
  li_sep_opprf_ecs_ps_peqt
  li_sep_opprf_and
  li_sep_soprf_ecss
  li_sep_soprf_and
  lp_sep_opprf_ecips_ssifmat_ps
  lp_sep_opprf_ecips_ps_ifmat
  lp_sep_soprf_ecips
)

LI_APART_PROTOCOLS=(
  li_apart_opprf_ecs_sspeqt_ps
  li_apart_opprf_ecs_ps_peqt
  li_apart_opprf_and
  li_apart_soprf_ecss
  li_apart_soprf_and
)

LI_SEP_PROTOCOLS=(
  li_sep_opprf_ecs_sspeqt_ps
  li_sep_opprf_ecs_ps_peqt
  li_sep_opprf_and
  li_sep_soprf_ecss
  li_sep_soprf_and
)

LP_APART_PROTOCOLS=(
  lp_apart_opprf_ecips_ssifmat_ps
  lp_apart_opprf_ecips_ps_ifmat
  lp_apart_soprf_ecips
)

LP_SEP_PROTOCOLS=(
  lp_sep_opprf_ecips_ssifmat_ps
  lp_sep_opprf_ecips_ps_ifmat
  lp_sep_soprf_ecips
)

LI_PROTOCOLS=(
  "${LI_APART_PROTOCOLS[@]}"
  "${LI_SEP_PROTOCOLS[@]}"
)

LP_PROTOCOLS=(
  "${LP_APART_PROTOCOLS[@]}"
  "${LP_SEP_PROTOCOLS[@]}"
)

APART_PROTOCOLS=(
  "${LI_APART_PROTOCOLS[@]}"
  "${LP_APART_PROTOCOLS[@]}"
)

SEP_PROTOCOLS=(
  "${LI_SEP_PROTOCOLS[@]}"
  "${LP_SEP_PROTOCOLS[@]}"
)

BACKGROUND_PID=""

usage() {
  cat <<'EOF'
Usage:
  run_protocol_suite.sh [options]

Options:
  --list                   List protocol groups and executables
  --group NAME             One of: all, li-apart, li-sep, lp-apart, lp-sep, li, lp, apart, sep
  --protocol NAME          Run a specific executable; may be repeated
  --build-dir PATH         Build directory, default: ../build
  --log-dir PATH           Directory for the combined log file, default: <build-dir>/logs
  --log-file PATH          Combined log file path, default: <log-dir>/protocol_suite.<time>.log
  --mm-list LIST           mm list, comma or space separated, default: 8,12,16
  --mm VALUE               Single mm value
  --d-list LIST            dimension list, comma or space separated, default: 2
  --d VALUE                Single dimension value
  --delta-list LIST        delta list, comma or space separated, default: 256
  --delta VALUE            Single delta value
  --s VALUE                Intersection size, default: 32
  --p-list LIST            p list for Lp protocols, comma or space separated, default: 2
  --p VALUE                Single p value for Lp protocols
  -h, --help               Show this help
EOF
}

print_list() {
  cat <<'EOF'
Groups:
  all
  li-apart
  li-sep
  lp-apart
  lp-sep
  li
  lp
  apart
  sep

Executables:
  li_apart_opprf_ecs_sspeqt_ps
  li_apart_opprf_ecs_ps_peqt
  li_apart_opprf_and
  li_apart_soprf_ecss
  li_apart_soprf_and
  lp_apart_opprf_ecips_ssifmat_ps
  lp_apart_opprf_ecips_ps_ifmat
  lp_apart_soprf_ecips
  li_sep_opprf_ecs_sspeqt_ps
  li_sep_opprf_ecs_ps_peqt
  li_sep_opprf_and
  li_sep_soprf_ecss
  li_sep_soprf_and
  lp_sep_opprf_ecips_ssifmat_ps
  lp_sep_opprf_ecips_ps_ifmat
  lp_sep_soprf_ecips
EOF
}

cleanup() {
  if [[ -n "${BACKGROUND_PID}" ]]; then
    kill "${BACKGROUND_PID}" >/dev/null 2>&1 || true
  fi
}

require_arg() {
  local flag="$1"
  local count="$2"
  [[ "${count}" -ge 2 ]] || {
    echo "Missing value for ${flag}" >&2
    exit 1
  }
}

normalize_path() {
  local path="$1"

  if [[ "${path}" = /* ]]; then
    printf '%s\n' "${path}"
    return 0
  fi

  printf '%s/%s\n' "${PWD}" "${path}"
}

is_linux_x86_64() {
  [[ "$(uname -s)" == "Linux" ]] || return 1
  case "$(uname -m)" in
    x86_64|amd64) return 0 ;;
    *) return 1 ;;
  esac
}

contains_protocol() {
  local needle="$1"
  shift
  local item
  for item in "$@"; do
    [[ "${item}" == "${needle}" ]] && return 0
  done
  return 1
}

resolve_group_protocols() {
  case "${GROUP}" in
    all) printf '%s\n' "${ALL_PROTOCOLS[@]}" ;;
    li-apart) printf '%s\n' "${LI_APART_PROTOCOLS[@]}" ;;
    li-sep) printf '%s\n' "${LI_SEP_PROTOCOLS[@]}" ;;
    lp-apart) printf '%s\n' "${LP_APART_PROTOCOLS[@]}" ;;
    lp-sep) printf '%s\n' "${LP_SEP_PROTOCOLS[@]}" ;;
    li) printf '%s\n' "${LI_PROTOCOLS[@]}" ;;
    lp) printf '%s\n' "${LP_PROTOCOLS[@]}" ;;
    apart) printf '%s\n' "${APART_PROTOCOLS[@]}" ;;
    sep) printf '%s\n' "${SEP_PROTOCOLS[@]}" ;;
    *)
      echo "Unknown group: ${GROUP}" >&2
      exit 1
      ;;
  esac
}

is_lp_protocol() {
  [[ "$1" == lp_* ]]
}

validate_protocol_name() {
  local protocol="$1"
  contains_protocol "${protocol}" "${ALL_PROTOCOLS[@]}"
}

parse_list() {
  local raw="$1"
  local -n out_ref="$2"
  raw="${raw//,/ }"
  read -r -a out_ref <<< "${raw}"
}

build_cmd() {
  local protocol="$1"
  local role="$2"
  local mm="$3"
  local dimension="$4"
  local delta="$5"
  local p_norm="$6"
  local -n out_ref="$7"

  out_ref=("./${protocol}" "-r" "${role}" "-mm" "${mm}" "-s" "${INTERSECTION}" "-d" "${dimension}" "-delta" "${delta}")
  if is_lp_protocol "${protocol}"; then
    out_ref+=("-p" "${p_norm}")
  fi
}

log_line() {
  printf '%s\n' "$*" | tee -a "${LOG_FILE}"
}

trap cleanup EXIT INT TERM

while [[ $# -gt 0 ]]; do
  case "$1" in
    --list)
      print_list
      exit 0
      ;;
    --group)
      require_arg "$1" "$#"
      GROUP="$2"
      shift 2
      ;;
    --protocol)
      require_arg "$1" "$#"
      REQUESTED_PROTOCOLS+=("$2")
      shift 2
      ;;
    --build-dir)
      require_arg "$1" "$#"
      BUILD_DIR="$2"
      shift 2
      ;;
    --log-dir)
      require_arg "$1" "$#"
      LOG_DIR="$2"
      shift 2
      ;;
    --log-file)
      require_arg "$1" "$#"
      LOG_FILE="$2"
      shift 2
      ;;
    --mm-list)
      require_arg "$1" "$#"
      MM_LIST_RAW="$2"
      shift 2
      ;;
    --mm)
      require_arg "$1" "$#"
      MM_LIST_RAW="$2"
      shift 2
      ;;
    --d-list)
      require_arg "$1" "$#"
      D_LIST_RAW="$2"
      shift 2
      ;;
    --d)
      require_arg "$1" "$#"
      D_LIST_RAW="$2"
      shift 2
      ;;
    --delta-list)
      require_arg "$1" "$#"
      DELTA_LIST_RAW="$2"
      shift 2
      ;;
    --delta)
      require_arg "$1" "$#"
      DELTA_LIST_RAW="$2"
      shift 2
      ;;
    --s)
      require_arg "$1" "$#"
      INTERSECTION="$2"
      shift 2
      ;;
    --p-list)
      require_arg "$1" "$#"
      P_LIST_RAW="$2"
      shift 2
      ;;
    --p)
      require_arg "$1" "$#"
      P_LIST_RAW="$2"
      shift 2
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      echo "Unknown argument: $1" >&2
      usage >&2
      exit 1
      ;;
  esac
done

if [[ -z "${LOG_DIR}" ]]; then
  LOG_DIR="${BUILD_DIR}/logs"
fi

BUILD_DIR="$(normalize_path "${BUILD_DIR}")"
LOG_DIR="$(normalize_path "${LOG_DIR}")"

[[ -d "${BUILD_DIR}" ]] || {
  echo "Build directory not found: ${BUILD_DIR}" >&2
  exit 1
}

is_linux_x86_64 || {
  echo "This script only supports Intel x86_64 Linux hosts." >&2
  exit 1
}

mkdir -p "${LOG_DIR}"

if [[ -n "${LOG_FILE}" ]]; then
  LOG_FILE="$(normalize_path "${LOG_FILE}")"
else
  LOG_FILE="${LOG_DIR}/protocol_suite.$(date +%Y%m%d_%H%M%S).log"
fi

mkdir -p "$(dirname "${LOG_FILE}")"
: > "${LOG_FILE}"

declare -a MM_LIST=()
declare -a D_LIST=()
declare -a DELTA_LIST=()
declare -a P_LIST=()
declare -a protocols_to_run=()

parse_list "${MM_LIST_RAW}" MM_LIST
parse_list "${D_LIST_RAW}" D_LIST
parse_list "${DELTA_LIST_RAW}" DELTA_LIST
parse_list "${P_LIST_RAW}" P_LIST

if (( ${#REQUESTED_PROTOCOLS[@]} > 0 )); then
  protocols_to_run=("${REQUESTED_PROTOCOLS[@]}")
else
  while IFS= read -r line; do
    protocols_to_run+=("${line}")
  done < <(resolve_group_protocols)
fi

for protocol in "${protocols_to_run[@]}"; do
  validate_protocol_name "${protocol}" || {
    echo "Unknown executable: ${protocol}" >&2
    exit 1
  }
done

start_time="$(date)"
log_line "Test Start Time: ${start_time}"
log_line "Build directory : ${BUILD_DIR}"
log_line "Log file        : ${LOG_FILE}"
log_line "Protocols       : ${protocols_to_run[*]}"
log_line "mm list         : ${MM_LIST[*]}"
log_line "d list          : ${D_LIST[*]}"
log_line "delta list      : ${DELTA_LIST[*]}"
log_line "p list          : ${P_LIST[*]}"
log_line "intersection    : ${INTERSECTION}"
log_line "===================================================="

declare -i total_runs=0
declare -i failed_runs=0

for protocol in "${protocols_to_run[@]}"; do
  [[ -x "${BUILD_DIR}/${protocol}" ]] || {
    log_line "[FAIL] Missing executable: ${BUILD_DIR}/${protocol}"
    failed_runs+=1
    continue
  }

  current_p_list=("")
  if is_lp_protocol "${protocol}"; then
    current_p_list=("${P_LIST[@]}")
  fi

  for mm in "${MM_LIST[@]}"; do
    for dimension in "${D_LIST[@]}"; do
      for delta in "${DELTA_LIST[@]}"; do
        for p_norm in "${current_p_list[@]}"; do
          total_runs+=1

          sender_cmd=()
          receiver_cmd=()
          build_cmd "${protocol}" 0 "${mm}" "${dimension}" "${delta}" "${p_norm}" sender_cmd
          build_cmd "${protocol}" 1 "${mm}" "${dimension}" "${delta}" "${p_norm}" receiver_cmd

          label="protocol=${protocol}, mm=${mm}, d=${dimension}, delta=${delta}"
          if is_lp_protocol "${protocol}"; then
            label+=", p=${p_norm}"
          fi

          log_line "Running test with: ${label}"

          (
            cd "${BUILD_DIR}" || exit 1
            "${sender_cmd[@]}" >/dev/null 2>>"${LOG_FILE}"
          ) &
          BACKGROUND_PID=$!

          sleep 1

          receiver_status=0
          sender_status=0

          (
            cd "${BUILD_DIR}" || exit 1
            "${receiver_cmd[@]}" >>"${LOG_FILE}" 2>&1
          ) || receiver_status=$?

          wait "${BACKGROUND_PID}" || sender_status=$?
          BACKGROUND_PID=""

          if (( sender_status == 0 && receiver_status == 0 )); then
            log_line "Finished test with: ${label}"
          else
            log_line "[FAIL] ${label}"
            log_line "[FAIL] sender_status=${sender_status}, receiver_status=${receiver_status}"
            failed_runs+=1
          fi
          log_line "----------------------------------------------------"
        done
      done
    done
  done
done

end_time="$(date)"
log_line "Finished: total=${total_runs}, failed=${failed_runs}"
log_line "Test End Time: ${end_time}"
log_line "===================================================="

if (( failed_runs > 0 )); then
  exit 1
fi
