# Everything runs in the official KiCad image, so no local KiCad install is needed.
KICAD_IMAGE ?= kicad/kicad:10.0
RUN = docker run --rm -u $$(id -u):$$(id -g) -e HOME=/tmp -v $(CURDIR):/w -w /w $(KICAD_IMAGE) sh tools/kicad-env.sh
OUT = out

.PHONY: all gen sch erc netlist place route board drc fab render images pcb-svg sch-svg clean
all: gen erc

gen: sch

sch:
	$(RUN) python3 tools/gen_lib.py
	$(RUN) python3 tools/gen_sch.py

erc:
	mkdir -p $(OUT)
	$(RUN) kicad-cli sch erc --severity-all --exit-code-violations -o $(OUT)/erc.rpt bridge.kicad_sch || (cat $(OUT)/erc.rpt; exit 1)
	@cat $(OUT)/erc.rpt | tail -5

netlist:
	mkdir -p $(OUT)
	$(RUN) kicad-cli sch export netlist --format kicadsexpr -o $(OUT)/bridge.net bridge.kicad_sch

place: netlist
	$(RUN) python3 tools/gen_pcb.py place

# Autorouting with Freerouting (GPL tool, downloaded on demand, not part of the design).
FR_VER = 2.5.0
FR_JAR = $(HOME)/.cache/klimadan-proxy/freerouting-$(FR_VER).jar
FR_SHA = f6f51bb02245e8e717f9359bd260cc9c5c0b1bc0acc8b7cb2cd5b8ffeb5de3c7

$(FR_JAR):
	mkdir -p $(dir $@)
	curl -sL -o $@ https://github.com/freerouting/freerouting/releases/download/v$(FR_VER)/freerouting-$(FR_VER).jar
	echo "$(FR_SHA)  $@" | sha256sum -c

route: $(FR_JAR)
	$(RUN) python3 tools/gen_pcb.py dsn
	docker run --rm -u $$(id -u):$$(id -g) -e HOME=/tmp -v $(CURDIR):/w -v $(dir $(FR_JAR)):/fr -w /w \
	  eclipse-temurin:25-jre java -jar /fr/$(notdir $(FR_JAR)) --gui.enabled=false \
	  -de bridge.dsn -do bridge.ses -mp 100
	$(RUN) python3 tools/gen_pcb.py finish

# Freerouting is not deterministic: re-run `make board` until the check passes.
board: place route drc

# Fails unless there are no DRC violations, no unrouted pads and no parity issues.
drc:
	mkdir -p $(OUT)
	$(RUN) kicad-cli pcb drc --schematic-parity --severity-all --exit-code-violations \
	  -o $(OUT)/drc.rpt bridge.kicad_pcb || (grep -E "^\*\* Found" $(OUT)/drc.rpt; exit 1)
	@grep -E "^\*\* Found" $(OUT)/drc.rpt

# Manufacturing outputs: Gerbers + drill (zipped) and a grouped BOM, all under out/.
fab:
	mkdir -p $(OUT)
	$(RUN) sh tools/fab.sh
	@echo "outputs in $(OUT)/: bridge-gerbers.zip bom.csv bom-jlcpcb.csv cpl-jlcpcb.csv"

# 3D renders need the image variant that ships KiCad's 3D models (~1.1 GB).
RENDER_IMAGE ?= kicad/kicad:10.0-full
RENDER = docker run --rm -u $$(id -u):$$(id -g) -e HOME=/tmp -v $(CURDIR):/w -w /w $(RENDER_IMAGE) sh tools/kicad-env.sh
render:
	mkdir -p $(OUT)
	$(RENDER) kicad-cli pcb render --width 1800 --height 1200 --side top --quality high \
	  --perspective --rotate '-30,0,0' --zoom 0.9 -o $(OUT)/render_3d.png bridge.kicad_pcb
	$(RENDER) kicad-cli pcb render --width 1800 --height 1200 --side top --quality high \
	  -o $(OUT)/render_top.png bridge.kicad_pcb

# README pictures (docs/images/pcb/, committed like the case pictures): redraw them when
# the board changes. Needs the -full image (3D models); parts without a model show as outlines.
IMAGES = ../../docs/images/pcb
images:
	mkdir -p $(IMAGES)
	docker run --rm -u $$(id -u):$$(id -g) -e HOME=/tmp -v $(CURDIR)/../..:/r -w /r/hardware/bridge $(RENDER_IMAGE) sh tools/kicad-env.sh \
	  kicad-cli pcb render --side top --quality high --background opaque -w 1600 -h 1200 \
	  -o $(IMAGES)/top.png bridge.kicad_pcb
	docker run --rm -u $$(id -u):$$(id -g) -e HOME=/tmp -v $(CURDIR)/../..:/r -w /r/hardware/bridge $(RENDER_IMAGE) sh tools/kicad-env.sh \
	  kicad-cli pcb render --side top --perspective --rotate '-40,0,25' --zoom 0.9 --quality high \
	  --background opaque -w 1600 -h 1200 -o $(IMAGES)/angle.png bridge.kicad_pcb

pcb-svg:
	mkdir -p $(OUT)
	$(RUN) kicad-cli pcb export svg --mode-single --fit-page-to-board --exclude-drawing-sheet \
	  -l F.Cu,B.Cu,F.SilkS,Edge.Cuts,F.CrtYd -o $(OUT)/pcb.svg bridge.kicad_pcb

sch-svg:
	mkdir -p $(OUT)
	$(RUN) kicad-cli sch export svg -o $(OUT)/sch bridge.kicad_sch

clean:
	rm -rf $(OUT)
