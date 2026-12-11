# LAN Torrent

Client/server frontend for the SOC 3010 project. The server connects client
requests to Part-B's scheduler and recovery code. No worker is bundled.

## Build and test on Ubuntu or WSL

```sh
make
make test
make clean
```

Tests use a temporary directory and a scripted local peer. The peer exchanges
messages only; no shell commands or transfers are executed.

## Try it without a worker

```sh
./server 5000
```

In a second terminal:

```sh
./client 127.0.0.1 5000 submit "echo hello" 10
./client 127.0.0.1 5000 status CAT-1
```

On a fresh journal the first command returns CAT-1; the second prints
CAT-1 QUEUED. After a restart in the same working directory the job can
still be found. Set `CATFISH_TEAM` before first start if needed and keep the
same prefix after restarting.

`jobs.log` is the Part-B recovery journal. `server-events.log` is an
append-only diagnostic log with submission, dispatch and acknowledgment
events. `make clean` leaves both logs and output files in place.

See PROTOCOL.md for the draft worker protocol. Loopback is the default.
Enable `CATFISH_LAN=1` only on an isolated test network after coordinating
with the worker's owner. Don't expose this prototype to the internet.
