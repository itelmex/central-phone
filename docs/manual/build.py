#!/usr/bin/env python3
"""Print the Central Phone manual to PDF, in Spanish and English.

    python3 docs/manual/build.py

Writes the table of contents from the <h2 id=... data-part=...> headings of each source,
prints it once with headless Google Chrome, finds the page of every heading with
pdftotext (poppler), and prints again with the page numbers filled in. The PDF gets
a document outline (bookmarks) from the headings.

Sources: manual.html (es), manual.en.html (en) and dev.html (developer manual, es, which pulls
in the chapters of dev/ through <!--INCLUDE dev/x.html--> lines), sharing manual.css and img/.
Output:  docs/Manual-Central-Phone.pdf, docs/Manual-Central-Phone-EN.pdf and
         docs/Manual-Desarrollador-Central-Phone.pdf.

    python3 docs/manual/build.py dev.html    # one edition only
"""
import html
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DOCS = os.path.dirname(HERE)
EDITIONS = [("manual.html", "Manual-Central-Phone.pdf"), ("manual.en.html", "Manual-Central-Phone-EN.pdf"),
            ("dev.html", "Manual-Desarrollador-Central-Phone.pdf")]
INCLUDE = re.compile(r"<!--INCLUDE ([^ ]+)-->")
H2 = re.compile(r'<h2 id="([^"]+)"([^>]*)>(.*?)</h2>', re.S)


def chrome():
    for name in ("google-chrome", "google-chrome-stable", "chromium", "chromium-browser"):
        path = shutil.which(name)
        if path:
            return path
    sys.exit("build.py: Google Chrome or Chromium is needed to print the PDF")


def headings(src):
    out = []
    for hid, attrs, text in H2.findall(src):
        if hid == "toc":
            continue
        part = re.search(r'data-part="([^"]*)"', attrs)
        plain = html.unescape(re.sub(r"<[^>]+>", "", text)).strip()
        out.append((hid, part.group(1) if part else "", plain))
    return out


def toc_html(heads, pages):
    rows, part = [], None
    for hid, p, text in heads:
        if p != part:
            if part is not None:
                rows.append("</ol>")
            rows.append('<p class="part">%s</p><ol>' % html.escape(p))
            part = p
        rows.append('<li><a href="#%s">%s</a><span class="dots"></span><span class="pg">%s</span></li>'
                    % (hid, html.escape(text), pages.get(hid, "")))
    rows.append("</ol>")
    return "\n".join(rows)


def render(src_html, pdf):
    tmp = os.path.join(HERE, ".build.html")
    with open(tmp, "w", encoding="utf-8") as f:
        f.write(src_html)
    try:
        subprocess.run([chrome(), "--headless=new", "--disable-gpu", "--no-pdf-header-footer",
                        "--generate-pdf-document-outline", "--print-to-pdf=" + pdf, "file://" + tmp],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=180)
    finally:
        os.remove(tmp)


def page_texts(pdf):
    text = subprocess.run(["pdftotext", "-layout", pdf, "-"], check=True, capture_output=True, text=True).stdout
    return [re.sub(r"\s+", " ", p) for p in text.split("\f")]


def find_pages(heads, texts, toc_title):
    toc_page = next(i for i, t in enumerate(texts) if toc_title in t)
    pages, start = {}, toc_page + 1
    for hid, _, text in heads:
        key = re.sub(r"\s+", " ", text)
        for i in range(start, len(texts)):
            if key in texts[i]:
                pages[hid] = i + 1
                start = i
                break
    return pages


def build(name, out):
    with open(os.path.join(HERE, name), encoding="utf-8") as f:
        src = f.read()
    # dev.html is assembled from one fragment per chapter (docs/manual/dev/)
    src = INCLUDE.sub(lambda m: open(os.path.join(HERE, m.group(1)), encoding="utf-8").read(), src)
    heads = headings(src)
    toc_title = html.unescape(re.sub(r"<[^>]+>", "", re.search(r'<h2 id="toc"[^>]*>(.*?)</h2>', src).group(1)))
    pdf = os.path.join(DOCS, out)
    render(src.replace("<!--TOC-->", toc_html(heads, {})), pdf)
    pages = find_pages(heads, page_texts(pdf), toc_title)
    missing = [h for h, _, _ in heads if h not in pages]
    if missing:
        print("build.py: %s: no page found for %s" % (name, ", ".join(missing)), file=sys.stderr)
    render(src.replace("<!--TOC-->", toc_html(heads, pages)), pdf)
    print("%s: %d pages, %d headings" % (os.path.relpath(pdf), len(page_texts(pdf)) - 1, len(heads)))


if __name__ == "__main__":
    for name, out in EDITIONS:
        if len(sys.argv) < 2 or name in sys.argv[1:]:
            build(name, out)
