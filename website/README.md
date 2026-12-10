# SoundBar documentation website

Build and check the GitHub Pages site with Python 3.11 or newer.

```sh
python website/build.py --out /tmp/soundbar-docs
python website/check.py /tmp/soundbar-docs
python -m http.server 41898 --directory /tmp/soundbar-docs
```

The site uses the app names, summaries and categories from the SoundBar model.
Edit the website copy in `locales/`. Each locale has the same keys as English.
Interface language coverage comes from the current `i18n/` files and the
Language Pack changelog.

Screenshots are captured from the mock-engine UI preview. The release page
uses metadata for the newest published SoundBar release when GitHub Actions
builds the site. To exercise the download buttons locally, pass a GitHub
release JSON document with `--release`.
