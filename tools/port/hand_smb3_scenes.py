"""What else tools.port.hand_smb3 plays: python3 -m tools.port.hand_smb3 usa --scenes [NAME]

The scenes of tools.port.scenes (ending, two players, battle game), and the title screen with its show."""

import random

from tools.port.compare import TITLE
from tools.port.scenes import RIGHT, Scene, scenes


class Alone(Scene):
    """A scene without the emulator beside it."""

    def __init__(self, test, name, seed):       # pylint: disable=super-init-not-called
        self.run_, self.name, self.stop = test.run, name, ""
        self.rnd = random.Random("%s %d" % (name, seed))

    def poke(self, **bytes_):
        for a, v in bytes_.items():
            self.run_.port.wram[int(a[1:], 16)] = v

    def peek(self, a):
        return self.run_.port.wram[a]

    def step(self, one="", two=""):
        self.stop = self.stop or self.run_.step(one, two)

    def shot(self):
        pass


def title(s):
    """Nobody presses anything on the title screen; then every line of its menu is looked at."""
    s.run(TITLE + RIGHT * 3 + "start*4 -*176 start*4 -*5000 start*4 -*300")
    s.run("down*4 -*30 " * 4 + "up*4 -*30 " * 3)


def play(test, name, go, seed):
    s = Alone(test, name, seed)
    go(s)
    return test.finish(name, s.stop)


def jobs(test, only, seed):
    todo = {k: go for k, go in scenes().items() if k.startswith("smb3")}
    todo["smb3 title"] = title
    return [lambda k=k, go=go: play(test, k, go, seed) for k, go in todo.items() if only in k]
