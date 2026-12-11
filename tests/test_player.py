import re
from pathlib import Path
import subprocess
import sys
import unittest


PLAYER = Path(sys.argv.pop(1)).resolve()


def commands(*lines, seed=42):
    result = subprocess.run(
        [str(PLAYER), "--seed", str(seed)],
        input="\n".join(lines) + "\n", text=True, capture_output=True, check=True,
    )
    if result.stderr:
        raise AssertionError(result.stderr)
    return result.stdout


def played(output):
    return [int(index) for index in re.findall(r"^Playing: (\d+)  ", output, re.MULTILINE)]


class PlayerTest(unittest.TestCase):
    def test_random_round_plays_each_catalog_entry_once(self):
        chosen = commands(*["random"] * 5, "queue", "play")
        self.assertCountEqual(played(chosen), [1, 2, 3, 4, 5])
        self.assertIn("Upcoming (0):", chosen)
        self.assertIn("No tracks in queue.", chosen)

    def test_shuffle_reproducible_and_honors_pending_selection(self):
        script = ("enqueue 5", "enqueue 2", "enqueue 5", "enqueue 4", "shuffle", "play",
                  "play", "play", "play", "play")
        first = played(commands(*script))
        self.assertEqual(first, played(commands(*script)))
        self.assertCountEqual(first, [5, 2, 5, 4])
        orders = {tuple(played(commands(*script, seed=i))) for i in range(12)}
        self.assertGreater(len(orders), 1)

    def test_history_lifo_and_play_resumes_original_sequence(self):
        script = ("enqueue 1", "enqueue 2", "enqueue 3", "play", "play", "play", "history",
                  "back", "back", "queue", "play", "back", "back", "now", "back")
        output = commands(*script)
        self.assertEqual(played(output), [1, 2, 3, 2])
        self.assertIn("History (newest first) (3):\n  3  Quiet Avenue\n  2  Paper Boats\n  1  Morning Relay", output)
        self.assertIn("Now: 2  Paper Boats\nNow: 1  Morning Relay\nUpcoming (2):\n  2  Paper Boats\n  3  Quiet Avenue", output)
        self.assertTrue(output.endswith("Now: 1  Morning Relay\nNow: (none)\nNow: (none)\nNo playback history.\n"))

    def test_empty_and_single_entry(self):
        output = commands("shuffle", "play", "back", "enqueue 4", "shuffle", "random", "back", "play")
        self.assertIn("Shuffled 0 tracks.\nNo tracks in queue.\nNo playback history.", output)
        self.assertIn("Shuffled 1 tracks.", output)
        self.assertEqual(played(output), [4, 4])

    def test_catalog_updates_and_invalid_inputs(self):
        output = commands("enqueue 8oops", "add  自定义 Track  ", "load", *["play"] * 6)
        self.assertIn("Unknown track ID.", output)
        self.assertIn("Playing: 6  自定义 Track", output)
        self.assertEqual(played(output), [1, 2, 3, 4, 5, 6])
        for number in ("-1", "12e4", "18446744073709551616"):
            result = subprocess.run(
                [str(PLAYER), "--seed", number], capture_output=True, text=True,
            )
            self.assertNotEqual(result.returncode, 0)


if __name__ == "__main__":
    unittest.main(verbosity=2)
