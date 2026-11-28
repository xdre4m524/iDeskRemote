"""Stand-in for the HID bridge, used by bridge_smoke to test the app's pipe protocol.

Speaks the real bridge's stdin/stdout framing, validates every frame with the
upstream bridge's own decoders, and records what it received. No device access.

Environment: IDESK_UPSTREAM_TOOLS = upstream/tools directory,
             IDESK_FAKE_OUT = file that receives one JSON line per frame.
"""
import json
import os
import struct
import sys

sys.path.insert(0, os.environ['IDESK_UPSTREAM_TOOLS'])
import usb_touch_bridge as upstream  # noqa: E402  (pure validators only)

DECODERS = {
    'touch_batch': upstream.decode_touch_batch,
    'keyboard_batch': upstream.decode_keyboard_batch,
    'button_event': upstream.decode_button_event,
}


def emit(event):
    sys.stdout.write(json.dumps(event) + '\n')
    sys.stdout.flush()


def read_exactly(stream, size):
    data = b''
    while len(data) < size:
        chunk = stream.read(size - len(data))
        if not chunk:
            return None
        data += chunk
    return data


def main():
    stdin = sys.stdin.buffer
    emit({'event': 'status', 'code': 'connecting_device', 'message': 'fake'})
    # Start-up endings used to test probe_bridge_start().
    mode = os.environ.get('IDESK_FAKE_MODE')
    if mode == 'reveal':  # Developer Mode off: the real bridge reveals the switch and leaves
        emit({'event': 'user_action_required', 'code': 'developer_mode_revealed', 'message': 'fake'})
        return
    if mode == 'hang':    # never reaches a decisive event; leaves when its input closes
        stdin.read()
        return
    emit({'event': 'orientation', 'value': 3})
    emit({'event': 'ready', 'protocol': 2, 'gateOpen': True, 'authMode': 'direct', 'transport': 'usb'})
    with open(os.environ['IDESK_FAKE_OUT'], 'w', encoding='utf-8') as out:
        while True:
            header = read_exactly(stdin, 4)
            if header is None:
                break
            payload = read_exactly(stdin, struct.unpack('<I', header)[0])
            if payload is None:
                out.write('TRUNCATED\n')
                break
            try:
                frame = json.loads(payload)
                DECODERS[frame['kind']](frame)
                out.write(json.dumps(frame) + '\n')
            except Exception as error:  # noqa: BLE001
                out.write(f'INVALID {type(error).__name__}: {error} :: {payload!r}\n')
            out.flush()
        out.write('EOF\n')


if __name__ == '__main__':
    main()
