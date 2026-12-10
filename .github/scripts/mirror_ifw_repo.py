#!/usr/bin/env python3
"""Copy a published Qt Installer Framework repository (Updates.xml and the
files it references) so a release can re-publish it unchanged."""
import pathlib
import sys
import urllib.request
import xml.etree.ElementTree as ET


def fetch(base, name, dest):
    target = dest / name
    target.parent.mkdir(parents=True, exist_ok=True)
    with urllib.request.urlopen(f"{base}/{name}", timeout=120) as response:
        target.write_bytes(response.read())
    print(f"mirrored {name}")


def main():
    base, dest = sys.argv[1].rstrip("/"), pathlib.Path(sys.argv[2])
    fetch(base, "Updates.xml", dest)
    root = ET.parse(dest / "Updates.xml").getroot()
    metadata = root.findtext("MetadataName")
    if metadata:
        fetch(base, metadata, dest)
    for package in root.findall("PackageUpdate"):
        name, version = package.findtext("Name"), package.findtext("Version")
        fetch(base, f"{name}/{version}meta.7z", dest)
        archives = package.findtext("DownloadableArchives") or ""
        for archive in filter(None, (a.strip() for a in archives.split(","))):
            fetch(base, f"{name}/{version}{archive}", dest)
            fetch(base, f"{name}/{version}{archive}.sha1", dest)


if __name__ == "__main__":
    main()
