"""Run an IEC 101 test with two real serial endpoints on a virtual cable."""
import os
import pty
import select
import subprocess
import sys
import tty

left, first = pty.openpty()
right, second = pty.openpty()
for fd in (first, second):
    tty.setraw(fd)

args = [sys.argv[1], os.ttyname(first), os.ttyname(second), *sys.argv[2:]]
with subprocess.Popen(args) as child:
    try:
        while child.poll() is None:
            readable, _, _ = select.select([left, right], [], [], 0.05)
            for source in readable:
                destination = right if source == left else left
                data = os.read(source, 4096)
                while data:
                    data = data[os.write(destination, data):]
    finally:
        if child.poll() is None:
            child.kill()
    sys.exit(child.returncode)
