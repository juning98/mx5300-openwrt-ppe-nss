"""Compare ADB package identities to signature-verified OpenWrt feed indices."""
import pathlib
import re
import subprocess
import sys
import tempfile

def run(*args):
    return subprocess.check_output([apk, '--keys-dir', ib / 'keys', *args], text=True)

def entries(path):
    dump = run('adbdump', path)
    return set(re.findall(r'^  - name: (\S+)\n    version: (\S+)\n    hashes: ([a-f0-9]{64})$', dump, re.M))

ib, feeds, extra = (pathlib.Path(x).resolve() for x in sys.argv[1:])
apk = ib / 'staging_dir/host/bin/apk'
known = set()
for feed in ['base', 'luci', 'packages']:
    path = feeds / feed / 'packages.adb'
    print(run('verify', path).strip())
    known |= entries(path)
packages = sorted(extra.glob('*.apk'))
with tempfile.TemporaryDirectory() as tmp:
    index = pathlib.Path(tmp) / 'local.adb'
    # Standalone APKs can be unsigned. First compute their v3 identities,
    # then require every identity in one of the signed indices above.
    run('mkndx', '--allow-untrusted', '--output', index, *packages)
    actual = entries(index)
    if not actual or len(actual) != len(packages) or actual - known:
        sys.exit(f'APK identity mismatch ({len(actual)}/{len(packages)}): {actual-known}')
    run('verify', '--allow-untrusted', *packages)
    print(f'{len(actual)} APK identities verified')
