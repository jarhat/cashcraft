"""Shared sky-plaza supply racks and gate blueprints."""

FLOOR = 180
SITES = ((1, 1), (-1, -1), (1, -1), (-1, 1))


def worksite(sx, sz):
    station = (22 * sx, FLOOR + 2, 6 * sz)
    markers = {(23 * sx, FLOOR + 1, 3 * sz): 42, (23 * sx, FLOOR + 1, 9 * sz): 41}
    # Build the columns before the lintel and its stepped crown.
    gate = [(z, h, 46) for h in range(1, 5) for z in (4, 8)]
    gate += [(z, 5, 36) for z in range(4, 9)]
    gate += [(z, 6, 45) for z in range(5, 8)] + [(6, 7, 36)]
    jobs = []
    for i, (z, height, block) in enumerate(gate):
        slot = i if i < 7 else i - 7
        source = ((20 + slot // 5) * sx, FLOOR + (2 if i < 7 else 1), (4 + slot % 5) * sz)
        target = (25 * sx, FLOOR + height, z * sz)
        jobs.append((source, target, block))
    return station, markers, jobs
