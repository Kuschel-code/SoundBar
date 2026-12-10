#!/usr/bin/env python3
"""Check that the generated site contains complete, reachable language editions."""

from html.parser import HTMLParser
from pathlib import Path
import sys
import tomllib
from urllib.parse import urlsplit

from build import LANGUAGES, REPO, route


class Document(HTMLParser):
    def __init__(self, path):
        super().__init__(convert_charrefs=True)
        self.refs = []
        self.alternates = set()
        self.ids = set()
        self.lang = ""
        self.direction = ""
        self.feed(path.read_text(encoding="utf-8"))

    def handle_starttag(self, tag, attrs):
        values = dict(attrs)
        if tag == "html":
            self.lang = values.get("lang")
            self.direction = values.get("dir")
        if tag == "link" and values.get("rel") == "alternate":
            self.alternates.add(values["hreflang"])
        if "id" in values:
            self.ids.add(values["id"])
        for attr in ("href", "src"):
            if attr in values:
                self.refs.append(urlsplit(values[attr]))


def main():
    root = Path(sys.argv[1]).resolve()
    documents = {path: Document(path) for path in root.rglob("*.html")}
    apps = tomllib.loads((REPO / "model" / "apps.toml").read_text(encoding="utf-8"))["app"]
    for locale in LANGUAGES:
        for slug in ["", "apps", "guide", "languages", "download",
                     *["apps/" + app["id"].removeprefix("sb.") for app in apps]]:
            page = root / route(locale, slug)
            document = documents[page]
            assert document.lang == locale, page
            assert document.direction == ("rtl" if locale == "ar" else "ltr"), page
            assert document.alternates == set(LANGUAGES), page
    assert len(documents) == len(LANGUAGES) * (5 + len(apps)), len(documents)
    for page, doc in documents.items():
        for ref in doc.refs:
            if ref.scheme or ref.netloc:
                continue
            target = (page.parent / ref.path).resolve() if ref.path else page
            assert target.is_relative_to(root) and target.is_file(), (page, ref.geturl())
            if ref.fragment:
                assert target in documents and ref.fragment in documents[target].ids, (page, ref.geturl())
    print(f"Verified {len(documents)} pages in {len(LANGUAGES)} languages.")


if __name__ == "__main__":
    main()
