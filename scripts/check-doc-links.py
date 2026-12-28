#!/usr/bin/env python3
"""Fails if a tracked Markdown file links to a file or heading that is not there.

Checks relative links only: [text](path), [text](path#heading), [text](#heading).
Run from anywhere:  python3 scripts/check-doc-links.py
"""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LINK = re.compile(r'(?<!\!)\[[^\]\n]*\]\(([^)\s]+)(?:\s+"[^"]*")?\)')
FENCE = re.compile(r'^(```|~~~)')


def tracked_markdown():
    out = subprocess.run(['git', 'ls-files', '-co', '--exclude-standard', '*.md'],
                         cwd=ROOT, capture_output=True, text=True, check=True).stdout
    return [line for line in out.splitlines() if 'node_modules/' not in line]


def prose_lines(path):
    """Lines outside fenced code blocks, with inline code removed."""
    fenced = False
    with open(path, encoding='utf-8') as handle:
        for number, line in enumerate(handle, 1):
            if FENCE.match(line.strip()):
                fenced = not fenced
                continue
            if not fenced:
                yield number, re.sub(r'`[^`\n]*`', '', line)


def anchors(path):
    found = set()
    for _, line in prose_lines(path):
        match = re.match(r'\s{0,3}#{1,6}\s+(.*?)\s*#*\s*$', line)
        if match:
            text = re.sub(r'\[([^\]]*)\]\([^)]*\)', r'\1', match.group(1)).lower()
            slug = re.sub(r'[^\w\- ]', '', text).replace(' ', '-')
            found.add(slug)
    with open(path, encoding='utf-8') as handle:
        # Headings that contain inline code keep the code's text in the slug.
        for line in handle:
            match = re.match(r'\s{0,3}#{1,6}\s+(.*?)\s*#*\s*$', line)
            if match:
                text = match.group(1).replace('`', '').lower()
                found.add(re.sub(r'[^\w\- ]', '', text).replace(' ', '-'))
    return found


def main():
    broken = []
    for relative in tracked_markdown():
        source = os.path.join(ROOT, relative)
        if not os.path.exists(source):
            continue
        for number, line in prose_lines(source):
            for target in LINK.findall(line):
                if re.match(r'[a-z][a-z0-9+.-]*:', target, re.I):
                    continue  # http:, mailto:, calynda: and so on
                path, _, fragment = target.partition('#')
                resolved = source if path == '' else os.path.normpath(
                    os.path.join(os.path.dirname(source), path))
                if not os.path.exists(resolved):
                    broken.append(f'{relative}:{number}: {target} (no such file)')
                elif fragment and resolved.endswith('.md') and os.path.isfile(resolved) \
                        and fragment.lower() not in anchors(resolved):
                    broken.append(f'{relative}:{number}: {target} (no such heading)')
    for entry in broken:
        print(entry)
    print(f'doc links: {len(broken)} broken')
    return 1 if broken else 0


if __name__ == '__main__':
    sys.exit(main())
