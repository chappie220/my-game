"""Exercise versioned callbacks with one reservation or resident entry."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from threading import Event, get_ident
import unittest


@dataclass(frozen=True)
class Request:
    cell: str
    generation: int
    source_version: int

    def __str__(self):
        return f"{self.cell}(v{self.source_version},g{self.generation})"


class Worker:
    def __init__(self):
        self.started = Event()
        self.release = Event()

    def compute(self, request):
        self.started.set()
        if not self.release.wait(timeout=5):
            raise TimeoutError(f"worker did not get completion signal for {request}")
        # The canceled worker can still return metadata. It no longer owns an
        # entry reservation and does not materialize resident payload.
        return request


class Owner:
    def __init__(self, without_completion_guard):
        self.thread = get_ident()
        self.without_completion_guard = without_completion_guard
        self.reserved = None
        self.resident = None
        self.high_water = 0
        self.rejections = 0
        self.trace = []
        self.publications = []

    def record(self, action, request):
        if get_ident() != self.thread:
            raise RuntimeError("state must be changed by the owner")
        occupancy = int(self.reserved is not None) + int(self.resident is not None)
        self.high_water = max(self.high_water, occupancy)
        self.trace.append(f"{action} {request} occupancy={occupancy}/1")

    def reserve(self, request):
        if not request.cell or request.generation <= 0 or request.source_version <= 0:
            raise ValueError("cell, generation, and source version must be valid")
        if self.reserved is not None or self.resident is not None:
            self.rejections += 1
            self.record("retryable", request)
            return False
        self.reserved = request
        self.record("reserve", request)
        return True

    def cancel(self, request):
        if self.reserved != request:
            raise RuntimeError("cannot cancel a different request")
        self.reserved = None
        self.record("cancel", request)

    def unload(self, request):
        if self.resident != request:
            raise RuntimeError("cannot unload a different request")
        self.resident = None
        self.record("unload", request)

    def complete(self, result):
        # Compare cell, request generation, and source version together.
        if not self.without_completion_guard and self.reserved != result:
            self.record("discard", result)
            return
        self.reserved = None
        self.resident = result
        self.publications.append(result)
        self.record("publish", result)


class ForwardTest(unittest.TestCase):
    without_completion_guard = False

    def test_late_callback_after_retry_with_single_entry(self):
        a1 = Request("A", generation=1, source_version=1)
        b = Request("B", generation=1, source_version=1)
        a2 = Request("A", generation=2, source_version=2)
        old_a, first_b, new_a = Worker(), Worker(), Worker()
        owner = Owner(self.without_completion_guard)
        self.addCleanup(lambda: print("\n".join(owner.trace), flush=True))
        with ThreadPoolExecutor(max_workers=3) as pool:
            try:
                self.assertTrue(owner.reserve(a1))
                first_a_result = pool.submit(old_a.compute, a1)
                self.assertTrue(old_a.started.wait(timeout=5))
                owner.cancel(a1)

                self.assertTrue(owner.reserve(b))
                b_result = pool.submit(first_b.compute, b)
                self.assertTrue(first_b.started.wait(timeout=5))
                self.assertFalse(owner.reserve(a2))
                self.assertEqual(owner.reserved, b)
                self.assertIsNone(owner.resident)
                self.assertEqual(owner.publications, [])
                self.assertFalse(new_a.started.is_set())

                first_b.release.set()
                owner.complete(b_result.result(timeout=5))
                self.assertEqual(owner.resident, b)
                owner.unload(b)
                self.assertTrue(owner.reserve(a2))
                second_a_result = pool.submit(new_a.compute, a2)
                self.assertTrue(new_a.started.wait(timeout=5))
                new_a.release.set()
                owner.complete(second_a_result.result(timeout=5))
                self.assertEqual(owner.resident, a2)
                self.assertFalse(first_a_result.done())

                old_a.release.set()
                owner.complete(first_a_result.result(timeout=5))
                self.assertEqual(owner.resident, a2, "late A(v1) overwrote live A(v2)")
                owner.complete(second_a_result.result())
                self.assertEqual(owner.publications, [b, a2])
                self.assertEqual(owner.rejections, 1)
                self.assertEqual(owner.high_water, 1)
                self.assertIsNone(owner.reserved)
                owner.unload(a2)
                self.assertIsNone(owner.resident)
            finally:
                for worker in (old_a, first_b, new_a):
                    worker.release.set()


    def test_invalid_requests_cannot_disturb_live_reservation(self):
        owner = Owner(self.without_completion_guard)
        live = Request("A", generation=1, source_version=1)
        self.assertTrue(owner.reserve(live))
        for request in (
            Request("", generation=1, source_version=1),
            Request("A", generation=0, source_version=1),
            Request("A", generation=2, source_version=0),
        ):
            with self.subTest(request=request):
                with self.assertRaisesRegex(ValueError, "must be valid"):
                    owner.reserve(request)
                self.assertEqual(owner.reserved, live)
                self.assertIsNone(owner.resident)
                self.assertEqual(owner.rejections, 0)
        owner.complete(live)
        self.assertEqual(owner.publications, [live])
        self.assertEqual(owner.high_water, 1)
        owner.unload(live)
        print("invalid candidates=3; live request preserved and published once", flush=True)

    def test_pressure_rejections_keep_one_entry_budget(self):
        owner = Owner(self.without_completion_guard)
        rounds = 256
        attempts_per_round = 8
        with ThreadPoolExecutor(max_workers=4) as pool:
            for generation in range(1, rounds + 1):
                current = Request("A", generation, generation)
                self.assertTrue(owner.reserve(current))
                worker = Worker()
                worker.release.set()
                output = pool.submit(worker.compute, current)
                for attempt in range(attempts_per_round // 2):
                    self.assertFalse(owner.reserve(Request(f"B{attempt}", generation, generation)))
                self.assertEqual(owner.reserved, current)
                owner.complete(output.result(timeout=5))
                for attempt in range(attempts_per_round // 2, attempts_per_round):
                    self.assertFalse(owner.reserve(Request(f"B{attempt}", generation, generation)))
                self.assertEqual(owner.resident, current)
                owner.unload(current)
        self.assertEqual(owner.rejections, rounds * attempts_per_round)
        self.assertEqual(len(owner.publications), rounds)
        self.assertEqual(len(set(owner.publications)), rounds)
        self.assertEqual(owner.high_water, 1)
        self.assertIsNone(owner.reserved)
        self.assertIsNone(owner.resident)
        print(
            f"pressure rounds={rounds}; retryable refusals={owner.rejections}; "
            f"publications={len(owner.publications)}; peak={owner.high_water}/1; final=0/1",
            flush=True,
        )


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--without-completion-guard", action="store_true")
    options = parser.parse_args()
    ForwardTest.without_completion_guard = options.without_completion_guard
    unittest.main(argv=[__file__, "-v"])
