# 3D-printable case for the bridge PCB (case.py). Runs in python:3.12-slim with build123d
# installed per run, the same as the CI `case` job, so nothing is installed locally.
IMAGE ?= python:3.12-slim
BUILD123D ?= 0.13.0
OUT = out

.PHONY: all images clean
all:
	mkdir -p $(OUT)
	docker run --rm -v $(CURDIR)/..:/hw -w /hw/case $(IMAGE) sh -c '\
	  apt-get update -qq && apt-get install -y -qq --no-install-recommends libgl1 libglib2.0-0 libxrender1 >/dev/null && \
	  pip install -q --no-cache-dir build123d==$(BUILD123D) && \
	  python case.py $(OUT) && chown -R $(shell id -u):$(shell id -g) $(OUT)'

# README pictures (committed, AGENTS.md rule 6 exception)
images:
	docker run --rm -e MPLCONFIGDIR=/tmp -v $(CURDIR)/..:/hw -w /hw/case $(IMAGE) sh -c '\
	  apt-get update -qq && apt-get install -y -qq --no-install-recommends libgl1 libglib2.0-0 libxrender1 >/dev/null && \
	  pip install -q --no-cache-dir build123d==$(BUILD123D) matplotlib && \
	  python render.py images && chown -R $(shell id -u):$(shell id -g) images'

clean:
	rm -rf $(OUT)
