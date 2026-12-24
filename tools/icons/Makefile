# HMI icons (original artwork), rendered in the mmi-icons image.
#
#   make     build/aa_icons/<id>.png: the Main Menu's Android Auto tile
#            (aa_tile.py), packed into aa_hmi.jar by tools/build_aa_hmi.sh
#
# The container sees the repo root (/src); this directory is /src/tools/icons.

IMAGE := mmi-icons
ROOT  := $(abspath ../..)
OUT   := build/aa_icons
IDS   := 9088 9089 9090
RUN    = docker run --rm -u $(shell id -u):$(shell id -g) -v $(ROOT):/src -w /src $(IMAGE)

.PHONY: all
all: $(ROOT)/build/.icons-image aa_tile.py
	$(RUN) sh -c 'python3 -I tools/icons/aa_tile.py $(OUT) && \
	    for i in $(IDS); do rsvg-convert -w 69 -h 65 $(OUT)/$$i.svg -o $(OUT)/$$i.png || exit 1; done'

$(ROOT)/build/.icons-image: Dockerfile
	mkdir -p $(ROOT)/build
	docker build -q -t $(IMAGE) .
	touch $@
