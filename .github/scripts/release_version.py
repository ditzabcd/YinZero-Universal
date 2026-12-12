#!/usr/bin/env python3
"""Infer a SemVer release from commit history and update package metadata."""

import argparse
from datetime import date
from pathlib import Path
import re
import sys


ROOT = Path(__file__).resolve().parents[2]
SEMVER = re.compile(r"^v(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$")
CONVENTIONAL = re.compile(r"^[a-zA-Z][a-zA-Z0-9-]*(?:\([^()\r\n]+\))?(!)?:\s+.+$")


def release_kind(commits):
    """Return major/minor/patch based on Conventional Commit history."""
    messages = [message.strip() for message in commits if message.strip()]
    if not messages:
        raise ValueError("no commits exist since the latest release tag")

    breaking = False
    feature = False
    for message in messages:
        lines = message.splitlines()
        header = lines[0].strip()
        if CONVENTIONAL.match(header) and header.split(":", 1)[0].endswith("!"):
            breaking = True
        if any(re.match(r"^BREAKING[ -]CHANGE:\s*\S", line, re.IGNORECASE)
               for line in lines[1:]):
            breaking = True
        if re.match(r"^feat(?:\([^()\r\n]+\))?:\s+", header):
            feature = True

    if breaking:
        return "major"
    if feature:
        return "minor"
    return "patch"


def bump_version(current, kind):
    match = SEMVER.fullmatch(current)
    if match is None:
        raise ValueError(f"invalid SemVer version: {current}")
    major, minor, patch = (int(part) for part in match.groups())
    if kind == "major":
        major, minor, patch = major + 1, 0, 0
    elif kind == "minor":
        minor, patch = minor + 1, 0
    elif kind == "patch":
        patch += 1
    else:
        raise ValueError(f"invalid release kind: {kind}")
    return f"v{major}.{minor}.{patch}"


def update_metadata(module_path, header_path, version):
    """Update the ZIP metadata and native version constants."""
    if SEMVER.fullmatch(version) is None:
        raise ValueError(f"invalid SemVer version: {version}")

    module_path = Path(module_path)
    header_path = Path(header_path)
    module = module_path.read_text(encoding="utf-8")
    header = header_path.read_text(encoding="utf-8")
    code_match = re.search(r"^versionCode=([0-9]+)$", module, re.MULTILINE)
    if code_match is None:
        raise ValueError("module.prop must contain one numeric versionCode")
    code = int(code_match.group(1)) + 1

    module, version_count = re.subn(r"^version=.*$", f"version={version}", module,
                                    count=1, flags=re.MULTILINE)
    module, code_count = re.subn(r"^versionCode=[0-9]+$", f"versionCode={code}", module,
                                 count=1, flags=re.MULTILINE)
    header, header_count = re.subn(
        r'^(#define YZ_VERSION_STR\s+")[^"]+("\s*)$',
        rf"\g<1>{version}\g<2>", header, count=1, flags=re.MULTILINE,
    )
    if (version_count, code_count, header_count) != (1, 1, 1):
        raise ValueError("could not update exactly one version field in each metadata file")
    header, native_code_count = re.subn(
        r"^#define YZ_VERSION_CODE\s+[0-9]+$",
        f"#define YZ_VERSION_CODE  {code}", header, count=1, flags=re.MULTILINE,
    )
    if native_code_count != 1:
        raise ValueError("could not update exactly one YZ_VERSION_CODE")

    module_path.write_text(module, encoding="utf-8")
    header_path.write_text(header, encoding="utf-8")
    return code


def update_changelog(changelog_path, version, commits, release_date=None):
    """Prepend a history-based release entry to CHANGELOG.md."""
    messages = [message.strip() for message in commits if message.strip()]
    if not messages:
        raise ValueError("cannot create a changelog entry without commits")
    changelog_path = Path(changelog_path)
    existing = (changelog_path.read_text(encoding="utf-8")
                if changelog_path.exists() else "# Changelog\n")
    if not existing.startswith("# Changelog"):
        existing = "# Changelog\n\n" + existing.lstrip()
    first_line, separator, body = existing.partition("\n")
    if not separator:
        body = ""
    release_date = release_date or date.today().isoformat()
    entries = [f"- {message.splitlines()[0].strip()}" for message in messages]
    section = f"## {version} - {release_date}\n\n" + "\n".join(entries)
    changelog_path.write_text(f"{first_line}\n\n{section}\n\n{body.lstrip()}",
                              encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--messages-file", type=Path, required=True,
                        help="git log output with commit messages separated by NUL")
    parser.add_argument("--apply", action="store_true", help="update module.prop and header")
    parser.add_argument("--changelog", type=Path, help="update CHANGELOG.md from commit history")
    parser.add_argument("--date", help="release date in ISO format")
    parser.add_argument("--module-prop", type=Path, default=ROOT / "module.prop")
    parser.add_argument("--header", type=Path, default=ROOT / "include/yinzero.h")
    args = parser.parse_args()

    try:
        module = args.module_prop.read_text(encoding="utf-8")
        version_match = re.search(r"^version=(.+)$", module, re.MULTILINE)
        if version_match is None:
            raise ValueError("module.prop must contain one version field")
        current = version_match.group(1)
        messages = args.messages_file.read_text(encoding="utf-8").split("\0")
        kind = release_kind(messages)
        version = bump_version(current, kind)
        code = None
        if args.apply:
            code = update_metadata(args.module_prop, args.header, version)
            if args.changelog is not None:
                update_changelog(args.changelog, version, messages, args.date)
        print(f"version={version}")
        print(f"bump={kind}")
        if code is not None:
            print(f"version_code={code}")
    except (OSError, ValueError) as error:
        print(f"release version error: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
