"""Checks the picture-to-panel rotation used for landscape touches.

The phone's touch panel always reports in portrait coordinates. This models a
phone physically turned to each interface orientation and verifies that the
quarter turns iDeskRemote picks (app/main.cpp: touch_turns, DeviceSink::touch)
send a point of the picture to the matching point of the panel.

Run: python tests/touch_rotation_tests.py
"""

# iDeskRemote's DeviceSink::touch, by quarter turns.
ROTATE = {
    0: lambda x, y: (x, y),
    1: lambda x, y: (1 - y, x),
    2: lambda x, y: (1 - x, 1 - y),
    3: lambda x, y: (y, 1 - x),
}


def turns_for(orientation: int, landscape_picture: bool) -> int:
    """iDeskRemote's automatic choice (touch_turns)."""
    if landscape_picture:
        return 3 if orientation == 4 else 1
    return 2 if orientation == 2 else 0


def panel_to_picture(orientation: int, px: float, py: float) -> tuple[float, float]:
    """Where a point of the portrait panel appears in the upright picture.

    1 portrait; 2 upside down; 3 landscape with the home side on the right
    (the panel's top edge is on the viewer's left); 4 landscape with the home
    side on the left (the panel's top edge is on the viewer's right).
    """
    if orientation == 1:
        return px, py
    if orientation == 2:
        return 1 - px, 1 - py
    if orientation == 3:  # panel top -> picture left, panel right -> picture top
        return py, 1 - px
    return 1 - py, px     # panel top -> picture right, panel left -> picture top


def main() -> None:
    samples = [(0.1, 0.2), (0.9, 0.2), (0.5, 0.5), (0.25, 0.8), (1.0, 0.0)]
    for orientation in (1, 2, 3, 4):
        landscape = orientation in (3, 4)
        rotate = ROTATE[turns_for(orientation, landscape)]
        for px, py in samples:
            x, y = panel_to_picture(orientation, px, py)   # the user clicks what they see
            got = rotate(x, y)                             # what we send to the panel
            assert abs(got[0] - px) < 1e-9 and abs(got[1] - py) < 1e-9, (orientation, (px, py), got)
    print('touch rotation tests passed')


if __name__ == '__main__':
    main()
