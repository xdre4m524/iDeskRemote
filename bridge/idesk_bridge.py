"""iDeskRemote's entry point for the upstream HID bridge.

Runs upstream/tools/usb_touch_bridge.py unchanged, with two adjustments that
matter for an input-only, low-latency client:

* The upstream bridge reads the phone's clipboard every 0.8 s and reports its
  text to the host. iDeskRemote has no clipboard feature, so that polling is
  switched off: it would put private text on our pipe and share the HID
  connection's event loop with input.
* Touch frames are timed from the moment the app queued them to the moment the
  HID report was written to the device tunnel; a summary goes to stderr
  (dist/bridge.log) so input latency can be read instead of guessed.
* The phone's interface orientation is reported to the app as
  {"event": "orientation", "value": 1..4}. Touch reports use the panel's own
  portrait coordinates, so the app must know which way a landscape picture is
  turned to place touches. (Upstream only watches orientation on one foldable
  model and otherwise leaves this to a manual setting.)
"""
import asyncio
import logging
import os
import statistics
import sys
import time

TOOLS = os.environ.get('IDESK_UPSTREAM_TOOLS') or os.path.join(
    os.path.dirname(os.path.abspath(__file__)), '..', 'upstream', 'tools')
sys.path.insert(0, os.path.abspath(TOOLS))

import usb_touch_bridge as upstream  # noqa: E402

log = logging.getLogger('idesk.bridge')
SUMMARY_EVERY = 240  # touch frames per latency line


async def _no_clipboard_poll(self) -> None:
    await asyncio.Event().wait()  # idle until the session cancels the task


class _TouchTiming:
    def __init__(self) -> None:
        self.samples: list[float] = []

    def add(self, queued_ns: object) -> None:
        if not isinstance(queued_ns, int):
            return
        # The app stamps frames with the same monotonic counter Python uses.
        elapsed_ms = (time.perf_counter_ns() - queued_ns) / 1e6
        if not 0 <= elapsed_ms < 5000:
            return  # clocks not comparable on this machine; do not report nonsense
        self.samples.append(elapsed_ms)
        if len(self.samples) >= SUMMARY_EVERY:
            ordered = sorted(self.samples)
            log.info('touch_latency_ms frames=%d median=%.2f p95=%.2f max=%.2f',
                     len(ordered), statistics.median(ordered),
                     ordered[int(len(ordered) * 0.95)], ordered[-1])
            self.samples.clear()


_timing = _TouchTiming()
_apply_frame = upstream.TouchSession._apply_frame


async def _timed_apply_frame(self, sm, frame, points) -> None:
    await _apply_frame(self, sm, frame, points)
    _timing.add(frame.get('timestampNs'))


ORIENTATION_POLL_SECONDS = 0.25


async def _close_quietly(service) -> None:
    if service is None:
        return
    try:
        await asyncio.wait_for(service.close(), 2)
    except Exception:  # noqa: BLE001 - a dead connection is already closed
        pass


async def _report_orientation(self) -> None:
    """Poll SpringBoard's interface orientation and tell the app when it changes."""
    from pymobiledevice3.services.springboard import SpringBoardServicesService

    reported = None
    failure_logged = False
    while True:
        lockdown = springboard = None
        try:
            services = (getattr(self.rsd, 'peer_info', None) or {}).get('Services', {})
            if SpringBoardServicesService.RSD_SERVICE_NAME not in services and self.udid:
                # Not offered through the tunnel: use the classic lockdown service.
                lockdown = await asyncio.wait_for(upstream.create_using_usbmux(
                    serial=self.udid, connection_type='USB', autopair=False), 3)
            springboard = SpringBoardServicesService(lockdown or self.rsd)
            await asyncio.wait_for(springboard.__aenter__(), 3)
            while True:
                value = int(await asyncio.wait_for(springboard.get_interface_orientation(), 1))
                failure_logged = False
                if value != reported:
                    reported = value
                    log.info('interface_orientation=%d', value)
                    await self.ipc.emit({'event': 'orientation', 'value': value})
                await asyncio.sleep(ORIENTATION_POLL_SECONDS)
        except asyncio.CancelledError:
            await _close_quietly(springboard)
            await _close_quietly(lockdown)
            raise
        except Exception as error:  # noqa: BLE001 - retry; the app keeps the last value
            if not failure_logged:  # once per outage, not once per retry
                log.info('interface orientation unavailable: %s', type(error).__name__)
                failure_logged = True
        await _close_quietly(springboard)
        await _close_quietly(lockdown)
        await asyncio.sleep(1)


_serve = upstream.TouchSession._serve


async def _serve_with_orientation(self) -> None:
    reporter = asyncio.create_task(_report_orientation(self), name='idesk-orientation')
    try:
        await _serve(self)
    finally:
        reporter.cancel()
        await asyncio.gather(reporter, return_exceptions=True)


upstream.TouchSession._poll_device_pasteboard = _no_clipboard_poll
upstream.TouchSession._apply_frame = _timed_apply_frame
upstream.TouchSession._serve = _serve_with_orientation

if __name__ == '__main__':
    raise SystemExit(upstream.main())
