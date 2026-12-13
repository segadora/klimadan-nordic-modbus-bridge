#!/bin/sh
# Give the throw-away container the stock global library tables, then run the command.
set -e
cfg="$HOME/.config/kicad/10.0"
mkdir -p "$cfg"
for t in sym-lib-table fp-lib-table; do
	[ -f "$cfg/$t" ] || cp "/usr/share/kicad/template/$t" "$cfg/$t"
done
exec "$@"
