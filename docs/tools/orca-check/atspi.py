"""Read Folio's accessibility tree over AT-SPI for the Orca check.

Commands:
  wait-app SECONDS        wait until Folio is on the accessibility bus
  wait-name NAME SECONDS  wait until a showing object is called NAME, then print its role
  wait-gone NAME SECONDS  wait until no showing object is called NAME
  value NAME              print the value of the spin button called NAME
  press NAME              run the default action of the object called NAME
  headings                print the role, level and name of each showing heading
"""

import sys
import time

import gi

gi.require_version("Atspi", "2.0")
from gi.repository import Atspi  # noqa: E402

APP = "Joplin Folio"


def application():
    desktop = Atspi.get_desktop(0)
    for i in range(desktop.get_child_count()):
        app = desktop.get_child_at_index(i)
        if app is not None and app.get_name() == APP:
            return app
    return None


def walk(node, depth=0):
    if node is None or depth > 60:
        return
    yield node
    for i in range(node.get_child_count()):
        yield from walk(node.get_child_at_index(i), depth + 1)


def showing(node):
    return node.get_state_set().contains(Atspi.StateType.SHOWING)


def lookup(name, role=None):
    for node in walk(application()):
        if node.get_name() == name and showing(node) and role in (None, node.get_role()):
            return node
    return None


def find(name, role=None):
    node = lookup(name, role)
    if node is None:
        sys.exit(f"No showing object is called {name!r}.")
    return node


def wait_for(predicate, seconds, failure):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        result = predicate()
        if result:
            return result
        time.sleep(0.1)
    sys.exit(failure)


def value_of(node):
    """Return the number a spin button shows, from its value or its text field."""
    for candidate in walk(node):
        value = candidate.get_value_iface()
        if value is not None:
            return int(value.get_current_value())
        if candidate.get_text_iface() is not None:
            digits = Atspi.Text.get_text(candidate, 0, Atspi.Text.get_character_count(candidate)).strip()
            if digits.isdigit():
                return int(digits)
    return None


def heading_level(node):
    attributes = node.get_attributes() or {}
    return attributes.get("level", "")


def main(argv):
    command = argv[1] if len(argv) > 1 else ""
    if command == "wait-app" and len(argv) == 3:
        deadline = time.monotonic() + float(argv[2])
        while time.monotonic() < deadline:
            if application() is not None:
                return 0
            time.sleep(0.2)
        sys.exit(f"{APP} did not appear on the accessibility bus.")
    if command == "wait-name" and len(argv) == 4:
        node = wait_for(lambda: lookup(argv[2]), float(argv[3]), f"{argv[2]!r} did not appear.")
        print(f"{node.get_role_name()}\t{node.get_name()}")
        return 0
    if command == "wait-gone" and len(argv) == 4:
        wait_for(lambda: lookup(argv[2]) is None, float(argv[3]), f"{argv[2]!r} did not close.")
        return 0
    if command == "value" and len(argv) == 3:
        node = find(argv[2], Atspi.Role.SPIN_BUTTON)
        value = value_of(node)
        if value is None:
            tree = "; ".join(f"{n.get_role_name()} {n.get_name()!r} {n.get_interfaces()}" for n in walk(node))
            sys.exit(f"{argv[2]!r} has no value: {tree}")
        print(value)
        return 0
    if command == "press" and len(argv) == 3:
        action = find(argv[2]).get_action_iface()
        if action is None or not action.do_action(0):
            sys.exit(f"Could not press {argv[2]!r}.")
        return 0
    if command == "headings" and len(argv) == 2:
        for node in walk(application()):
            if node.get_role() == Atspi.Role.HEADING and showing(node):
                print(f"heading\t{heading_level(node)}\t{node.get_name()}")
        return 0
    sys.exit(__doc__)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
