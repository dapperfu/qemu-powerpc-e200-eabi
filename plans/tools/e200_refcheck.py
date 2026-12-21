#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""
Check the reference traceability of the e200 microcontroller expansion.

This file belongs to the e200 fork of QEMU and is not an upstream QEMU
file.

A pass establishes only that citations resolve: that a document ID names
a row of plans/e200/reference-manifest.tsv, that the revision agrees and
that the files are the ones the manifest recorded. It does not establish
that a citation is semantically correct, that the cited page says what
the code does, or that the code is right. That stays a review activity
(plans/computer_add_more_chips.md section 18).

Subcommands:

  manifest
      Hash every row of the manifest against e200_references/: the file
      exists and its size and SHA-256 match. Files in the submodule that
      the manifest does not list are reported too.

  source [PATH...]
      Find the citations in source files (brief section 7.1):
      "Reference Part Number:" blocks with "Revision:", "Reference:"
      lines, "References:" blocks, and a document ID followed by Rev.,
      p., Table, Figure, Section, chapter or a section number such
      as 10.6.7. Each ID must resolve to exactly one manifest row
      whose disposition is APPLICABLE or CONFLICTING, and the cited
      revision must be that row's. Without
      PATHs, the e200 fork's files under target/ppc, hw, include and
      tests are read: those that say "e200 fork" and those whose names
      contain e200, vle, mpc5, spc5 or devkit.

  commit RANGE
      For each commit of RANGE (git rev-list syntax), resolve the
      citations of the message (References: blocks with Document: and
      Revision: lines, Reference: trailers, and the forms above) the
      same way, and apply the double-reference rule: the IDs cited in
      the lines the commit adds outside plans/ and reference/ must be
      cited in the message, and the other way round. Fixes: trailers
      must name a commit that git rev-parse finds, with its subject
      quoted exactly. Wrong trailers that plans/e200/commit-errata.md
      already corrects are reported as known exceptions.

Findings are errors or warnings. Errors: an ID that is not in the
manifest, a revision that is not the manifest's, an ID that matches
more than one citable row, a manifest mismatch, a Fixes: trailer that
does not resolve or whose subject differs, a broken double reference.
Warnings: a citation without a revision, a citation of a SUPERSEDED,
RELATED, INCOMPLETE or UNRELATED document (allowed only to note a
difference), a legacy "reference/..." path citation. The exit status is
1 on any error, or on any warning with --strict, else 0.

Usage, from the top of the checkout:

  plans/tools/e200_refcheck.py manifest
  plans/tools/e200_refcheck.py source
  plans/tools/e200_refcheck.py source hw/timer/mpc5744p_flexpwm.c
  plans/tools/e200_refcheck.py commit ec1e5b3cea..HEAD
  plans/tools/e200_refcheck.py --strict source

In a worktree whose e200_references submodule is not checked out, the
main checkout's copy is used and a note says so; --references DIR names
another copy.
"""

import argparse
import csv
import hashlib
import os
import re
import subprocess
import sys

MANIFEST = 'plans/e200/reference-manifest.tsv'
ERRATA = 'plans/e200/commit-errata.md'
CITABLE = ('APPLICABLE', 'CONFLICTING')
SOURCE_DIRS = ('target/ppc', 'hw', 'include', 'tests')
SOURCE_NAMES = re.compile(r'e200|vle|mpc5|spc5|devkit', re.I)
NOT_SOURCE = ('plans/', 'reference/', 'e200_references')

# A token that looks like a document ID: a letter first, a digit in it
ID = r'[A-Za-z][A-Za-z0-9_-]*\d[A-Za-z0-9_-]*'
# Shapes that are document IDs even when the manifest has no such row
ID_SHAPE = re.compile(r'^(?:AN\d{4,5}|EB\d{3}|RM\d{4}|UM\d{4}|PM\d{4}|'
                      r'DS\d{5}|SCH-\d+|\w+(?:RM|RMAD\d*|PIM|PEM|UG|DS))$')
REV = r'Rev(?:ision)?\.?:?\s*([A-Za-z0-9][A-Za-z0-9.]*)'
LOCATOR = (r'(?:Rev(?:ision)?\b|p\.|pp\.|Table|Figure|Section|chapter|ch\.|'
           r'\d+\.\d)')

COMMENT = re.compile(r'^\s*(?:/\*+|\*+/?|//+|#+)?\s?')
REF_LINE = re.compile(r'(?<![\w-])Reference:\s*(\S+)(.*)')
REF_PN = re.compile(r'Reference Part Number:\s*(\S+)')
REF_BLOCK = re.compile(r'(?<![\w-])References:\s*$')
DOCUMENT = re.compile(r'^\s*Document:\s*(\S+)')
REVISION = re.compile(r'^\s*Revision:\s*(\S+)')
FREE = re.compile(r'(?<![\w/.-])(' + ID + r'),?\s+(?=' + LOCATOR + ')')
FOLLOW_REV = re.compile(r',?\s*' + REV)
LEGACY = re.compile(r'(?<![\w/.-])reference/[^\s;,)]*')
FIXES = re.compile(r'^Fixes:\s*([0-9A-Fa-f]+)\s*(?:\("(.*)"\))?\s*$')


def die(why):
    sys.exit('e200_refcheck.py: ' + why)


def git(*args, check=True):
    p = subprocess.run(('git',) + args, stdout=subprocess.PIPE,
                       stderr=subprocess.DEVNULL, universal_newlines=True)
    if check and p.returncode:
        die('git %s failed' % ' '.join(args))
    return p.stdout if p.returncode == 0 else None


class Report:
    def __init__(self, strict):
        self.strict = strict
        self.errors = 0
        self.warnings = 0
        self.notes = 0

    def error(self, where, what):
        self.errors += 1
        print('%s: error: %s' % (where, what))

    def warning(self, where, what):
        self.warnings += 1
        print('%s: warning: %s' % (where, what))

    def note(self, where, what):
        self.notes += 1
        print('%s: note: %s' % (where, what))

    def finish(self, what):
        print('%s: %d errors, %d warnings, %d notes'
              % (what, self.errors, self.warnings, self.notes))
        return 1 if self.errors or (self.strict and self.warnings) else 0


def read_manifest():
    with open(MANIFEST, encoding='utf-8', newline='') as f:
        rows = list(csv.DictReader(f, delimiter='\t',
                                   quoting=csv.QUOTE_NONE))
    for col in ('path', 'sha256', 'bytes', 'doc_id', 'revision',
                'disposition'):
        if rows and col not in rows[0]:
            die('%s: no column "%s"' % (MANIFEST, col))
    return rows


def norm_rev(text):
    """'2.1 (RM Rev 2 + Addendum Rev 3)' -> '2.1'; 'Rev. 7.1.' -> '7.1'"""
    text = text.split('(')[0].strip()
    text = re.sub(r'^Rev(?:ision)?\.?\s*', '', text, flags=re.I)
    return text.rstrip('.,;:').lower()


class Resolver:
    def __init__(self, rows):
        self.by_id = {}
        for r in rows:
            if r['doc_id']:
                self.by_id.setdefault(r['doc_id'], []).append(r)

    def is_id(self, token):
        return token in self.by_id or bool(ID_SHAPE.match(token))

    def resolve(self, doc, rev):
        """Return (row, problems): problems are (level, text) pairs."""
        rows = self.by_id.get(doc)
        if not rows:
            return None, [('error', '%s: not in the manifest' % doc)]
        if rev:
            rows = [r for r in rows if norm_rev(r['revision']) ==
                    norm_rev(rev)]
            if not rows:
                have = sorted({r['revision'] for r in self.by_id[doc]})
                return None, [('error', '%s Rev. %s: the manifest has %s'
                               % (doc, rev, ', '.join(
                                   repr(h) for h in have)))]
        citable = [r for r in rows if r['disposition'] in CITABLE]
        problems = []
        if not rev:
            problems.append(('warning', '%s: no revision cited' % doc))
        if len(citable) > 1:
            problems.append(('error', '%s%s: matches %d citable rows; '
                             'cite the revision' % (
                                 doc, ' Rev. ' + rev if rev else '',
                                 len(citable))))
            return None, problems
        if not citable:
            disp = '/'.join(sorted({r['disposition'] for r in rows}))
            problems.append(('warning', '%s%s is %s: cite it only to note '
                             'a difference' % (
                                 doc, ' Rev. ' + rev if rev else '', disp)))
            return rows[0], problems
        return citable[0], problems


def citations(lines, resolver):
    """Yield (index, doc_id, revision or None) for each citation."""
    text = [COMMENT.sub('', line, count=1) for line in lines]
    block = None
    for i, line in enumerate(text):
        m = REF_PN.search(line)
        if m:
            rev = None
            for j in range(i + 1, min(i + 8, len(text))):
                r = REVISION.match(text[j])
                if r:
                    rev = r.group(1)
                    break
            yield i, m.group(1).rstrip(',.;:'), rev
            continue
        m = DOCUMENT.match(line)
        if m:
            rev = None
            for j in range(i + 1, min(i + 6, len(text))):
                if DOCUMENT.match(text[j]):
                    break
                r = REVISION.match(text[j])
                if r:
                    rev = r.group(1)
                    break
            yield i, m.group(1).rstrip(',.;:'), rev
            continue
        if REF_BLOCK.search(line):
            block = None
            continue
        if block is not None or (i and REF_BLOCK.search(text[i - 1])):
            indent = len(line) - len(line.lstrip())
            if line.strip() and (block is None or indent >= block) \
                    and indent > 0 and not REVISION.match(line):
                block = indent
                tok = line.split()[0].rstrip(',.;:')
                if not tok.endswith(':'):
                    rest = line.split(None, 1)[1] if ' ' in line.strip() \
                        else ''
                    r = re.match(r',?\s*' + REV, rest) or \
                        re.search(REV, rest)
                    yield i, tok, r.group(1).rstrip('.,;:') if r else None
                    continue
            else:
                block = None
        m = REF_LINE.search(line)
        if m:
            tok = m.group(1).rstrip(',.;:')
            if not tok.startswith(('reference/', 'http')) and \
                    '/' not in tok and tok[:1].isalnum():
                r = FOLLOW_REV.match(m.group(2))
                yield i, tok, r.group(1).rstrip('.,;:') if r else None
                rest_from = m.end(1)
            else:
                rest_from = len(line)
            scan = line[rest_from:]
        else:
            scan = line
        for m in FREE.finditer(scan):
            tok = m.group(1)
            if not resolver.is_id(tok):
                continue
            r = FOLLOW_REV.match(scan, m.end(1))
            yield i, tok, r.group(1).rstrip('.,;:') if r else None


def check_citations(where, lines, resolver, rep, legacy_counts=None,
                    msg=False):
    """Check every citation in lines; return the set of IDs cited."""
    ids = set()
    for i, doc, rev in citations(lines, resolver):
        ids.add(doc)
        row, problems = resolver.resolve(doc, rev)
        for level, text in problems:
            if level == 'error' and msg and 'not in the manifest' in text \
                    and not resolver.is_id(doc):
                continue
            getattr(rep, level)(where(i), text)
    for i, line in enumerate(lines):
        for m in LEGACY.finditer(line):
            if legacy_counts is not None:
                legacy_counts[m.group(0)] = legacy_counts.get(
                    m.group(0), 0) + 1
            rep.warning(where(i), 'legacy path citation %s: cite the '
                        'manifest document ID' % m.group(0))
    return ids


def references_dir(arg):
    if arg:
        return arg
    here = os.path.join(git('rev-parse', '--show-toplevel').strip(),
                        'e200_references')
    if os.path.isdir(here) and os.listdir(here):
        return here
    common = git('rev-parse', '--path-format=absolute',
                 '--git-common-dir').strip()
    main = os.path.join(os.path.dirname(common), 'e200_references')
    if os.path.isdir(main) and os.listdir(main):
        print('note: e200_references is not checked out here; using %s'
              % main)
        return main
    die('e200_references is not checked out; use --references DIR')


def cmd_manifest(args, rep):
    refs = references_dir(args.references)
    want = (git('ls-tree', 'HEAD', 'e200_references', check=False) or
            '').split()
    have = git('-C', refs, 'rev-parse', 'HEAD', check=False)
    if len(want) > 2 and have and have.strip() != want[2]:
        rep.warning(refs, 'checked out at %s, the tree records %s'
                    % (have.strip()[:12], want[2][:12]))
    rows = read_manifest()
    seen = set()
    for n, r in enumerate(rows, 2):
        where = '%s:%d' % (MANIFEST, n)
        path = r['path']
        if path in seen:
            rep.error(where, '%s: listed twice' % path)
        seen.add(path)
        if os.path.isabs(path) or '..' in path.split('/'):
            rep.error(where, '%s: not a path inside the submodule' % path)
            continue
        full = os.path.join(refs, path)
        if not os.path.isfile(full):
            rep.error(where, '%s: no such file' % path)
            continue
        size = os.path.getsize(full)
        if str(size) != r['bytes']:
            rep.error(where, '%s: %d bytes, the manifest has %s'
                      % (path, size, r['bytes']))
        h = hashlib.sha256()
        with open(full, 'rb') as f:
            for chunk in iter(lambda: f.read(1 << 20), b''):
                h.update(chunk)
        if h.hexdigest() != r['sha256']:
            rep.error(where, '%s: SHA-256 %s, the manifest has %s'
                      % (path, h.hexdigest(), r['sha256']))
    extra = 0
    for top, dirs, files in os.walk(refs):
        dirs[:] = sorted(d for d in dirs if d != '.git')
        for name in sorted(files):
            path = os.path.relpath(os.path.join(top, name), refs)
            path = path.replace(os.sep, '/')
            if path in seen:
                continue
            if name.startswith('.git'):
                # .git, .gitattributes, .gitignore: git metadata, not
                # reference documents
                rep.note(refs, '%s: git metadata, not checked' % path)
            else:
                extra += 1
                rep.error(refs, '%s: not in the manifest' % path)
    print('%d manifest rows, %d files not in the manifest'
          % (len(rows), extra))
    return rep.finish('manifest')


def default_sources():
    marked = (git('grep', '-l', '-I', 'e200 fork', '--', *SOURCE_DIRS,
                  check=False) or '').split('\n')
    named = [p for p in git('ls-files', '--', *SOURCE_DIRS).split('\n')
             if SOURCE_NAMES.search(os.path.basename(p)) or
             p.startswith('tests/e200/')]
    return sorted({p for p in marked + named if p and os.path.isfile(p)})


def read_lines(path):
    with open(path, 'rb') as f:
        data = f.read()
    if b'\0' in data[:8192]:
        return None
    return data.decode('utf-8', 'replace').split('\n')


def cmd_source(args, rep):
    resolver = Resolver(read_manifest())
    paths = args.paths or default_sources()
    legacy = {}
    count = 0
    for path in paths:
        lines = read_lines(path)
        if lines is None:
            continue
        before = sum(legacy.values())
        ids = check_citations(lambda i: '%s:%d' % (path, i + 1), lines,
                              resolver, rep, legacy)
        if ids or sum(legacy.values()) > before:
            count += 1
    print('%d files read, %d with citations; legacy path citations: %d'
          % (len(paths), count, sum(legacy.values())))
    for path, n in sorted(legacy.items()):
        print('  %4d  %s' % (n, path))
    return rep.finish('source')


def read_errata():
    """Return {(commit prefix, field, as committed): correct}"""
    known = {}
    if not os.path.isfile(ERRATA):
        return known
    with open(ERRATA, encoding='utf-8') as f:
        for line in f:
            cols = [c.strip() for c in line.strip().strip('|').split('|')]
            if len(cols) < 4 or not cols[0].startswith('`'):
                continue
            tick = [re.findall(r'`([^`]*)`', c) for c in cols[:4]]
            if all(tick):
                known[(tick[0][0], tick[1][0], tick[2][0])] = tick[3][0]
    return known


def check_fixes(sha, where, msg, errata, rep):
    for line in msg:
        m = FIXES.match(line)
        if not m:
            continue
        ref, subject = m.group(1), m.group(2)
        known = [v for (c, f, a), v in errata.items()
                 if sha.startswith(c) and f == 'Fixes:' and a == ref]
        full = git('rev-parse', '-q', '--verify', ref + '^{commit}',
                   check=False)
        problem = None
        if len(ref) < 12:
            rep.warning(where, 'Fixes: %s is shorter than 12 digits' % ref)
        if not full:
            problem = 'Fixes: %s does not name a commit' % ref
        elif subject is None:
            problem = 'Fixes: %s has no quoted subject' % ref
        else:
            real = git('log', '-1', '--format=%s', full.strip()).strip()
            if real != subject:
                problem = 'Fixes: %s quotes "%s", the subject is "%s"' % (
                    ref, subject, real)
        if problem and known:
            fixed = known[0]
            good = git('rev-parse', '-q', '--verify',
                       fixed + '^{commit}', check=False)
            if not good:
                rep.error(where, '%s; %s corrects it to %s, which does '
                          'not name a commit either' % (problem, ERRATA,
                                                        fixed))
            elif subject is not None and git(
                    'log', '-1', '--format=%s', good.strip()).strip() != \
                    subject:
                rep.error(where, '%s; %s corrects it to %s, whose subject '
                          'is not "%s"' % (problem, ERRATA, fixed, subject))
            else:
                rep.note(where, '%s; known exception, corrected to %s '
                         'in %s' % (problem, fixed, ERRATA))
        elif problem:
            rep.error(where, problem)


def added_source_lines(sha):
    """Return {path: [hunks of added lines]} outside plans/ and reference/"""
    out = {}
    path = None
    hunk = None
    diff = git('show', '--format=', '--unified=0', '--no-renames',
               '--no-ext-diff', sha)
    for line in diff.split('\n'):
        if line.startswith('+++ '):
            path = line[6:] if line.startswith('+++ b/') else None
            if path and path.startswith(NOT_SOURCE):
                path = None
            hunk = None
        elif line.startswith('@@'):
            hunk = None
        elif path and line.startswith('+'):
            if hunk is None:
                hunk = []
                out.setdefault(path, []).append(hunk)
            hunk.append(line[1:])
        elif not line.startswith('\\'):
            hunk = None
    return out


def cmd_commit(args, rep):
    resolver = Resolver(read_manifest())
    errata = read_errata()
    shas = git('rev-list', '--reverse', '--no-merges', args.range).split()
    for sha in shas:
        short = git('rev-parse', '--short=12', sha).strip()
        subject = git('log', '-1', '--format=%s', sha).strip()
        msg = git('log', '-1', '--format=%B', sha).split('\n')
        print('%s %s' % (short, subject))
        where = lambda i, s=short: '%s: message line %d' % (s, i + 1)
        msg_ids = check_citations(where, msg, resolver, rep, msg=True)
        check_fixes(sha, short, msg, errata, rep)
        src = added_source_lines(sha)
        src_ids = set()
        for path, hunks in sorted(src.items()):
            for hunk in hunks:
                src_ids |= check_citations(
                    lambda i, p=path: '%s: %s' % (short, p), hunk,
                    resolver, rep)
        if not src:
            continue
        for doc in sorted(src_ids - msg_ids):
            rep.error(short, '%s is cited in the source it adds but not '
                      'in the message' % doc)
        for doc in sorted(msg_ids - src_ids):
            if resolver.is_id(doc):
                rep.error(short, '%s is cited in the message but not in '
                          'the source it adds' % doc)
    print('%d commits' % len(shas))
    return rep.finish('commit')


def main():
    ap = argparse.ArgumentParser(
        formatter_class=argparse.RawDescriptionHelpFormatter,
        description=__doc__.split('\n\n', 2)[2],
        epilog='A pass establishes only that citations resolve, not that '
        'they are semantically correct; reading the cited pages stays a '
        'review activity.')
    ap.add_argument('--strict', action='store_true',
                    help='fail on warnings too, legacy citations included')
    ap.add_argument('--references', metavar='DIR',
                    help='the e200_references checkout to hash')
    sub = ap.add_subparsers(dest='cmd', metavar='COMMAND')
    sub.required = True
    sub.add_parser('manifest', help='hash the manifest rows against '
                   'e200_references/')
    p = sub.add_parser('source', help='check the citations in source files')
    p.add_argument('paths', nargs='*', metavar='PATH')
    p = sub.add_parser('commit', help='check the citations and Fixes: '
                       'trailers of commits')
    p.add_argument('range', metavar='RANGE')
    args = ap.parse_args()

    top = git('rev-parse', '--show-toplevel').strip()
    if args.cmd == 'source':
        args.paths = [os.path.relpath(os.path.abspath(p), top)
                      if os.path.abspath(p).startswith(top + os.sep)
                      else os.path.abspath(p) for p in args.paths]
    if args.references:
        args.references = os.path.abspath(args.references)
    os.chdir(top)
    rep = Report(args.strict)
    sys.exit({'manifest': cmd_manifest, 'source': cmd_source,
              'commit': cmd_commit}[args.cmd](args, rep))


if __name__ == '__main__':
    main()
