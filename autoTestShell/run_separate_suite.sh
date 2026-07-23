#!/usr/bin/env bash

set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${PROJECT_DIR}/build"
LOG_DIR=""
LOG_FILE=""
SUMMARY_FILE=""
REPORT_FILE=""

MM_LIST_RAW="8,12,16"
D_LIST_RAW="2,3,4,6,8,10"
DELTA_LIST_RAW="16,32,64,128,256"
P_LIST_RAW="1,2"
INTERSECTION=32
INPUT_MODE="fuzzy"
PROTO=0
REPS=1
WARMUP=0
NO_CHECK=0
MAKE_PAIR=0

usage() {
  cat <<'EOF'
Usage:
  run_separate_suite.sh [options]

Default sweep:
  mm = 8,12,16
  d = 2,3,4,6,8,10
  delta = 16,32,64,128,256
  p = 1,2 for Lp

Options:
  --build-dir PATH        Build directory, default: ../build
  --log-dir PATH          Log directory, default: <build-dir>/logs
  --log-file PATH         Combined log path
  --summary-file PATH     TSV summary path
  --report-file PATH      Excel-friendly TSV report path
  --mm-list LIST          mm list, comma or space separated
  --nn-list LIST          Alias for --mm-list
  --mm VALUE              Single mm value
  --nn VALUE              Alias for --mm
  --d-list LIST           Dimension list, comma or space separated
  --d VALUE               Single dimension value
  --delta-list LIST       Delta list, comma or space separated
  --delta VALUE           Single delta value
  --p-list LIST           p list for Lp, comma or space separated
  --p VALUE               Single p value
  --s VALUE               Planted intersection size, default: 32
  --input MODE            exact, fuzzy, boundary, mixed; default: fuzzy
  --proto VALUE           Protocol selector passed to li_sep/lp_sep, default: 0
  --reps VALUE            Repeat count passed to executables, default: 1
  --warmup VALUE          Warmup count passed to executables, default: 0
  --nc                    Disable correctness check in executables
  --make-pair             Explicitly use in-process makePair mode
  -h, --help              Show this help
EOF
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
  else
    printf '%s/%s\n' "${PWD}" "${path}"
  fi
}

parse_list() {
  local raw="$1"
  local -n out_ref="$2"
  raw="${raw//,/ }"
  read -r -a out_ref <<< "${raw}"
}

log_line() {
  printf '%s\n' "$*" | tee -a "${LOG_FILE}"
}

append_summary_rows() {
  local executable="$1"
  local metric="$2"
  local mm="$3"
  local dimension="$4"
  local delta="$5"
  local p_norm="$6"
  local cmd_status="$7"
  local output="$8"
  local proto_id="$9"
  local found=0

  while IFS= read -r line; do
    if [[ "${line}" =~ ^(li_sep_[^[:space:]]+|lp_sep_[^[:space:]]+)[[:space:]]+time_ms=([0-9.]+)[[:space:]]+comm_MB=([0-9.]+)[[:space:]]+matches=([0-9]+) ]]; then
      found=1
      local protocol="${BASH_REMATCH[1]}"
      local time_ms="${BASH_REMATCH[2]}"
      local comm_mb="${BASH_REMATCH[3]}"
      local matches="${BASH_REMATCH[4]}"
      local status="FAIL"
      if [[ "${line}" == *"[SUCCESS]"* ]]; then
        status="SUCCESS"
      fi
      printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' \
        "separate" "${metric}" "${executable}" "${protocol}" "${mm}" "${dimension}" "${delta}" "${p_norm}" \
        "${time_ms}" "${comm_mb}" "${matches}" "${status}" >> "${SUMMARY_FILE}"
    fi
  done <<< "${output}"

  if [[ "${found}" -eq 0 || "${cmd_status}" -ne 0 ]]; then
    printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' \
      "separate" "${metric}" "${executable}" "__proto_${proto_id}_command_status_${cmd_status}" "${mm}" "${dimension}" "${delta}" "${p_norm}" \
      "" "" "" "FAIL" >> "${SUMMARY_FILE}"
  fi
}

use_full_prefix() {
  local executable="$1"
  local mm="$2"
  local dimension="$3"
  local delta="$4"
  local p_norm="$5"

  [[ "${executable}" == "lp_sep" &&
     "${mm}" == "16" &&
     "${dimension}" == "10" &&
     "${delta}" == "256" &&
     "${p_norm}" == "2" ]]
}

run_case() {
  local executable="$1"
  local metric="$2"
  local mm="$3"
  local dimension="$4"
  local delta="$5"
  local p_norm="$6"
  local proto_id="$7"

  local cmd=("./${executable}" "-mm" "${mm}" "-s" "${INTERSECTION}" "-d" "${dimension}" "-delta" "${delta}" "-proto" "${proto_id}" "-input" "${INPUT_MODE}" "-reps" "${REPS}" "-warmup" "${WARMUP}")
  if [[ -n "${p_norm}" ]]; then
    cmd+=("-p" "${p_norm}")
  fi
  if [[ "${NO_CHECK}" -eq 1 ]]; then
    cmd+=("-nc")
  fi

  local output=""
  local status=0

  if use_full_prefix "${executable}" "${mm}" "${dimension}" "${delta}" "${p_norm}"; then
    cmd+=("-prefix" "full")
  fi

  if [[ "${MAKE_PAIR}" -eq 1 ]]; then
    cmd+=("-makePair")
    log_line "Running(makePair): ${cmd[*]}"
    output="$(
      cd "${BUILD_DIR}" || exit 1
      "${cmd[@]}" 2>&1
    )" || status=$?
  else
    local cmd0=("${cmd[@]}" "-r" "0")
    local cmd1=("${cmd[@]}" "-r" "1")
    local tmp0 tmp1
    tmp0="$(mktemp)"
    tmp1="$(mktemp)"

    log_line "Running(two-process): ${cmd0[*]} &"
    log_line "Running(two-process): ${cmd1[*]}"

    (
      cd "${BUILD_DIR}" || exit 1
      "${cmd0[@]}" > "${tmp0}" 2>&1
    ) &
    local pid0=$!

    (
      cd "${BUILD_DIR}" || exit 1
      "${cmd1[@]}" > "${tmp1}" 2>&1
    )
    local status1=$?

    wait "${pid0}"
    local status0=$?

    output="$(cat "${tmp0}" "${tmp1}")"
    rm -f "${tmp0}" "${tmp1}"

    if [[ "${status0}" -ne 0 || "${status1}" -ne 0 ]]; then
      status=1
    fi
  fi

  printf '%s\n' "${output}" | tee -a "${LOG_FILE}"
  append_summary_rows "${executable}" "${metric}" "${mm}" "${dimension}" "${delta}" "${p_norm}" "${status}" "${output}" "${proto_id}"

  if [[ "${status}" -eq 0 ]]; then
    log_line "Finished: executable=${executable}, proto=${proto_id}, mm=${mm}, d=${dimension}, delta=${delta}, p=${p_norm:-NA}"
  else
    log_line "[FAIL] executable=${executable}, proto=${proto_id}, mm=${mm}, d=${dimension}, delta=${delta}, p=${p_norm:-NA}, status=${status}"
  fi
  log_line "----------------------------------------------------"
  return "${status}"
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --build-dir)
      require_arg "$1" "$#"
      BUILD_DIR="$(normalize_path "$2")"
      shift 2
      ;;
    --log-dir)
      require_arg "$1" "$#"
      LOG_DIR="$(normalize_path "$2")"
      shift 2
      ;;
    --log-file)
      require_arg "$1" "$#"
      LOG_FILE="$(normalize_path "$2")"
      shift 2
      ;;
    --summary-file)
      require_arg "$1" "$#"
      SUMMARY_FILE="$(normalize_path "$2")"
      shift 2
      ;;
    --report-file)
      require_arg "$1" "$#"
      REPORT_FILE="$(normalize_path "$2")"
      shift 2
      ;;
    --mm-list|--nn-list)
      require_arg "$1" "$#"
      MM_LIST_RAW="$2"
      shift 2
      ;;
    --mm|--nn)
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
    --s)
      require_arg "$1" "$#"
      INTERSECTION="$2"
      shift 2
      ;;
    --input)
      require_arg "$1" "$#"
      INPUT_MODE="$2"
      shift 2
      ;;
    --proto)
      require_arg "$1" "$#"
      PROTO="$2"
      shift 2
      ;;
    --reps)
      require_arg "$1" "$#"
      REPS="$2"
      shift 2
      ;;
    --warmup)
      require_arg "$1" "$#"
      WARMUP="$2"
      shift 2
      ;;
    --nc)
      NO_CHECK=1
      shift
      ;;
    --make-pair)
      MAKE_PAIR=1
      shift
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      echo "Unknown option: $1" >&2
      usage >&2
      exit 1
      ;;
  esac
done

if [[ -z "${LOG_DIR}" ]]; then
  LOG_DIR="${BUILD_DIR}/logs"
fi
mkdir -p "${LOG_DIR}"

timestamp="$(date +%Y%m%d_%H%M%S)"
if [[ -z "${LOG_FILE}" ]]; then
  LOG_FILE="${LOG_DIR}/separate_suite.${timestamp}.log"
fi
if [[ -z "${SUMMARY_FILE}" ]]; then
  SUMMARY_FILE="${LOG_DIR}/separate_suite.${timestamp}.tsv"
fi
if [[ -z "${REPORT_FILE}" ]]; then
  REPORT_FILE="${LOG_DIR}/separate_suite.${timestamp}_excel.tsv"
fi

: > "${LOG_FILE}"
printf 'family\tmetric\texecutable\tprotocol\tmm\td\tdelta\tp\ttime_ms\tcomm_MB\tmatches\tstatus\n' > "${SUMMARY_FILE}"

LOCK_FILE="${BUILD_DIR}/protocol_suite.lock"
exec 9>"${LOCK_FILE}"
log_line "Waiting for exclusive suite lock: ${LOCK_FILE}"
flock 9
log_line "Acquired suite lock"

declare -a MM_LIST D_LIST DELTA_LIST P_LIST
parse_list "${MM_LIST_RAW}" MM_LIST
parse_list "${D_LIST_RAW}" D_LIST
parse_list "${DELTA_LIST_RAW}" DELTA_LIST
parse_list "${P_LIST_RAW}" P_LIST

log_line "Separate Suite"
log_line "Build directory : ${BUILD_DIR}"
log_line "Log file        : ${LOG_FILE}"
log_line "Summary file    : ${SUMMARY_FILE}"
log_line "Excel TSV       : ${REPORT_FILE}"
log_line "mm list         : ${MM_LIST[*]}"
log_line "d list          : ${D_LIST[*]}"
log_line "delta list      : ${DELTA_LIST[*]}"
log_line "p list          : ${P_LIST[*]}"
log_line "s               : ${INTERSECTION}"
log_line "input           : ${INPUT_MODE}"
log_line "proto           : ${PROTO}"
if [[ "${MAKE_PAIR}" -eq 1 ]]; then
  log_line "execution       : explicit makePair mode"
else
  log_line "execution       : two-process mode for every separate protocol"
fi
log_line "===================================================="

failed=0
total=0

for mm in "${MM_LIST[@]}"; do
  for dimension in "${D_LIST[@]}"; do
    for delta in "${DELTA_LIST[@]}"; do
      if [[ "${PROTO}" -eq 0 ]]; then
        LI_PROTO_LIST=(1 2 3 4 5)
      else
        LI_PROTO_LIST=("${PROTO}")
      fi
      for proto_id in "${LI_PROTO_LIST[@]}"; do
        total=$((total + 1))
        run_case "li_sep" "L_infty" "${mm}" "${dimension}" "${delta}" "" "${proto_id}" || failed=$((failed + 1))
      done

      for p_norm in "${P_LIST[@]}"; do
        if [[ "${PROTO}" -eq 0 ]]; then
          LP_PROTO_LIST=(1 2 3)
        else
          LP_PROTO_LIST=("${PROTO}")
        fi
        for proto_id in "${LP_PROTO_LIST[@]}"; do
          total=$((total + 1))
          run_case "lp_sep" "L_p" "${mm}" "${dimension}" "${delta}" "${p_norm}" "${proto_id}" || failed=$((failed + 1))
        done
      done
    done
  done
done

log_line "Finished: total=${total}, failed=${failed}"
log_line "Summary: ${SUMMARY_FILE}"

FORMATTER="${SCRIPT_DIR}/format_separate_summary.py"
if [[ "${failed}" -eq 0 && -x "${FORMATTER}" ]]; then
  "${FORMATTER}" "${SUMMARY_FILE}" "${REPORT_FILE}"
  log_line "Excel TSV: ${REPORT_FILE}"
fi

if [[ "${failed}" -ne 0 ]]; then
  exit 1
fi
