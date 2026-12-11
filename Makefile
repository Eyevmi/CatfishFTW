CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -std=c11
SCHED_DIR ?= scheduler

SCHED_SRC := $(SCHED_DIR)/job_store.c $(SCHED_DIR)/recovery.c
SCHED_HDR := $(SCHED_DIR)/job_store.h $(SCHED_DIR)/recovery.h $(SCHED_DIR)/journal.h
SCHED_TESTS := $(patsubst $(SCHED_DIR)/%.c,.build/%,$(wildcard $(SCHED_DIR)/test_m*.c))

.PHONY: all test clean
all: client server

client: src/client.c src/net.c src/net.h src/protocol.h
	$(CC) $(CPPFLAGS) $(CFLAGS) src/client.c src/net.c $(LDFLAGS) $(LDLIBS) -o $@

server: src/server.c src/net.c src/net.h src/protocol.h $(SCHED_DIR)/job_store.c $(SCHED_DIR)/recovery.c $(SCHED_DIR)/job_store.h $(SCHED_DIR)/recovery.h $(SCHED_DIR)/journal.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(SCHED_DIR) -pthread src/server.c src/net.c $(SCHED_DIR)/job_store.c $(SCHED_DIR)/recovery.c $(LDFLAGS) $(LDLIBS) -o $@

.build/test_%: $(SCHED_DIR)/test_%.c $(SCHED_SRC) $(SCHED_HDR)
	mkdir -p .build
	$(CC) $(CPPFLAGS) $(CFLAGS) -pthread $< $(SCHED_SRC) $(LDFLAGS) $(LDLIBS) -o $@

test: all $(SCHED_TESTS)
	python3 tests/test_frontend.py
	@set -e; for bin in $(abspath $(SCHED_TESTS)); do \
	  dir=$$(mktemp -d); (cd "$$dir" && "$$bin") || { rm -rf "$$dir"; exit 1; }; rm -rf "$$dir"; \
	done

clean:
	rm -f client server $(SCHED_TESTS)
	rmdir .build 2>/dev/null || true
