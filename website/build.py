#!/usr/bin/env python3
"""Build a dependency-free multilingual documentation site for GitHub Pages."""

import argparse
from html import escape
import json
from pathlib import Path
import posixpath
import re
import shutil
import tomllib

SOURCE = Path(__file__).resolve().parent
REPO = SOURCE.parent
GITHUB = "https://github.com/Kuschel-code/SoundBar"
LANGUAGES = {
    "en": "English", "de": "Deutsch", "fr": "Français", "es": "Español",
    "pt-BR": "Português", "ar": "العربية", "hi": "हिन्दी",
    "zh-Hans": "简体中文", "bn": "বাংলা", "id": "Bahasa Indonesia",
}
PAGES = ("home", "apps", "guide", "languages", "download")
PACKAGES = REPO / "apps"
BUILTIN = {"sb.macro-buttons", "sb.device-checker", "sb.asio-bridge", "sb.web-remote", "sb.mqtt", "sb.vban-video"}


def load_json(path):
    return json.loads(path.read_text(encoding="utf-8"))


def package_version(app_id):
    changelog = PACKAGES / app_id / "CHANGELOG.md"
    if changelog.is_file():
        match = re.search(r"^## (\d+\.\d+\.\d+[^\s]*)", changelog.read_text(encoding="utf-8"), re.MULTILINE)
        return match[1] if match else None
    return None


def dj_published(tag):
    version = re.fullmatch(r"v(\d+)\.(\d+)\.(\d+)(?:-([A-Za-z]+)\.(\d+))?", tag)
    if not version:
        return False
    number = tuple(map(int, version.group(1, 2, 3)))
    channel, revision = version.group(4, 5)
    return number > (1, 0, 0) or (number == (1, 0, 0) and (channel != "alpha" or int(revision) >= 21))


def app_status(app_id, released):
    if app_id == "sb.dj" and not released:
        return "preview"
    if (PACKAGES / app_id / "app.toml").is_file():
        return "addon"
    if app_id in BUILTIN:
        return "builtin"
    return "planned"


def route(lang, slug):
    prefix = "" if lang == "en" else lang + "/"
    return prefix + (slug + "/" if slug else "") + "index.html"


class Page:
    def __init__(self, locale, slug, copy, app_strings, locale_info, released):
        self.lang = locale
        self.slug = slug
        self.copy = copy
        self.app_strings = app_strings
        self.released = released
        self.rtl = locale_info.get(locale, {}).get("direction") == "rtl"

    def t(self, key):
        return escape(self.copy[key])

    def catalog(self, key, fallback):
        return escape(self.app_strings.get(key, fallback))

    def rel(self, target):
        return posixpath.relpath(target, posixpath.dirname(route(self.lang, self.slug)) or ".")

    def link(self, slug, *, lang=None):
        return self.rel(route(lang or self.lang, slug))

    def asset(self, name):
        return self.rel("assets/" + name)

    def figure(self, image, alt, *, priority=False):
        loading = "eager" if priority else "lazy"
        return (f'<figure class="screen"><img src="{self.asset(image)}" alt="{self.t(alt)}" '
                f'width="1400" height="900" loading="{loading}"><figcaption>{self.t("caption.preview")}</figcaption></figure>')

    def badge(self, status):
        return f'<span class="status {status}">{self.t("status." + status)}</span>'

    def render(self, title, body):
        nav = []
        current = self.slug.split("/")[0]
        for key in PAGES:
            slug = "" if key == "home" else key
            active = ' aria-current="page"' if slug == current else ""
            nav.append(f'<a href="{self.link(slug)}"{active}>{self.t("nav." + key)}</a>')
        languages = []
        alternate = []
        for lang, name in LANGUAGES.items():
            href = self.link(self.slug, lang=lang)
            active = ' aria-current="true"' if lang == self.lang else ""
            languages.append(f'<a href="{href}" hreflang="{lang}" lang="{lang}"{active}>{escape(name)}</a>')
            alternate.append(f'<link rel="alternate" hreflang="{lang}" href="{href}">')
        direction = "rtl" if self.rtl else "ltr"
        return f"""<!doctype html>
<html lang="{self.lang}" dir="{direction}">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <meta name="description" content="{self.t('home.body')}">
  <title>{title} · SoundBar</title>
  <link rel="icon" href="{self.asset('icon.png')}">
  <link rel="stylesheet" href="{self.asset('site.css')}">
  {"".join(alternate)}
  <script defer src="{self.asset('site.js')}"></script>
</head>
<body>
  <a class="skip" href="#content">{self.t("skip")}</a>
  <header class="top">
    <div class="shell top-inner">
      <a class="brand" href="{self.link('')}" aria-label="SoundBar"><img src="{self.asset('icon.png')}" alt="" width="34" height="34"><strong>SoundBar</strong></a>
      <nav aria-label="SoundBar">{"".join(nav)}</nav>
      <details class="locale"><summary aria-label="{self.t('nav.language')}">{escape(LANGUAGES[self.lang])}</summary><div>{"".join(languages)}</div></details>
    </div>
  </header>
  <main id="content" class="shell" tabindex="-1">{body}</main>
  <footer class="footer"><div class="shell"><span>SoundBar</span><a href="{GITHUB}">{self.t("footer.source")}</a><a href="{GITHUB}/blob/main/LICENSE">{self.t("footer.license")}</a></div></footer>
</body>
</html>
"""


def home(p):
    items = (("apps", "apps"), ("guide", "guide"), ("languages", "languages"))
    links = "".join(
        f'<a class="jump" href="{p.link(slug)}"><h2>{p.t("home." + key)}</h2><p>{p.t("home." + key + ".body")}</p></a>'
        for slug, key in items
    )
    return f"""
<section class="hero">
  <div class="hero-copy"><h1>{p.t('home.lead')}</h1><p>{p.t('home.body')}</p>
    <div class="actions"><a class="button strong" href="{p.link('download')}">{p.t('nav.download')}</a>
    <a class="button" href="{p.link('apps')}">{p.t('nav.apps')}</a></div>
  </div>
  {p.figure('console.webp', 'home.console', priority=True)}
</section>
<div class="jump-grid">{links}</div>
"""


def app_name(p, app):
    return p.catalog("app." + app["id"], app["name"])


def app_summary(p, app):
    return p.catalog("app." + app["id"] + ".summary", app["summary"])


def catalog(p, apps, categories):
    cards = []
    for app in apps:
        app_id = app["id"]
        category = p.catalog("category." + app["category"], categories[app["category"]])
        logo = p.asset(f"{app_id}.svg") if (PACKAGES / app_id / "icon.svg").is_file() else p.asset("icon.png")
        cards.append(f"""<article class="app-card" data-app>
<a href="{p.link('apps/' + app_id.removeprefix('sb.'))}">
<img src="{logo}" width="34" height="34" alt=""><span class="app-name">{app_name(p, app)}</span>
<span class="app-category">{category}</span>{p.badge(app_status(app_id, p.released))}
<p>{app_summary(p, app)}</p></a></article>""")
    return f"""<div class="heading"><h1>{p.t('app.catalog')}</h1><p>{p.t('app.intro')}</p></div>
<label class="search" hidden><span>{p.t('app.search')}</span><input type="search" autocomplete="off"></label>
<p data-no-results hidden>{p.t('app.no_results')}</p><div class="app-grid">{"".join(cards)}</div>"""


def app_page(p, app):
    app_id = app["id"]
    name = app_name(p, app)
    version = package_version(app_id)
    version_copy = f'<p class="meta">{p.t("app.version")} <bdi>{version}</bdi></p>' if version else ""
    steps = p.copy.get("detail." + app_id)
    notes = p.copy.get("note." + app_id)
    details = (f'<h2>{p.t("app.use")}</h2><p>{escape(steps)}</p>' if steps else "")
    details += (f'<h2>{p.t("app.scope")}</h2><p>{escape(notes)}</p>' if notes else "")
    extra = ""
    if app_id == "sb.language-pack":
        extra = f'<p><a href="{p.link("languages")}">{p.t("language.coverage")}</a></p>'
    if app_id == "sb.dj":
        extra = (f'<div class="shot-grid">{p.figure("dj-decks.webp", "app.dj_preview")}'
                 f'{p.figure("dj-console.webp", "app.dj_console")}</div>')
    return f"""<div class="heading">
<a class="back" href="{p.link('apps')}">{p.t('app.back')}</a>
<h1>{name}</h1>{p.badge(app_status(app_id, p.released))}{version_copy}<p>{app_summary(p, app)}</p>
</div><article class="prose">{details}</article>{extra}"""


def guide(p):
    requirements = "".join(f'<div><dt>{name}</dt><dd>{p.t("guide." + key)}</dd></div>'
                           for key, name in (("windows", "Windows"), ("mac", "macOS"), ("linux", "Linux")))
    steps = "".join(f'<li>{p.t(f"guide.step{i}")}</li>' for i in range(1, 6))
    return f"""<div class="heading"><h1>{p.t('nav.guide')}</h1><p>{p.t('guide.intro')}</p></div>
<section class="prose"><h2>{p.t('guide.platform')}</h2><dl class="requirements">{requirements}</dl>
<a class="button strong" href="{p.link('download')}">{p.t('nav.download')}</a>
<ol>{steps}</ol><p class="notice">{p.t('guide.note')}</p></section>
<div class="shot-grid">{p.figure('equalizer.webp', 'guide.eq')}{p.figure('signal-path.webp', 'guide.signal')}</div>"""


def languages(p, locale_info, base):
    rows = []
    for code, info in locale_info.items():
        local = load_json(REPO / "i18n" / (code + ".json"))["strings"]
        count = len(set(local) & set(base))
        percent = f"{count / len(base):.0%}" if count == len(base) else f"{count / len(base):.1%}"
        status = "english" if code == "en" else "community"
        rows.append(f"""<tr><th scope="row"><bdi lang="{code}">{escape(info['native'])}</bdi>
<small><bdi>{code}</bdi></small></th><td><bdi>{count} / {len(base)}</bdi></td>
<td><bdi>{percent}</bdi></td><td>{p.t('language.' + status)}</td></tr>""")
    site_langs = " · ".join(f'<a lang="{lang}" href="{p.link("languages", lang=lang)}"><bdi>{escape(name)}</bdi></a>'
                            for lang, name in LANGUAGES.items())
    return f"""<div class="heading"><h1>{p.t('nav.languages')}</h1><p>{p.t('language.intro')}</p></div>
<section class="prose"><h2>{p.t('language.coverage')}</h2><p>{p.t('language.method')}</p>
<p>{p.t('language.pack')} <bdi>{package_version('sb.language-pack')}</bdi></p></section>
<div class="table-wrap"><table><thead><tr><th scope="col">{p.t('language.name')}</th><th scope="col">{p.t('language.strings')}</th>
<th scope="col">%</th><th scope="col">{p.t('language.review')}</th></tr></thead><tbody>{"".join(rows)}</tbody></table></div>
<section class="prose"><h2>{p.t('language.site')}</h2><p>{p.t('language.site.body')}</p><p class="site-languages">{site_langs}</p></section>"""


def downloads(p, release):
    tag = release.get("tag_name", "")
    notes = ""
    cards = []
    if re.fullmatch(r"v\d+\.\d+\.\d+(?:[-.][A-Za-z0-9.]+)?", tag):
        notes = f'<p>{p.t("download.release")} <bdi>{tag}</bdi> · <a href="{GITHUB}/releases/tag/{tag}">{p.t("download.release_notes")}</a></p>'
        patterns = {"installer": r"SoundBar-Setup-[A-Za-z0-9.-]+\.exe", "macos": r"SoundBar-[A-Za-z0-9.-]+-macos-universal\.zip",
                    "linux": r"SoundBar-[A-Za-z0-9.-]+-linux-x64\.tar\.gz"}
        for platform, pattern in patterns.items():
            asset = next((a["name"] for a in release.get("assets", []) if re.fullmatch(pattern, a["name"])), "")
            if asset:
                href = f"{GITHUB}/releases/download/{tag}/{asset}"
                cards.append(f'<a class="jump" href="{href}"><h2>{p.t("download." + platform)}</h2><p><bdi>{asset}</bdi></p></a>')
    return f"""<div class="heading"><h1>{p.t('nav.download')}</h1><p>{p.t('download.intro')}</p>{notes}</div>
<div class="jump-grid">{"".join(cards) or f"<p>{p.t('download.none')}</p>"}</div>
<p class="actions"><a class="button" href="{GITHUB}/releases">{p.t('download.all')}</a></p>"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--release", type=Path, help="GitHub REST metadata for the newest published SoundBar release")
    args = parser.parse_args()
    output = args.out
    output.mkdir(parents=True, exist_ok=True)
    shutil.copytree(SOURCE / "assets", output / "assets", dirs_exist_ok=True)
    shutil.copy2(REPO / "ui" / "icon.png", output / "assets")
    for icon in PACKAGES.glob("sb.*/icon.svg"):
        shutil.copy2(icon, output / "assets" / (icon.parent.name + ".svg"))
    release = load_json(args.release) if args.release else {}
    released = dj_published(release.get("tag_name", ""))
    model = tomllib.loads((REPO / "model" / "apps.toml").read_text(encoding="utf-8"))
    locale_info = {"en": {"native": "English"}} | {
        item["code"]: item for item in load_json(REPO / "i18n" / "languages.json")["languages"]
    }
    app_base = load_json(REPO / "i18n" / "en.json")["strings"]
    base = load_json(SOURCE / "locales" / "en.json")
    for lang in LANGUAGES:
        copy = load_json(SOURCE / "locales" / (lang + ".json"))
        if set(copy) != set(base):
            raise ValueError(f"{lang}: documentation translation keys differ from English")
        app_strings = app_base | load_json(REPO / "i18n" / (lang + ".json"))["strings"]

        def write(p, title, body):
            destination = output / route(lang, p.slug)
            destination.parent.mkdir(exist_ok=True, parents=True)
            destination.write_text(p.render(title, body), encoding="utf-8")

        for key, content in (
            ("home", home), ("apps", lambda p: catalog(p, model["app"], model["categories"])),
            ("guide", guide), ("languages", lambda p: languages(p, locale_info, app_base)),
            ("download", lambda p: downloads(p, release)),
        ):
            page = Page(lang, "" if key == "home" else key, copy, app_strings, locale_info, released)
            write(page, page.t("nav." + key), content(page))
        for app in model["app"]:
            slug = "apps/" + app["id"].removeprefix("sb.")
            page = Page(lang, slug, copy, app_strings, locale_info, released)
            write(page, app_name(page, app), app_page(page, app))


if __name__ == "__main__":
    main()
