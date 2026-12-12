#!/usr/bin/env python3
# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""Builds the documentation site with Zensical, in English and Japanese.

  pip install -r docs/requirements.txt
  python3 scripts/build_docs.py            # site/ (English) and site/ja/ (Japanese), strict
  python3 scripts/build_docs.py --serve    # the same, served at
                                           # http://127.0.0.1:8000/fastdds_transport_viz/
  zensical serve                           # live preview of the English site only

Zensical has no i18n plugin (#243), so the two languages are two builds. The English site
is zensical.toml as it is, which leaves out docs/*.ja.md. The Japanese site is built from a
staging copy of docs/ in which each x.ja.md becomes x.md (its links to the other .ja.md
pages follow) and the pages without a translation stay in English, with a config derived
from zensical.toml: language ja, the nav titles of [i18n.ja.nav], the site_description of
[i18n.ja], site_url + ja/ and the theme override overrides/ (custom_dir) by absolute path. The
page URLs are those of the former mkdocs-static-i18n layout (/x/ and /ja/x/).

Every heading of a x.ja.md carries the id of its English heading (`## 見出し {#english-id}`),
so that a link to x.md#anchor works on both pages. After both builds the script compares the
heading ids (h1-h6) of site/x/ and site/ja/x/ and fails on any difference.
"""

import argparse
import functools
import html.parser
import http.server
import json
import re
import shutil
import subprocess
import sys
import tempfile
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DOCS = ROOT / 'docs'
SITE = ROOT / 'site'
NOT_PAGES = ('requirements.txt', 'COLCON_IGNORE')


def zensical(config, hint=''):
    result = subprocess.run(['zensical', 'build', '--strict', '--clean', '-f', str(config)],
                            cwd=config.parent)
    if result.returncode:
        sys.exit(f'build_docs: {config.name} failed{hint}')


def translate_nav(nav, titles):
    out = []
    for item in nav:
        (title, value), = item.items()
        if title not in titles:
            # a nav title without a ja entry would show in English on the Japanese site
            raise SystemExit(f'zensical.toml: [i18n.ja.nav] has no entry for "{title}"')
        if isinstance(value, list):
            value = translate_nav(value, titles)
        out.append({titles[title]: value})
    return out


def stage_ja(stage, project, titles, description):
    """Copy docs/ into stage/docs as the Japanese source tree, write its config."""
    translated = sorted(p.name[:-len('.ja.md')] for p in DOCS.glob('*.ja.md'))
    names = '|'.join(map(re.escape, translated))
    # Link targets only: the link text of a Japanese page may show the file name.
    link = re.compile(r'(\]\(|\]:[ \t]*|href=")(' + names + r')\.ja\.md(?=[)#\s"])')
    shutil.copytree(DOCS, stage / 'docs', ignore=shutil.ignore_patterns('*.ja.md', *NOT_PAGES))
    for name in translated:
        text = (DOCS / f'{name}.ja.md').read_text(encoding='utf-8')
        (stage / 'docs' / f'{name}.md').write_text(link.sub(r'\1\2.md', text), encoding='utf-8')

    config = dict(project, docs_dir='docs', site_dir='site',
                  site_url=project['site_url'] + 'ja/', site_description=description,
                  nav=translate_nav(project['nav'], titles),
                  theme=dict(project['theme'], language='ja',
                             # relative to the staged config otherwise
                             custom_dir=str(ROOT / project['theme']['custom_dir'])))
    # The staging tree has no .ja.md files: nothing to exclude.
    config['plugins'] = {k: v for k, v in project.get('plugins', {}).items() if k != 'exclude'}
    # JSON is YAML, which Zensical reads for any config name not ending in .toml.
    path = stage / 'zensical.yml'
    path.write_text(json.dumps(config, ensure_ascii=False, indent=2), encoding='utf-8')
    return path


def serve(port):
    # The site links its own absolute path (site_url), so serve it under that path.
    prefix = Path(tempfile.mkdtemp())
    (prefix / 'fastdds_transport_viz').symlink_to(SITE)
    handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=prefix)
    print(f'http://127.0.0.1:{port}/fastdds_transport_viz/', flush=True)
    http.server.ThreadingHTTPServer(('127.0.0.1', port), handler).serve_forever()


def check_introduction():
    """The README and the front page share one paragraph: the first one of the page."""
    for readme, index in (('README.md', 'index.md'), ('README.ja.md', 'index.ja.md')):
        paragraphs = (DOCS / index).read_text(encoding='utf-8').split('\n\n')
        introduction = next(p for p in paragraphs if not p.startswith(('#', '>')))
        if introduction not in (ROOT / readme).read_text(encoding='utf-8').split('\n\n'):
            sys.exit(f'build_docs: the introduction of docs/{index} is not in {readme}:\n'
                     f'{introduction}')


class HeadingIds(html.parser.HTMLParser):
    """The ids of the h1-h6 elements of a page, in order."""

    def __init__(self):
        super().__init__()
        self.ids = []

    def handle_starttag(self, tag, attrs):
        if re.fullmatch(r'h[1-6]', tag):
            if value := dict(attrs).get('id'):
                self.ids.append(value)


def heading_ids(page):
    parser = HeadingIds()
    parser.feed(page.read_text(encoding='utf-8'))
    return parser.ids


def check_heading_ids():
    """A Japanese page has the heading ids of its English page: the anchors of x.md#id work on both."""
    problems = []
    for source in sorted((ROOT / 'docs').rglob('*.ja.md')):
        name = source.relative_to(ROOT / 'docs').as_posix()[:-len('.ja.md')]
        rel = Path('index.html') if name == 'index' else Path(name) / 'index.html'
        en, ja = SITE / rel, SITE / 'ja' / rel
        if not en.is_file() or not ja.is_file():
            problems.append(f'{name}: page not built ({en} / {ja})')
            continue
        en_ids, ja_ids = heading_ids(en), heading_ids(ja)
        missing = [i for i in en_ids if i not in ja_ids]
        extra = [i for i in ja_ids if i not in en_ids]
        if missing or extra:
            lines = [f'{name}.ja.md: heading ids differ from {name}.md']
            if missing:
                lines.append(f'  missing on the ja page ({len(missing)}): {", ".join(missing[:10])}')
            if extra:
                lines.append(f'  not on the en page ({len(extra)}): {", ".join(extra[:10])}')
            problems.append('\n'.join(lines))
    if problems:
        raise SystemExit('\n'.join(problems) + '\nAdd {#<english id>} to the Japanese headings.')


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--serve', action='store_true', help='serve site/ after the build')
    parser.add_argument('--port', type=int, default=8000)
    args = parser.parse_args()

    with open(ROOT / 'zensical.toml', 'rb') as f:
        toml = tomllib.load(f)
    project, ja = toml['project'], toml.get('i18n', {}).get('ja', {})
    titles, description = ja.get('nav', {}), ja.get('site_description')
    if not description or 'custom_dir' not in project.get('theme', {}):
        raise SystemExit('zensical.toml: needs [i18n.ja] site_description and [project.theme] custom_dir')

    check_introduction()
    zensical(ROOT / 'zensical.toml')
    with tempfile.TemporaryDirectory() as tmp:
        config = stage_ja(Path(tmp), project, titles, description)
        zensical(config, ' (the Japanese site: a staged x.md is docs/x.ja.md when it exists)')
        shutil.rmtree(SITE / 'ja', ignore_errors=True)
        shutil.copytree(Path(tmp) / 'site', SITE / 'ja')
    check_heading_ids()

    if args.serve:
        serve(args.port)


if __name__ == '__main__':
    main()
