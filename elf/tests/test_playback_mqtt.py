import pathlib
import sys
import unittest
from types import SimpleNamespace
from unittest.mock import Mock

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / "projector"))
from playback_mqtt import PlaybackMqtt


class PlaybackTests(unittest.TestCase):
    def setUp(self):
        self.client = Mock()
        self.player = PlaybackMqtt(self.client, lambda: self.player.accept())

    def message(self, topic, payload, retained=False):
        self.player.on_message(self.client, None, SimpleNamespace(
            topic=topic, payload=payload.encode(), retain=retained))

    def test_lifetime_and_startup(self):
        self.client.will_set.assert_called_once_with(
            "elf/projector/state", "offline", qos=1, retain=True)
        self.player.on_connect(self.client, None, None, 0)
        self.client.publish.assert_called_with("elf/projector/state", "busy", qos=1, retain=True)
        self.player.publish_state("idle")
        self.player.close()
        self.client.publish.assert_called_with("elf/projector/state", "offline", qos=1, retain=True)
        self.client.disconnect.assert_called_once()

    def test_stop_is_busy_before_following_query(self):
        self.player.publish_state("idle")
        self.message("elf/audio", "stop")
        self.message("elf/projector/query", "abc-1")
        self.client.publish.assert_called_with("elf/projector/ack", "abc-1:busy", qos=1, retain=False)
        self.assertFalse(self.player.accept())
        self.player.publish_state("idle")  # only after return fade
        self.message("elf/projector/query", "abc-2")
        self.client.publish.assert_called_with("elf/projector/ack", "abc-2:idle", qos=1, retain=False)

    def test_reconnect_reports_actual_state(self):
        for state in ("busy", "idle"):
            self.player.publish_state(state)
            self.player.on_connect(self.client, None, None, 0)
            self.client.publish.assert_called_with("elf/projector/state", state, qos=1, retain=True)

    def test_lost_stop_reconciles_without_replay(self):
        self.player.publish_state("idle")
        self.message("elf/projector/query", "abc-3")
        self.client.publish.assert_called_with("elf/projector/ack", "abc-3:idle", qos=1, retain=False)
        self.assertEqual(self.player.state, "idle")

    def test_retained_commands_do_not_trigger_or_ack(self):
        self.player.publish_state("idle")
        self.client.reset_mock()
        self.message("elf/audio", "stop", True)
        self.message("elf/projector/query", "abc-4", True)
        self.client.publish.assert_not_called()
        self.assertEqual(self.player.state, "idle")

    def test_local_trigger_uses_same_gate(self):
        self.assertFalse(self.player.accept())
        self.player.publish_state("idle")
        self.assertTrue(self.player.accept())
        self.client.publish.assert_called_with("elf/projector/state", "busy", qos=1, retain=True)


if __name__ == "__main__":
    unittest.main()
