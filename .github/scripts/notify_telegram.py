#!/usr/bin/env python3
"""Send concise, best-effort GitHub Actions status updates to Telegram."""

import html
import json
import os
import sys
from urllib.error import HTTPError, URLError
from urllib.request import Request, urlopen


def format_message(phase, status, ref, sha, run_url):
    ref = html.escape(ref or "unknown")
    sha = html.escape((sha or "")[:7])
    run_url = html.escape(run_url, quote=True)

    if phase == "started":
        title = "YinZero CI started"
        detail = "Build and verification are running."
    elif status == "success":
        title = "YinZero CI passed"
        detail = "The package and checksum are available in the workflow artifacts."
    elif status == "cancelled":
        title = "YinZero CI cancelled"
        detail = "The workflow was cancelled before completion."
    else:
        title = "YinZero CI failed"
        detail = "Open the workflow for the failing step and its log."

    return (
        f"<b>{title}</b>\n"
        f"{detail}\n"
        f"Ref: <code>{ref}</code> · Commit: <code>{sha}</code>\n"
        f'<a href="{run_url}">Open workflow</a>'
    )


def main():
    token = os.environ.get("TELEGRAM_BOT_TOKEN", "").strip()
    if not token:
        print("Telegram notifications are disabled (bot token is not configured).")
        return 0

    chat_id = os.environ.get("TELEGRAM_CHAT_ID", "").strip()
    if not chat_id:
        chat_id = os.environ.get("TELEGRAM_CHANNEL", "").strip()
    if not chat_id:
        print("::warning::Telegram notification skipped: no chat ID is configured.")
        return 0

    phase = sys.argv[1] if len(sys.argv) > 1 else "finished"
    if phase not in {"started", "finished"}:
        print("::warning::Telegram notification skipped: invalid event type.")
        return 0

    server = os.environ.get("GITHUB_SERVER_URL", "https://github.com")
    repository = os.environ.get("GITHUB_REPOSITORY", "")
    run_id = os.environ.get("GITHUB_RUN_ID", "")
    run_url = f"{server}/{repository}/actions/runs/{run_id}"
    text = format_message(
        phase,
        os.environ.get("JOB_STATUS", "unknown"),
        os.environ.get("GITHUB_REF_NAME", "unknown"),
        os.environ.get("GITHUB_SHA", ""),
        run_url,
    )

    payload = json.dumps(
        {
            "chat_id": chat_id,
            "text": text,
            "parse_mode": "HTML",
            "disable_web_page_preview": True,
        }
    ).encode("utf-8")
    request = Request(
        f"https://api.telegram.org/bot{token}/sendMessage",
        data=payload,
        headers={"Content-Type": "application/json"},
    )

    try:
        with urlopen(request, timeout=20) as response:
            result = json.load(response)
        if not result.get("ok"):
            raise ValueError("Telegram API rejected the notification")
    except (HTTPError, URLError, TimeoutError, OSError, ValueError):
        print("::warning::Telegram notification could not be delivered.")
        return 0

    print("Telegram notification delivered.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
