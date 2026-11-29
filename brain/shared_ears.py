"""Two HALs with open microphones in one room both catch what Dave says. Only one is told.

Each sends its recording to be checked for "Hey HAL" (/hear?wake=1). The first to arrive is told
what was said; another HAL whose recording of the same words arrives a moment either side is
told nothing, and goes on being told nothing for a few seconds, so that the question which
follows a bare "Hey HAL" goes to the HAL who answered the call. A HAL who has been called, and
says so (follow=1), is always told.

Nothing said is kept beyond the last few words of the latest recording, and those only for
these few seconds, in memory.
"""
import dataclasses
import re
import threading

WINDOW = 3.0   # seconds between two recordings arriving that can be the same words
HUSH = 10.0    # how long the HAL who was second then hears nothing (a call is followed within 8 s)
_WORD = re.compile(r"[a-z0-9']+")


def _words(heard: str) -> frozenset:
    return frozenset(_WORD.findall(heard.lower()))


def same_words(a: str, b: str) -> bool:
    """Two microphones' versions of one remark: mostly the same words, or both only a word or
    three (a bare call, which the recogniser spells differently each time)."""
    one, two = _words(a), _words(b)
    if len(one) <= 3 and len(two) <= 3:
        return True
    return len(one & two) * 5 >= len(one | two) * 2  # two fifths of the words in common


@dataclasses.dataclass
class _Told:
    listener: str
    arrived: float
    heard: str


class SharedEars:
    def __init__(self):
        self._lock = threading.Lock()
        self._told: _Told | None = None
        self._hushed: dict[str, float] = {}  # listener -> until when

    def settle(self, listener: str, arrived: float, heard: str, follow: bool = False) -> str:
        """`heard` as `listener` is to be told it: unchanged, or "" when another HAL was told
        these words first. `arrived`: when his recording came in (a steady clock, in seconds).
        `follow`: he was called by name and this is what came next."""
        if not heard or not listener:
            return heard
        with self._lock:
            if not follow:
                if arrived < self._hushed.get(listener, 0.0):
                    return ""
                told = self._told
                if (told is not None and told.listener != listener and abs(arrived - told.arrived) <= WINDOW
                        and same_words(heard, told.heard)):
                    self._hushed[listener] = arrived + HUSH
                    return ""
            self._hushed.pop(listener, None)
            self._told = _Told(listener, arrived, heard)
            return heard
