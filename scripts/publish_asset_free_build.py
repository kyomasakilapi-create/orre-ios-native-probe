"""CI-only delivery of a strictly inspected self-authored probe to its owner.

Reuses the existing Probe's approved private Git delivery mechanism and key.
No new key, access permission, Actions artifact or signing service is created.
Existing applications, README and files in the destination are never replaced.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import subprocess
import tempfile

from inspect_ipa import inspect_ipa

SOURCE_REPO = "kyomasakilapi-create/orre-ios-native-probe"
DESTINATION = "git@github.com:kyomasakilapi-create/orre-ios-device-builds.git"
HOSTS_SHA256 = "c73ac5d045cd2a359d2202b79b551fb22a638463d5ddbe5ed59b1b3998869c88"
BUNDLE_ID = "dev.orre.assetfreeprobe"
BUILD_NUMBER = "3"
APP_NAME = "OrreAssetFreeProbe"
IPA_FILENAME = f"{APP_NAME}-0.1.0-{BUILD_NUMBER}-unsigned.ipa"
RESOURCES = ["probe.metallib", "Probe-MIT-LICENSE.txt"]
PACKAGE_ROOT = "Payload/OrreAssetFreeProbe.app/"
EXPECTED_PACKAGE = {PACKAGE_ROOT + name for name in ["Info.plist", "OrreAssetFreeProbe", *RESOURCES]}


def validate_result(result):
    if result["status"] != "PASS" or result["macho"]["signature"]["state"] != "UNSIGNED":
        raise ValueError("only the inspected unsigned asset-free IPA may be delivered")
    if (result["bundle"]["version"] != "0.1.0" or result["bundle"]["build"] != BUILD_NUMBER or
            result["bundle"].get("name") != APP_NAME or result["bundle"].get("display_name") != APP_NAME or
            result["bundle"]["identifier"] != BUNDLE_ID or result["provisioning_profile"] != "ABSENT" or
            {item["path"] for item in result["inventory"]} != EXPECTED_PACKAGE):
        raise ValueError("delivery requires the exact four-file unprofiled app build 0.1.0/3 with ASCII SideStore registration name")


def preflight(ipa, hosts, environ):
    if (environ.get("GITHUB_REPOSITORY") != SOURCE_REPO or
            environ.get("GITHUB_EVENT_NAME") != "workflow_dispatch" or
            environ.get("RUNNER_OS") != "macOS" or
            not re.fullmatch(r"[0-9a-f]{40}", environ.get("GITHUB_SHA", ""))):
        raise ValueError("delivery requires the approved public Mac workflow context")
    if not hosts.is_file() or hashlib.sha256(hosts.read_bytes().replace(b"\r\n", b"\n")).hexdigest() != HOSTS_SHA256:
        raise ValueError("delivery host-key pin mismatch")
    result = inspect_ipa(ipa, allowed_resources=RESOURCES, expected_bundle_id=BUNDLE_ID)
    validate_result(result)
    if not environ.get("ORRE_DEVICE_DEPLOY_KEY"):
        raise ValueError("existing approved deployment key is unavailable")
    return result


def deliver(ipa, hosts):
    ipa, hosts = ipa.resolve(strict=True), hosts.resolve(strict=True)
    result = preflight(ipa, hosts, os.environ)
    source_commit = os.environ["GITHUB_SHA"]
    # A different source or binary always receives a new immutable location.
    stem = "OrreAssetFreeProbe-0.1.0-" + source_commit[:12] + "-" + result["sha256"][:12]
    relative = Path("builds") / "asset-free" / stem
    key_text = os.environ["ORRE_DEVICE_DEPLOY_KEY"]
    with tempfile.TemporaryDirectory(prefix="orre-asset-free-delivery-") as temp:
        directory = Path(temp)
        key_file = directory / "delivery-key"
        key_file.write_text(key_text.rstrip() + "\n", encoding="utf-8"); key_file.chmod(0o600)
        env = os.environ.copy(); env.pop("ORRE_DEVICE_DEPLOY_KEY", None)
        env["GIT_TERMINAL_PROMPT"] = "0"
        env["GIT_SSH_COMMAND"] = ("ssh -i " + shlex.quote(str(key_file)) +
            " -o IdentitiesOnly=yes -o StrictHostKeyChecking=yes -o UserKnownHostsFile=" + shlex.quote(str(hosts)))

        def git(*args):
            run = subprocess.run(["git", *map(str, args)], env=env, capture_output=True, timeout=120)
            if run.returncode:
                raise RuntimeError("private Git delivery failed; credentials and raw output suppressed")
            return run.stdout

        checkout = directory / "destination"
        git("clone", "--depth=1", "--branch", "main", DESTINATION, checkout)
        target = checkout / relative
        boundary = checkout.resolve(strict=True)
        cursor = checkout
        for part in relative.parts:
            cursor = cursor / part
            if cursor.is_symlink() or (hasattr(cursor, "is_junction") and cursor.is_junction()) or not cursor.resolve().is_relative_to(boundary):
                raise ValueError("private destination contains a link or escapes its checkout")
        destination = target / IPA_FILENAME
        if destination.exists():
            if hashlib.sha256(destination.read_bytes()).hexdigest() != result["sha256"]:
                raise ValueError("immutable destination already contains different bytes")
            print("Existing identical private IPA verified")
            return
        if target.exists():
            raise ValueError("refusing to replace an existing delivery directory")
        target.mkdir(parents=True)
        # Check the actual copy after clone latency, before any Git staging.
        expected_size = result["source_bytes"]
        copied = 0
        with ipa.open("rb") as source, destination.open("xb") as output:
            while data := source.read(1024 * 1024):
                copied += len(data)
                if copied > expected_size:
                    raise ValueError("IPA changed after its preflight inspection")
                output.write(data)
        copied_result = inspect_ipa(destination, allowed_resources=RESOURCES, expected_bundle_id=BUNDLE_ID)
        if copied != expected_size or copied_result["status"] != "PASS" or copied_result["sha256"] != result["sha256"]:
            raise ValueError("copied IPA differs from the inspected source")
        validate_result(copied_result)
        result = copied_result
        result.update(source_repository=SOURCE_REPO, source_commit=source_commit,
                      scope="self-authored boot probe; game engine and device operation unverified")
        (target / "inspection.json").write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        fixture_pack = {"schema_version": 1, "pack_id": "fixture.asset-free", "pack_version": 2,
                        "label": "自作パック導入テスト", "cube_color": [0.3, 0.8, 1.0, 1.0], "rotation_speed": 1.2}
        (target / "self-authored-pack.json").write_text(json.dumps(fixture_pack, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        (target / "invalid-pack.json").write_text(json.dumps(dict(fixture_pack, schema_version=99), ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        (target / "README.md").write_text(
            "# 素材なし起動検証 0.1.0 / build 3\n\n"
            f"[未署名IPA]({IPA_FILENAME}) / [検査結果](inspection.json)\n\n"
            "[自作パック](self-authored-pack.json) / [拒否確認用の不正パック](invalid-pack.json)\n\n"
            "表示名OrreAssetFreeProbe。build 1のappIdNameエラー対策として英数字に変更。画面内は日本語です。\n"
            "アプリID dev.orre.assetfreeprobeはbuild 1と同じ。既存Orre Native Probeは削除しません。\n"
            "SideStoreの空き枠を確認後に署名/導入し、機内モードで起動してください。"
            "このIPAは署名・実機起動未検証です。ROMは必要ありません。\n", encoding="utf-8")
        git("-C", checkout, "config", "user.name", "Orre Build")
        git("-C", checkout, "config", "user.email", "orre-build@users.noreply.github.com")
        git("-C", checkout, "add", "--", relative.as_posix())
        git("-C", checkout, "commit", "-m", "Add isolated asset-free boot probe " + source_commit[:12])
        git("-C", checkout, "push", "origin", "HEAD:main")
    print(json.dumps({"status": "DELIVERED_PRIVATE_UNSIGNED", "path": (relative / destination.name).as_posix(),
                      "sha256": result["sha256"]}))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ipa", type=Path, required=True)
    parser.add_argument("--known-hosts", type=Path, required=True)
    args = parser.parse_args()
    try:
        deliver(args.ipa, args.known_hosts)
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        raise SystemExit(str(error))
