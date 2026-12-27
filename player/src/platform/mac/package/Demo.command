#!/bin/bash
# Starts the player with two built-in test loops, without a USB stick.
exec "$(dirname "$0")/Start.command" --demo "$@"
