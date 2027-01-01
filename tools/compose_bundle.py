"""Assemble a tested VPX pair from the plugin build and its staged Kiki SDK, without any engine tree."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from package_sources import checked_bundle_files, file_sha256, pinned_value, read_cache

ROOT = Path(__file__).resolve().parents[1]
# What this host takes from an SDK, as in CMakeLists.txt.
LIBRARY, FRONTENDS = "kiki_runtime", "A32"
DYNARMIC_PIN = "13c4627305a0f1a317c99ce00e1cda8b4a78c24a"


def source_state(path):
    """Return the checked-out revision and its uncommitted changes."""
    def git(*args):
        return subprocess.check_output(["git", "-C", path, *args], text=True)
    # Porcelain lines start with a meaningful space, so only split them.
    return git("rev-parse", "HEAD").strip(), git("status", "--porcelain", "--untracked-files=all").splitlines()


def verify_sdk(sdk, preview, approved):
    """Run the staged SDK's own check and return the identity it read.

    The plugin does not pin Kiki. A candidate needs the SDK staged from the approved
    revision its build was configured with (expected_sdk_revision); a preview takes any.
    The rules live in the SDK (cmake/KikiSdk.cmake), the file cmake/Host.cmake runs
    when it configures, so packaging cannot accept an SDK the build refused.
    """
    script = sdk/"cmake/KikiSdk.cmake"
    if not script.is_file():
        raise ValueError("Kiki SDK refused: no cmake/KikiSdk.cmake in " + str(sdk))
    # The SDK must not decide its own validity: its checker must be the one this
    # repository pins (cmake/KikiSdk.sha256), compared without CRs.
    pinned = (ROOT/"cmake/KikiSdk.sha256").read_text().split()[0]
    if hashlib.sha256(script.read_bytes().replace(b"\r", b"")).hexdigest() != pinned:
        raise ValueError("Kiki SDK refused: its cmake/KikiSdk.cmake differs from the pinned check")
    with tempfile.TemporaryDirectory() as temp:
        result = Path(temp)/"sdk.json"
        run = subprocess.run(["cmake", "-DKIKI_SDK_ROOT=" + sdk.as_posix(), "-DKIKI_SDK_LIBRARY=" + LIBRARY,
                              "-DKIKI_SDK_FRONTENDS=" + FRONTENDS,
                              "-DKIKI_SDK_MODE=" + ("preview" if preview else "candidate"),
                              "-DKIKI_SDK_REVISION=" + (approved or ""), "-DKIKI_SDK_RESULT=" + result.as_posix(),
                              "-P", script.as_posix()], capture_output=True, text=True)
        if run.returncode or not result.is_file():
            # CMake wraps the refusal; its paragraph ends at a blank line or the call stack.
            lines = [line.strip() for line in (run.stderr + run.stdout).splitlines()]
            start = next((i for i, line in enumerate(lines) if line.startswith("Kiki SDK refused")), len(lines))
            end = next((i for i in range(start, len(lines)) if not lines[i] or lines[i].startswith("Call Stack")),
                       len(lines))
            raise ValueError(" ".join(lines[start:end]) or "Kiki SDK refused")
        checked = json.loads(result.read_text())
    # The identity's count must be the public pairs the SDK was generated with.
    rows = (sdk/"generated/kiki_profile_pairs.inc").read_text().splitlines()
    if not all(re.fullmatch(r'\s*\{"spike2", "[^"]+"\},', row) for row in rows) or len(set(rows)) != checked["profiles"]:
        raise ValueError("The SDK's profile count differs from its public pairs")
    return checked


def assemble(build, sdk, destination, platform):
    preview = os.environ.get("KIKI_LOCAL_PREVIEW") == "1"
    if preview and (os.getenv("CI") or os.getenv("GITHUB_ACTIONS")):
        raise ValueError("No previews in CI")
    plugin = read_cache(build)
    if (Path(plugin["KIKI_HOST_BUILD_DIR"]).resolve() != sdk or
            Path(plugin["CMAKE_HOME_DIRECTORY"]).resolve() != ROOT):
        raise ValueError("Wrong SDK or plugin directory")
    checked = verify_sdk(sdk, preview, plugin.get("expected_sdk_revision"))
    kiki_revision, library, identity, cpu = (checked[key] for key in ("revision", "library", "build_id", "frontends"))
    if plugin["CMAKE_BUILD_TYPE"] != "Release":
        raise ValueError("Expected the public A32 release")
    windows = platform == "windows-mingw-x64"
    ext = ".dll" if windows else ".so"
    runtime = library+ext
    player = "kiki-plugin"+ext
    stage = build/"stage"
    support = ROOT/"third-party/runtime-libs"/platform
    if windows and preview:
        # Local builds stage both notices alongside the verified ANGLE DLLs.
        support = Path(plugin["KIKI_ANGLE_RUNTIME_DIR"])
    sdk_notices = sdk/"notices"
    for path in (sdk/runtime, build/player):
        if file_sha256(path) != file_sha256(stage/path.name) or identity.encode() not in path.read_bytes():
            raise ValueError("Mismatched staged file "+path.name)
    if destination.exists():
        raise ValueError("Use a new package directory")
    bundle = destination/"kiki"
    notices = bundle/"licenses"
    notices.mkdir(parents=True)
    (bundle/"assets").mkdir()
    for name in [player, "assets/kikicontroller.vbs"] + (["libEGL.dll","libGLESv2.dll"] if windows else []):
        shutil.copyfile(stage/name, bundle/name)
    shutil.copyfile(ROOT/"src/plugin.cfg",bundle/"plugin.cfg")
    shutil.copyfile(ROOT/"VPX_VERSION",bundle/"VPX_VERSION")
    (bundle/"KIKI_CHANNEL").write_text("public\n")
    shutil.copyfile(ROOT/"licenses/GPL-3.0.txt",notices/"GPL-3.0.txt")
    shutil.copyfile(ROOT/"licenses/README.md",notices/"KIKI-VPX-LICENSE-SCOPE.md")
    shutil.copyfile(ROOT/"LICENSES.txt",notices/"KIKI-VPX-LICENSES.txt")
    cpu_files = json.loads((sdk_notices/"runtime-cpu-notices.json").read_bytes())
    if cpu_files.get("revision") != DYNARMIC_PIN or cpu_files.get("frontends") != "A32":
        raise ValueError("Wrong CPU notices")
    for name, digest in cpu_files["notices"].items():
        if Path(name).name != name or file_sha256(sdk_notices/name) != digest:
            raise ValueError("Invalid CPU notice")
        shutil.copyfile(sdk_notices/name,notices/name)
    copies = {"KIKI-LICENSING-STATUS.md": sdk_notices/"LICENSING.md",
              "THIRD-PARTY-COMPONENTS.md": sdk_notices/"THIRD_PARTY_COMPONENTS.md",
              "VPX-SDK-LICENSE.txt": support/"VPX-SDK-LICENSE.txt"}
    for name in ["FFMPEG-COPYING.LGPLv2.1.txt","FFMPEG-LICENSE.md","FFMPEG-IJG-ATTRIBUTION.txt"]:
        copies[name] = sdk_notices/name
    if windows:
        # The two ANGLE libraries come from the CEF distribution.
        copies["CEF-LICENSE.txt"] = support/"CEF-LICENSE.txt"
        copies["ANGLE-LICENSE.txt"] = ROOT/"licenses/ANGLE-LICENSE.txt"
    for name, source in copies.items():
        shutil.copyfile(source,notices/name)
    if windows:
        subprocess.run(["cmake","-DCOMPILER_PATH="+plugin["CMAKE_CXX_COMPILER"],
                        "-DNOTICE_DIRECTORY="+str(notices),"-P",ROOT/"cmake/StageCompilerNotices.cmake"],check=True)
    # Strip with the plugin's own toolchain; the SDK stays untouched.
    release = build/"release"
    release.mkdir(exist_ok=True)
    # Keep the PE timestamp and checksum reproducible for independent candidate verification.
    subprocess.run([plugin["CMAKE_STRIP"], "--strip-unneeded", "-o", release/runtime, sdk/runtime],
                   env=dict(os.environ, SOURCE_DATE_EPOCH="0"), check=True)
    shutil.copyfile(release/runtime,bundle/runtime)
    header = sdk/"generated/kiki_host_catalog.h"
    sdk_hash = file_sha256(header)
    abi = int(pinned_value(r"^#define KIKI_HOST_ABI \(([1-9][0-9]*)\)$", header.read_text(), "host ABI"))
    revision, plugin_changes = source_state(ROOT)
    if not preview and plugin_changes:
        raise ValueError("Dirty plugin source")
    if windows:
        for name,component,commit in [(runtime,"kiki",kiki_revision),(player,"kiki-vpx-plugin",revision)]:
            data = (bundle/name).read_bytes().replace(b"\r\n",b"\n")
            stamp = f"schema=1\ncomponent={component}\nrevision={commit}\ndirty="
            if (stamp+("" if preview else "no\n")).encode() not in data or b"api_header_sha256="+sdk_hash.encode() not in data:
                raise ValueError("Mismatched embedded build identity "+name)
    metadata = dict(kiki_revision=kiki_revision, sources={"kiki": kiki_revision}, plugin_revision=revision,
                    header_sha256=sdk_hash, runtime_abi=abi, frontends=cpu, systems=["spike2"],
                    channel="public", build_id=identity, dynarmic_revision=cpu_files["revision"],
                    files={runtime:file_sha256(bundle/runtime)}, unstripped_sha256=file_sha256(sdk/runtime))
    if preview:
        # Never promotable: release checks reject this marker.
        metadata["local_preview"]=True
        metadata["local_changes"]={"kiki-vpx-plugin": plugin_changes} if plugin_changes else {}
        if (sdk/"preview.txt").is_file():
            metadata["sdk_preview"]=(sdk/"preview.txt").read_text().splitlines()
    (bundle/"runtime-source.json").write_text(json.dumps(metadata,indent=2)+"\n")
    (bundle/"SHA256SUMS").write_text("".join(file_sha256(p)+"  "+p.relative_to(bundle).as_posix()+"\n"
        for p in sorted(bundle.rglob("*")) if p.is_file()),newline="\n")
    checked_bundle_files(bundle)
    docs=destination/"docs"
    docs.mkdir()
    for name in ("installed-systems","table-script","table-mechanics","topper-photo-scenes","dnd-v069-migration"):
        shutil.copyfile(ROOT/"docs"/(name+".md"),docs/(name+".md"))
    shutil.copytree(ROOT/"docs/examples",docs/"examples")
    (docs/"KIKI-SOURCE.txt").write_text("repository=https://github.com/Kiki-pinball/kiki.git\n"
                                       "commit="+kiki_revision+"\n",newline="\n")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build",type=Path)
    parser.add_argument("sdk",type=Path)
    parser.add_argument("destination",type=Path)
    parser.add_argument("platform",choices=["windows-mingw-x64","linux-x64"])
    args=parser.parse_args()
    dest=args.destination.resolve()
    dest.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as scratch:
        staged=Path(scratch)/"payload"
        assemble(args.build.resolve(),args.sdk.resolve(),staged,args.platform)
        if dest.exists():
            raise ValueError("Refusing to overwrite a previous package")
        staged.rename(dest)
