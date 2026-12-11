"""MQTT session owned by the player, including live readiness reconciliation."""
import os
import threading


class PlaybackMqtt:
    def __init__(self, client, trigger):
        self.client = client
        self.trigger = trigger
        self.lock = threading.RLock()
        self.closed = False
        self.state = "busy"  # startup is not ready until the loop finishes fading in
        self.topic = os.getenv("TOPIC", "elf/audio")
        self.payload = os.getenv("TRIGGER_PAYLOAD", "stop").encode()
        client.will_set("elf/projector/state", "offline", qos=1, retain=True)
        client.on_connect = self.on_connect
        client.on_message = self.on_message

    def publish_state(self, state):
        with self.lock:
            if self.closed and state != "offline":
                return None
            self.state = state
            return self.client.publish("elf/projector/state", state, qos=1, retain=True)

    def accept(self):
        with self.lock:
            if self.state != "idle":
                return False
            self.publish_state("busy")
            return True

    def on_connect(self, client, userdata, flags, rc):
        if rc != 0 or self.closed:
            return
        with self.lock:
            client.subscribe([(self.topic, 1), ("elf/projector/query", 1)])
            self.publish_state(self.state)

    def on_message(self, client, userdata, msg):
        if msg.retain:
            return
        if msg.topic == self.topic and msg.payload == self.payload:
            # Accept synchronously before processing the next query on this connection.
            self.trigger()
        elif msg.topic == "elf/projector/query":
            token = msg.payload.decode("ascii", errors="ignore")
            if not token or len(token) > 64 or any(c not in "0123456789abcdef-" for c in token):
                return
            with self.lock:
                client.publish("elf/projector/ack", token + ":" + self.state, qos=1, retain=False)

    def close(self):
        with self.lock:
            self.closed = True
            info = self.publish_state("offline")
        try:
            info.wait_for_publish(timeout=2)
        except RuntimeError:
            pass  # disconnected: the broker's Last Will covers this path
        self.client.disconnect()
        self.client.loop_stop()
