#!/usr/bin/env python3

from pathlib import PurePath
import errno
import json
import os
import shlex
import shutil
import subprocess
import sys

def destdir_join(d1: str, d2: str) -> str:
    if not d1:
        return d2
    # c:\destdir + c:\prefix must produce c:\destdir\prefix
    return str(PurePath(d1, *PurePath(d2).parts[1:]))

# Windows lets only administrators, and users in Developer Mode, make symbolic
# links.
ERROR_PRIVILEGE_NOT_HELD = 1314

def needs_copy(e: BaseException, dest: str) -> bool:
    if os.name != 'nt' or not isinstance(e, OSError):
        return False
    # An existing file that is no link is the copy of an earlier run, and the
    # source may have changed since.
    return (e.winerror == ERROR_PRIVILEGE_NOT_HELD or
            (e.errno == errno.EEXIST and not os.path.islink(dest)))

def copy(source: str, dest: str) -> None:
    if os.path.isdir(source):
        shutil.copytree(source, dest, dirs_exist_ok=True)
    elif os.path.exists(source):
        shutil.copy2(source, dest)
    # else it is not built yet, which a link would not mind

copied = False
introspect = os.environ.get('MESONINTROSPECT')
out = subprocess.run([*shlex.split(introspect), '--installed'],
                     stdout=subprocess.PIPE, check=True).stdout
for source, dest in json.loads(out).items():
    bundle_dest = destdir_join('qemu-bundle', dest)
    path = os.path.dirname(bundle_dest)
    try:
        os.makedirs(path, exist_ok=True)
    except BaseException as e:
        print(f'error making directory {path}', file=sys.stderr)
        raise e
    try:
        os.symlink(source, bundle_dest)
    except BaseException as e:
        if needs_copy(e, bundle_dest):
            copy(source, bundle_dest)
            copied = True
        elif not isinstance(e, OSError) or e.errno != errno.EEXIST:
            print(f'error making symbolic link {dest}', file=sys.stderr)
            raise e

if copied:
    print('qemu-bundle holds copies, not symbolic links: enable Developer Mode '
          'for links that follow changes in the source tree')
