# TCP integration draft

Control lines end with LF. Use the project client for client commands. Worker
sessions are not authenticated: keep this prototype on loopback unless you
are testing on an isolated course LAN. These worker messages are a proposal,
not a confirmed contract with the team's worker.

## Client requests (one per connection)

| Request | Response |
| --- | --- |
| `SUBMIT <seconds> <priority> <command>` | Job ID after journaling |
| `STATUS <id>` | ID and current state |
| `CANCEL <id>` | `<id> CANCELLED` for queued jobs, or `<id> CANCEL_REQUESTED` for an active job |
| `FETCH <id>` | `DATA <length>` and exactly that many bytes |
| Failed request | `ERR <reason>`; `UNKNOWN` maps to client exit 2 |

## Worker session (one TCP connection)

1. Peer sends `WORKER <slots>` (1–64); server answers `OK`.
2. Peer sends `PULL`. Server answers `NO_JOB` if no job or slot is available,
   or `JOB <id> <attempt> <seconds> <command>`.
3. For each JOB, peer sends `OK <id> <attempt>` immediately, before another
   request. This only acknowledges receipt. The job stays RUNNING.
4. When a job actually finishes, the peer can send
   `RESULT <id> <attempt> <kind> <code> <length>` plus exactly length bytes.
   Kinds are DONE (exit code), SIGNAL (positive signal), TIMEOUT (0) and
   CANCELLED (0). Server replies OK or ERR STALE. The prototype caps output
   at 16 MiB. Active cancellation sends `STOP <id>`.

With no ACK for two seconds of socket inactivity, an invalid ACK, or a closed
connection, the server logs the failed handoff and disconnects the session.
Part-B requeues its active attempts. On normal completion the server stores
the result before updating its state. No worker or command executor is
included; the tests simulate protocol messages only.
