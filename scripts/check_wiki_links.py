#!/usr/bin/env python3
"""Checks the links of the GitHub wiki against this repository.

The wiki links into docs/design/ instead of copying it, so a moved page or a renamed heading
breaks a wiki link without anything else noticing. This script finds those:

    python3 scripts/check_wiki_links.py ../edax.wiki

- links to https://github.com/Mich-Dich/edax/blob|tree/<branch>/<path>[#heading]: the path
  must exist in this checkout, and the heading in that Markdown file;
- links between wiki pages, (Page-Name) or (Page-Name#heading): the page must exist, and the
  heading in it.

Exit status 0 when every link resolves, 1 otherwise.
"""

import argparse
import re
import sys
from pathlib import Path

REPOSITORY_URL = re.compile(r"https://github\.com/Mich-Dich/edax/(?:blob|tree)/[^/\s)]+/([^)\s#]*)(?:#([^)\s]*))?")
MARKDOWN_LINK = re.compile(r"\]\(([^)\s]+)\)")
HEADING = re.compile(r"^(#{1,6})\s+(.*?)\s*#*\s*$")
FENCE = re.compile(r"^\s*(```|~~~)")


def github_slug(heading: str) -> str:
    text = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", heading)
    text = text.replace("`", "").strip().lower()
    text = re.sub(r"[^\w\- ]", "", text)
    return text.replace(" ", "-")


def anchors_of(markdown: Path, cache: dict) -> set:
    if markdown not in cache:
        found = set()
        counts = {}
        in_fence = False
        for line in markdown.read_text(encoding="utf-8").splitlines():
            if FENCE.match(line):
                in_fence = not in_fence
                continue
            match = None if in_fence else HEADING.match(line)
            if match:
                slug = github_slug(match.group(2))
                seen = counts.get(slug, 0)
                counts[slug] = seen + 1
                found.add(slug if seen == 0 else f"{slug}-{seen}")
        cache[markdown] = found
    return cache[markdown]


def links_of(page: Path):
    in_fence = False
    for number, line in enumerate(page.read_text(encoding="utf-8").splitlines(), start=1):
        if FENCE.match(line):
            in_fence = not in_fence
            continue
        if in_fence:
            continue
        for match in MARKDOWN_LINK.finditer(line):
            yield number, match.group(1)


def check(wiki: Path, repository: Path) -> list:
    problems = []
    cache = {}
    pages = {page.stem: page for page in wiki.glob("*.md")}
    for page in sorted(wiki.glob("*.md")):
        for number, target in links_of(page):
            where = f"{page.name}:{number}"
            repository_link = REPOSITORY_URL.fullmatch(target)
            if repository_link:
                path, anchor = repository_link.group(1).rstrip("/"), repository_link.group(2)
                file = repository / path
                if not file.exists():
                    problems.append(f"{where}: {path} does not exist in the repository")
                elif anchor and file.suffix == ".md" and anchor not in anchors_of(file, cache):
                    problems.append(f"{where}: {path} has no heading '#{anchor}'")
                continue
            if re.match(r"^[a-z]+:", target) or target.startswith("#"):
                continue
            name, _, anchor = target.partition("#")
            if "/" in name or "." in name:
                problems.append(f"{where}: '{target}' is a relative file link; link into the repository with its GitHub URL")
                continue
            if name not in pages:
                problems.append(f"{where}: no wiki page '{name}'")
            elif anchor and anchor not in anchors_of(pages[name], cache):
                problems.append(f"{where}: wiki page '{name}' has no heading '#{anchor}'")
    return problems


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("wiki", type=Path, help="a clone of the wiki (edax.wiki)")
    parser.add_argument("--repository", type=Path, default=Path(__file__).resolve().parent.parent,
                        help="the repository checkout (default: this script's)")
    arguments = parser.parse_args()
    if not arguments.wiki.is_dir():
        print(f"error: {arguments.wiki} is not a folder", file=sys.stderr)
        return 2
    problems = check(arguments.wiki, arguments.repository)
    for problem in problems:
        print(problem)
    pages = len(list(arguments.wiki.glob("*.md")))
    print(f"{pages} pages, {len(problems)} broken links" if problems else f"{pages} pages, all links resolve")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
