#!/bin/bash
# Asks again which screen shows what, then starts.
exec "$(dirname "$0")/Start.command" --setup "$@"
