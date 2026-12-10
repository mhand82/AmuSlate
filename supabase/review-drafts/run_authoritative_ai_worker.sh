#!/usr/bin/env bash
# NONDEPLOYABLE DEVELOPMENT DRAFT. Use an isolated PostgreSQL database only.
set -euo pipefail

: "${PGDATABASE:?Set PGDATABASE to the isolated test database}"
export PGAPPNAME=amuslate-ai-worker
export PGOPTIONS="-c role=amuslate_ai_worker -c statement_timeout=30000"

case "${1:-}" in
  ""|--once) ;;
  *) echo "Usage: $0 [--once]" >&2; exit 2 ;;
esac

while true; do
  # psql autocommit closes each turn before the next poll. Its failure status
  # lets the process supervisor report errors and restart with backoff.
  worked=$(psql -X -qAt -v ON_ERROR_STOP=1 -c 'select private.poll_authoritative_ai_worker()')
  if [[ "${1:-}" == --once ]]; then
    printf '%s\n' "$worked"
    exit 0
  fi
  if [[ "$worked" == f ]]; then
    sleep 1
  fi
done
