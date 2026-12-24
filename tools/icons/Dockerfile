# mmi-icons: renders tools/icons' SVG artwork to PNG (rsvg-convert).
FROM ubuntu:24.04
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        python3 librsvg2-bin && rm -rf /var/lib/apt/lists/*
