"""Exercise the CLI against the network frontend and Part-B with a scripted peer."""
import concurrent.futures
import os
from pathlib import Path
import socket
import subprocess
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]


class FrontendTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        with socket.socket() as probe:
            probe.bind(("127.0.0.1", 0))
            self.port = probe.getsockname()[1]
        self.start_server()

    def start_server(self):
        log = open(Path(self.tmp.name) / "server.log", "ab")
        self.addCleanup(log.close)
        env = dict(os.environ, CATFISH_TEAM="TEST")
        env.pop("CATFISH_LAN", None)
        self.server = subprocess.Popen([ROOT / "server", str(self.port)],
                                       cwd=self.tmp.name, env=env,
                                       stdout=log, stderr=log)
        self.addCleanup(self.stop_server, self.server)
        for _ in range(75):
            if self.server.poll() is not None:
                self.fail(Path(self.tmp.name, "server.log").read_text())
            try:
                with self.connect():
                    return
            except OSError:
                time.sleep(0.02)
        self.fail("server did not listen")

    @staticmethod
    def stop_server(server):
        if server.poll() is None:
            server.terminate()
        server.wait(timeout=3)

    def connect(self):
        return socket.create_connection(("127.0.0.1", self.port), timeout=2)

    def cli(self, code, *args):
        p = subprocess.run([ROOT / "client", "127.0.0.1", str(self.port), *args],
                           capture_output=True, timeout=2)
        self.assertEqual(p.returncode, code, (args, p.stdout, p.stderr))
        if code:
            self.assertEqual(p.stdout, b"")
            self.assertTrue(p.stderr)
        return p.stdout

    def submit(self, text):
        return self.cli(0, "submit", text, "10").decode().strip()

    def pull(self, sock, f, ack=True):
        sock.sendall(b"PULL\n")
        job = f.readline().decode().strip("\n").split(" ", 4)
        self.assertEqual(job[0], "JOB", job)
        if ack:
            sock.sendall(f"OK {job[1]} {job[2]}\n".encode())
        return job

    def test_no_job_and_ack_timeout(self):
        with self.connect() as cs, cs.makefile("rb") as f:
            cs.sendall(b"WORKER 1\nPULL\n")
            self.assertEqual(f.readline(), b"OK\n")
            self.assertEqual(f.readline(), b"NO_JOB\n")
            ident = self.submit("sample payload")
            job = self.pull(cs, f, ack=False)
            self.assertEqual(job[1], ident)
            self.assertEqual(self.cli(0, "status", ident), f"{ident} RUNNING\n".encode())
            cs.settimeout(4)
            self.assertEqual(f.readline(), b"")
        self.assertEqual(self.cli(0, "status", ident), f"{ident} QUEUED\n".encode())
        self.server.kill()
        self.server.wait(timeout=3)
        self.start_server()
        self.assertEqual(self.cli(0, "status", ident), f"{ident} QUEUED\n".encode())
        with self.connect() as cs, cs.makefile("rb") as f:
            cs.sendall(b"WORKER 1\n")
            self.assertEqual(f.readline(), b"OK\n")
            self.assertEqual(self.pull(cs, f)[1], ident)
        events = Path(self.tmp.name, "server-events.log")
        for _ in range(30):
            if "event=ack_received" in events.read_text(): break
            time.sleep(0.01)
        log = events.read_text()
        self.assertIn(f"id={ident} attempt={job[2]} event=ack_timeout", log)
        self.assertIn("event=ack_received", log)

    def test_concurrent_and_partial_clients(self):
        with self.connect() as idle, self.connect() as partial:
            partial.sendall(b"SUBMIT 10 0 unfinished")
            partial.shutdown(socket.SHUT_WR)
            with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
                ids = list(pool.map(self.submit, [f"echo {i}" for i in range(8)]))
            self.assertEqual({int(x.split("-")[1]) for x in ids}, set(range(1, 9)))
            self.assertEqual(self.cli(0, "status", ids[0]), f"{ids[0]} QUEUED\n".encode())
            idle.sendall(f"STATUS {ids[0]}\n".encode())
            with idle.makefile("rb") as f:
                self.assertEqual(f.readline(), f"{ids[0]} QUEUED\n".encode())

    def test_cli_and_worker_wire(self):
        self.cli(1, "submit", "a\nb", "10")
        self.cli(1, "submit", "a", "0")
        self.cli(1, "submit", "a", "10", "10")
        self.cli(2, "fetch", "TEST-999")
        self.cli(2, "cancel", "TEST-999")
        queued = self.submit("echo queued")
        self.cli(1, "fetch", queued)
        self.assertEqual(self.cli(0, "cancel", queued), f"{queued} CANCELLED\n".encode())
        self.cli(1, "cancel", queued)
        self.assertEqual(self.cli(0, "fetch", queued), b"")

        first = self.submit("printf '%s' 'hello  world'")
        second = self.submit("echo another")
        with self.connect() as cs, cs.makefile("rb") as f:
            cs.sendall(b"WORKER 1\n")
            self.assertEqual(f.readline(), b"OK\n")
            j1 = self.pull(cs, f)
            self.assertEqual(j1[:2], ["JOB", first])
            self.assertEqual(j1[4], "printf '%s' 'hello  world'")
            self.assertEqual(self.cli(0, "status", second), f"{second} QUEUED\n".encode())

            cs.sendall(f"RESULT {first} {int(j1[2]) + 1} DONE 9 3\nBAD".encode())
            self.assertEqual(f.readline(), b"ERR STALE\n")
            self.assertEqual(self.cli(0, "status", first), f"{first} RUNNING\n".encode())
            cs.sendall(f"RESULT {first} {j1[2]} DONE 3 3\n".encode() + b"a\x00b")
            self.assertEqual(f.readline(), b"OK\n")
            self.assertEqual(self.cli(0, "status", first), f"{first} DONE 3\n".encode())
            self.assertEqual(self.cli(0, "fetch", first), b"a\x00b")

            j2 = self.pull(cs, f)
            self.assertEqual(j2[:2], ["JOB", second])
            self.assertEqual(self.cli(0, "cancel", second), f"{second} CANCEL_REQUESTED\n".encode())
            self.assertEqual(f.readline(), f"STOP {second}\n".encode())
            cs.sendall(f"RESULT {second} {j2[2]} CANCELLED 0 0\n".encode())
            self.assertEqual(f.readline(), b"OK\n")
            self.assertEqual(self.cli(0, "status", second), f"{second} CANCELLED\n".encode())
            self.assertEqual(self.cli(0, "fetch", second), b"")

        self.server.kill()
        self.server.wait(timeout=3)
        self.start_server()
        self.assertEqual(self.cli(0, "fetch", first), b"a\x00b")
        self.assertEqual(self.cli(0, "status", second), f"{second} CANCELLED\n".encode())
        self.assertNotIn(self.submit("echo restart"), (queued, first, second))

    def test_signal_and_timeout_status(self):
        one = self.submit("sleep 100")
        two = self.submit("echo two")
        with self.connect() as cs, cs.makefile("rb") as f:
            cs.sendall(b"WORKER 2\n")
            self.assertEqual(f.readline(), b"OK\n")
            j1 = self.pull(cs, f)
            j2 = self.pull(cs, f)
            self.assertEqual(j1[:2], ["JOB", one])
            self.assertEqual(j2[:2], ["JOB", two])
            for ident, job, kind, code, status in (
                (one, j1, "TIMEOUT", 0, "KILLED TIMEOUT"),
                (two, j2, "SIGNAL", 9, "KILLED SIGNAL 9"),
            ):
                cs.sendall(f"RESULT {ident} {job[2]} {kind} {code} 0\n".encode())
                self.assertEqual(f.readline(), b"OK\n")
                self.assertEqual(self.cli(0, "status", ident), f"{ident} {status}\n".encode())

    def test_worker_disconnect_requeues_attempt(self):
        ident = self.submit("echo retry")
        with self.connect() as c1, c1.makefile("rb") as f1:
            c1.sendall(b"WORKER 1\n")
            self.assertEqual(f1.readline(), b"OK\n")
            old = self.pull(c1, f1)
            self.assertEqual(old[:2], ["JOB", ident])
        for _ in range(30):
            if self.cli(0, "status", ident).endswith(b"QUEUED\n"):
                break
            time.sleep(0.01)
        else:
            self.fail("Disconnected worker's job did not requeue")
        with self.connect() as c2, c2.makefile("rb") as f2:
            c2.sendall(b"WORKER 1\n")
            self.assertEqual(f2.readline(), b"OK\n")
            new = self.pull(c2, f2)
            self.assertEqual(new[:2], ["JOB", ident])
            self.assertGreater(int(new[2]), int(old[2]))

    def test_connection_failure(self):
        self.stop_server(self.server)
        self.cli(3, "status", "TEST-1")


if __name__ == "__main__":
    unittest.main(verbosity=2)
