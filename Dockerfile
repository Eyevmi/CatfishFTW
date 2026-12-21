FROM debian:bookworm-slim

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    python3 \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY . /app

# Builds client and server using the repo Makefile
# (once Member C fixes worker.c and adds the worker target to Makefile,
# `make all` will build it too without changing this Dockerfile)
RUN make all

# Separate runtime state (jobs.log, server-events.log, out/) from /app
RUN mkdir -p /data
VOLUME ["/data"]

ENV CATFISH_TEAM=CAT \
    CATFISH_LAN=1 \
    PORT=5000

EXPOSE 5000

CMD ["/bin/sh", "-c", "cd /data && exec /app/server \"${PORT}\""]