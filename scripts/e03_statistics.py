"""Shared arithmetic and strict CSV reading for E03 diagnostics."""

import csv
from fractions import Fraction
from statistics import mean


MASK = (1 << 64) - 1
STRIDE = 0x9E3779B97F4A7C15


def require(condition, description):
    if not condition:
        raise ValueError(description)


def iter_rows(path):
    with path.open(newline="") as stream:
        table = csv.DictReader(stream)
        fields = table.fieldnames
        require(fields is not None and len(fields) == len(set(fields)), f"invalid header in {path}")
        for row in table:
            require(None not in row and None not in row.values(), f"malformed row in {path}")
            yield row


def rows(path):
    return list(iter_rows(path))


def index_rows(records, columns):
    indexed = {tuple(row[k] for k in columns): row for row in records}
    require(len(indexed) == len(records), f"duplicate row for {columns}")
    return indexed


def mix(word):
    word &= MASK
    word = ((word ^ (word >> 30)) * 0xBF58476D1CE4E5B9) & MASK
    word = ((word ^ (word >> 27)) * 0x94D049BB133111EB) & MASK
    return word ^ (word >> 31)


def resamples(count):
    state = 0x4530332D50414952
    threshold = (1 << 64) % count

    def draw():
        nonlocal state
        while True:
            state = (state + STRIDE) & MASK
            word = mix(state)
            if word >= threshold:
                return word % count

    return [tuple(draw() for _ in range(count)) for _ in range(10000)]


def percentile_bounds(values, sample_indices):
    if len(values) < 2:
        return None
    boot = sorted(mean(values[i] for i in sample) for sample in sample_indices)

    def percentile(q):
        index = q * (len(boot) - 1)
        left = int(index)
        right = min(left + 1, len(boot) - 1)
        return boot[left] + (index - left) * (boot[right] - boot[left])

    return percentile(Fraction(1, 40)), percentile(Fraction(39, 40))


def interval(values, sample_indices):
    bounds = percentile_bounds(values, sample_indices)
    return f"[{pp(bounds[0])}, {pp(bounds[1])}]" if bounds else "—"


def pp(value):
    return f"{float(value * 100):+.2f}"
