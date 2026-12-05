"""Exercise the player's real transition functions without mpv or Raspberry Pi hardware."""
import ast
import pathlib
import threading
import unittest
from unittest.mock import Mock

from test_playback_mqtt import PlaybackMqtt

SOURCE = pathlib.Path(__file__).resolve().parents[1] / "projector/projector-santa.py"


class TransitionTests(unittest.TestCase):
    def setUp(self):
        # Load only function definitions, leaving process/socket startup to the launcher.
        tree = ast.parse(SOURCE.read_text())
        functions = ast.Module(body=[n for n in tree.body if isinstance(n, ast.FunctionDef)], type_ignores=[])
        self.ns = dict(threading=threading, lock=threading.RLock(), state="busy",
                       loop="loop.mp4")
        exec(compile(functions, str(SOURCE), "exec"), self.ns)
        self.ns["log"] = Mock()
        self.player = PlaybackMqtt(Mock(), Mock())
        self.ns["playback"] = self.player

    def test_loop_is_not_ready_until_load_and_fade_finish(self):
        def still_busy(*args, **kwargs):
            self.assertEqual(self.player.state, "busy")
            self.assertFalse(self.player.accept())
        self.ns["load"] = Mock(side_effect=still_busy)
        self.ns["fade"] = Mock(side_effect=still_busy)
        self.ns["start_loop"](1.5)
        self.assertEqual(self.player.state, "idle")
        self.ns["load"].assert_called_once_with("loop.mp4", repeat=True)
        self.ns["fade"].assert_called_once_with(-100, 0, 1.5)

    def test_failed_loop_does_not_advertise_idle(self):
        self.ns["load"] = Mock(side_effect=RuntimeError("mpv failed"))
        with self.assertRaises(RuntimeError):
            self.ns["start_loop"](1.5)
        self.assertEqual(self.player.state, "busy")

    def test_accept_publishes_busy_before_worker_starts(self):
        self.player.publish_state("idle")
        fake_threads = Mock()
        fake_threads.Thread.return_value.start.side_effect = lambda: self.assertEqual(self.player.state, "busy")
        self.ns["threading"] = fake_threads
        self.ns["trigger"]()
        fake_threads.Thread.return_value.start.assert_called_once()
        self.ns["trigger"]()
        fake_threads.Thread.return_value.start.assert_called_once()  # no queued trigger

    def test_load_timeout_is_a_failure(self):
        self.ns.update(file_loaded=Mock(), ended=Mock(), send=Mock())
        self.ns["file_loaded"].wait.return_value = False
        with self.assertRaisesRegex(RuntimeError, "mpv did not start"):
            self.ns["load"]("loop.mp4", repeat=True)

    def test_shutdown_cannot_be_overwritten_by_finishing_fade(self):
        self.player.close()
        self.player.publish_state("idle")
        self.assertEqual(self.player.state, "offline")
        self.assertFalse(self.player.accept())


if __name__ == "__main__":
    unittest.main()
