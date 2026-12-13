#!/bin/sh
# JLCPCB outputs: Gerbers + Excellon drill + drill map zipped as out/bridge-gerbers.zip,
# out/bom.csv (Mouser + LCSC), out/bom-jlcpcb.csv and out/cpl-jlcpcb.csv (assembly).
# Run inside the kicad image (Makefile `fab`, CI `bridge-fab`) from hardware/bridge.
#
# Settings follow JLCPCB's "How to Generate Gerber and Drill Files in KiCad 8" guide
# (jlcpcb.com/help, checked 2026-11-10), spelled out even where they are kicad-cli
# defaults so a changed default cannot silently change the files:
#   layers   F/B.Cu, F/B.Paste, F/B.Silkscreen, F/B.Mask, Edge.Cuts
#   gerber   Protel extensions (default), soldermask subtracted from silk, zones checked
#   drill    Excellon, mm, decimal zeros, absolute origin, oval holes in alternate mode;
#            PTH and NPTH in separate files (KiCad's default, accepted by JLCPCB)
#   map      drill map as Gerber X2 (JLCPCB: optional, "highly recommended")
set -e
OUT=out/gerbers
rm -rf "$OUT" out/bridge-gerbers.zip
mkdir -p "$OUT"

kicad-cli pcb export gerbers \
	--layers F.Cu,B.Cu,F.Paste,B.Paste,F.SilkS,B.SilkS,F.Mask,B.Mask,Edge.Cuts \
	--subtract-soldermask --check-zones \
	-o "$OUT/" bridge.kicad_pcb

kicad-cli pcb export drill --format excellon \
	--excellon-units mm --excellon-zeros-format decimal --excellon-oval-format alternate \
	--drill-origin absolute --excellon-separate-th \
	--generate-map --map-format gerberx2 \
	-o "$OUT/" bridge.kicad_pcb

# The Gerber job file is KiCad-only; JLCPCB works from the layer files.
rm -f "$OUT"/*.gbrjob

# Refuse to zip an incomplete set.
for f in bridge-F_Cu.gtl bridge-B_Cu.gbl bridge-F_Paste.gtp bridge-B_Paste.gbp \
	bridge-F_Silkscreen.gto bridge-B_Silkscreen.gbo bridge-F_Mask.gts bridge-B_Mask.gbs \
	bridge-Edge_Cuts.gm1 bridge-PTH.drl bridge-NPTH.drl; do
	[ -s "$OUT/$f" ] || { echo "fab.sh: missing $OUT/$f" >&2; exit 1; }
done
ls "$OUT"/*-drl_map.gbr >/dev/null 2>&1 || { echo "fab.sh: missing drill map" >&2; exit 1; }

python3 -c "import shutil; shutil.make_archive('out/bridge-gerbers', 'zip', '$OUT')"
echo "out/bridge-gerbers.zip: $(ls "$OUT" | tr '\n' ' ')"

# Parts list with Mouser and JLCPCB/LCSC numbers (tools/design.py), grouped.
kicad-cli sch export bom --fields 'Reference,Value,Footprint,Mouser,LCSC,${QUANTITY},${DNP}' \
	--labels 'Refs,Value,Footprint,Mouser,LCSC,Qty,DNP' --group-by 'Value,Footprint,Mouser,LCSC,${DNP}' \
	--sort-field Reference -o out/bom.csv bridge.kicad_sch

# JLCPCB assembly: BOM + placement (CPL) for the parts that have an LCSC number.
python3 tools/jlc.py
