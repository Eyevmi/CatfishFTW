# CatfishFTW — LAN Torrent & Distributed Job Runner

SOC 3010 / Operating Systems (Fall 2026) — Term Project

A C-based distributed job runner with crash-recoverable journaling (`jobs.log`), priority scheduling with aging, multi-slot workers, and a LAN piece-transfer tool (`transfer/`) with SHA-256 verification.

## Team Information

- **Team Number:** 10
- **Team Leader:** U2410140 (Member A)
- **Job ID Prefix:** `CAT-` (configurable via `CATFISH_TEAM`)

| Role | Student ID | Owned Components |
| --- | --- | --- |
| **A** — Client, Protocol & Team Lead | `U2410140` | `src/` client/server frontend, wire protocol (`PROTOCOL.md`), CLI verbs, PR integration |
| **B** — Scheduler & Durability | `U2410133` | `scheduler/` job table, priority + aging policy, `journal.h`, `jobs.log` crash recovery |
| **C** — Worker & LAN Torrent | `U2410161` | `worker/` multi-slot command executor, `transfer/` manifest, seeder, downloader & SHA-256 |
| **D** — GitHub, Operations & Report | `U2410125` | `Makefile`, repository operations, test evidence, release packaging, `report.pdf` |

## Repository Structure

```text
.
├── Makefile            # Root build & test targets
├── PROTOCOL.md         # Client and worker wire protocol specification
├── report.pdf          # Project report (up to 4 pages)
├── src/                # Client CLI, server frontend, networking, protocol headers
├── scheduler/          # Job store, priority+aging scheduler, recovery, journal.h, unit tests
├── worker/             # Multi-slot worker executor (worker.c, job.c/.h, net.h)
├── transfer/           # LAN file transfer (reader.c, seeder.c, peer.c, net.h)
└── tests/              # Integration tests (test_frontend.py)
